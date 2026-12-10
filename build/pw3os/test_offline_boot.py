"""Exercise the generated runner with ordinary directories and fake BusyBox tools."""
from pathlib import Path
import hashlib
import os
import subprocess
import tempfile
import time
import unittest

from build_image import assemble_runner

BUILD = Path(__file__).resolve().parent
HELPER = """#!/bin/sh
echo "helper $*" >> "$TRACE"
case "$1" in
 mount-rw) mkdir -p "$3/dev/pts" "$3/mnt/us" "$3/proc" "$3/sys";;
 bind) [ "$FAIL" != "$3" ] || exit 5 ;;
 umount) [ "$FAIL" != "$2" ] || exit 4
         if [ "$2" = "$LIVE" ]; then rm -r "$LIVE/dev" "$LIVE/sys" "$LIVE/mnt" "$LIVE/proc"; fi ;;
 *) exit 2 ;;
esac
"""
BUSYBOX = """#!/bin/sh
echo "bb $*" >> "$TRACE"
case "$1" in
  sleep|sync) exit 0 ;;
  modprobe) exit 1 ;;
  chroot) echo "network=$PW3_NETWORK" >> "$TRACE"; [ -z "$APP_WRITE" ] || echo changed >> "$APP_WRITE"
          sleep "${APP_SLEEP:-0}"; exit "${APP_RC:-0}" ;;
  losetup) if [ "$2" = "$OTHER_LOOP" ]; then echo "$2: (exact/path/alpine-os.img)"; exit 0; fi
    case "$2:$#" in
    -d:3) rm "$LOOP_STATE" ;;
    *:2) if [ -e "$LOOP_STATE" ]; then echo active; else echo 'No such device or address'; exit 1; fi ;;
    *) touch "$LOOP_STATE" ;;
  esac ;;
  *) exec "$@" ;;
esac
"""

REBOOT = """#!/bin/sh
echo reboot >> "$TRACE"
"""
POWEROFF = """#!/bin/sh
echo poweroff >> "$TRACE"
"""


class OfflineBootTests(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)
        self.base = self.root / "base"
        self.device = self.base / "pw3os"
        self.device.mkdir(parents=True)
        self.live = self.device / ".pw3os-alpine-live-root"
        self.mounts = self.root / "mounts"
        self.mounts.write_text(f"/dev/loop/0 {self.base} vfat rw 0 0\n")
        self.log = self.root / "calls"
        self.log.touch()
        self.loop = self.root / "loop1"
        self.loop.touch()
        for name, contents in (("busybox", BUSYBOX), ("base/pw3os/pw3-debugmount", HELPER),
                               ("reboot", REBOOT), ("poweroff", POWEROFF)):
            path = self.root / name
            path.write_text(contents)
            path.chmod(0o755)
        for filename, manifest in (("alpine-os.img","alpine-os.img.sha256"),
                                   ("pw3-debugmount","DEBUG_MOUNT_BRIDGE.sha256")):
            f = self.device / filename
            if not f.exists():
                f.write_bytes(b"simulated image")
            digest = hashlib.sha256(f.read_bytes()).hexdigest()
            (self.device/manifest).write_text(f"{digest}  {filename}\n")
        assemble_runner(BUILD.parents[1], self.root)
        self.runner = self.root / "pw3os-boot-once.sh"
        src = self.runner.read_text()
        for original, substitute in (
            ("/mnt/base-us", str(self.base)), ("/bin/busybox", str(self.root / "busybox")),
            ("/tmp/pw3-debugmount-live", str(self.root / "helper-copy")),
            ("/tmp/pw3os-alpine-session.lock", str(self.root/"session.lock")),
            ("/sys/block", str(self.root/"sysblock")),
            ("/proc/mounts", str(self.mounts)), ("/proc/[0-9]*", str(self.root / "pids/[0-9]*")),
            ("candidate=/dev/loop/$n", f"candidate={self.root}/loop$n"),
            ('-b "$candidate"', '-f "$candidate"'), ("/sys/class/net", str(self.root / "net")),
            ("/sbin/modprobe", str(self.root / "modprobe")), ("/bin/modprobe", str(self.root / "modprobe")),
            ("/sbin/iptables", str(self.root / "iptables")), ("/bin/iptables", str(self.root / "iptables")),
            ("REBOOT=reboot", f"REBOOT={self.root / 'reboot'}"),
            ("POWEROFF=poweroff", f"POWEROFF={self.root / 'poweroff'}"),
        ):
            src = src.replace(original, substitute)
        self.runner.write_text(src)

    def run_session(self, **overrides):
        env = dict(os.environ, TRACE=str(self.log), OTHER_LOOP="", FAIL="", LIVE=str(self.live),
                   LOOP_STATE=str(self.root/"attached"))
        env.update(overrides)
        return subprocess.run(["sh", self.runner, "--run"], env=env, timeout=5,
                              capture_output=True, text=True)

    def test_no_interface_no_credentials_clean_stock_return(self):
        result = self.run_session()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("PRIMARY_SESSION_CLEANLY_RELEASED", result.stdout)
        self.assertIn("network=offline", self.log.read_text())
        self.assertNotRegex(self.log.read_text(), "modprobe|iptables")
        self.assertFalse(self.live.exists())

    def test_explicit_offline_overrides_config(self):
        (self.device/"wifi.conf").write_text("test")
        (self.device/"OFFLINE").touch()
        self.assertIn("PRIMARY_SESSION_CLEANLY_RELEASED", self.run_session().stdout)
        self.assertIn("network=offline", self.log.read_text())
        self.assertNotIn("modprobe", self.log.read_text())

    def test_saved_wifi_off_skips_radio_even_with_keys(self):
        (self.device/"wifi.conf").write_text("test")
        (self.device/"authorized_keys").write_text("test")
        (self.device/"wifi.off").touch()
        self.assertEqual(self.run_session().returncode, 0)
        calls = self.log.read_text()
        self.assertIn("network=offline", calls)
        self.assertNotRegex(calls, "modprobe|iptables")

    def test_network_failure_allows_home_and_cleanup(self):
        (self.device/"wifi.conf").write_text("test")
        (self.device/"authorized_keys").write_text("test")
        result = self.run_session()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("network=wifi", self.log.read_text())
        self.assertIn("PRIMARY_SESSION_CLEANLY_RELEASED", result.stdout)

    def test_armed_ssh_firewall_removed(self):
        (self.device/"wifi.conf").write_text("test")
        (self.device/"authorized_keys").write_text("test")
        (self.root/"net/wlan0").mkdir(parents=True)
        ipt = self.root/"iptables"
        ipt.write_text('#!/bin/sh\necho "ipt $*" >> "$TRACE"\n')
        ipt.chmod(0o755)
        result = self.run_session()
        self.assertEqual(result.returncode, 0, result.stderr)
        calls = self.log.read_text()
        self.assertIn("network=ssh", calls)
        self.assertIn("ipt -I INPUT", calls)
        self.assertIn("ipt -D INPUT", calls)

    # ---- persistent boot ----------------------------------------------------
    def failures(self):
        return (self.device/"BOOT_FAILURES").read_text().strip()

    def armed(self):
        return (self.device/"BOOT_ALPINE_ONCE").exists()

    def rebooted(self):
        return "reboot" in self.log.read_text().split()

    def test_success_rearms_resets_and_reseals(self):
        (self.device/"BOOT_FAILURES").write_text("2\n")
        image = self.device/"alpine-os.img"
        result = self.run_session(APP_WRITE=str(image))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("PW3_BOOT_ATTEMPT=3", result.stdout)
        self.assertIn("IMAGE_RESEALED", result.stdout)
        self.assertEqual(self.failures(), "0")
        self.assertTrue(self.armed())
        self.assertFalse(self.rebooted())
        digest = hashlib.sha256(image.read_bytes()).hexdigest()
        self.assertEqual((self.device/"alpine-os.img.sha256").read_text(),
                         f"{digest}  alpine-os.img\n")
        # The resealed image is accepted on the next boot.
        (self.device/"BOOT_ALPINE_ONCE").unlink()
        again = self.run_session()
        self.assertIn("PINNED_DEBUG_IMAGE_AND_MOUNT_HELPER_HASH_PASS", again.stdout)

    def test_home_stock_request_keeps_next_boot_in_alpine(self):
        result = self.run_session(APP_RC="10")
        self.assertIn("HOME_REQUEST_10_RELEASE_TO_STOCK", result.stdout)
        self.assertTrue(self.armed())
        self.assertNotIn("poweroff", self.log.read_text().split())
        self.assertEqual(self.failures(), "0")
        self.assertFalse(self.rebooted())

    def test_settings_restart_reboots_after_release(self):
        result = self.run_session(APP_RC="11")
        self.assertEqual(result.returncode, 0, result.stderr)
        calls = self.log.read_text()
        self.assertIn("HOME_RESTART_REBOOTING", result.stdout)
        self.assertEqual(calls.split().count("reboot"), 1)
        self.assertNotIn("poweroff", calls)
        # Image released and resealed before the reboot command.
        self.assertLess(calls.index("losetup -d"), calls.index("\nreboot"))
        self.assertIn("IMAGE_RESEALED", result.stdout)
        self.assertTrue(self.armed())
        self.assertEqual(self.failures(), "0")

    def test_settings_power_off_after_release(self):
        result = self.run_session(APP_RC="12")
        self.assertEqual(result.returncode, 0, result.stderr)
        calls = self.log.read_text()
        self.assertIn("HOME_POWER_OFF", result.stdout)
        self.assertIn("poweroff", calls.split())
        self.assertNotIn("reboot", calls.split())
        self.assertLess(calls.index("losetup -d"), calls.index("\npoweroff"))
        self.assertTrue(self.armed())

    def test_restart_waits_for_verified_cleanup(self):
        result = self.run_session(FAIL=str(self.live), APP_RC="11")
        self.assertEqual(result.returncode, 7)
        self.assertNotIn("reboot", self.log.read_text().split())

    def test_first_and_second_failures_reboot_armed(self):
        for attempt in ("1", "2"):
            self.log.write_text("")
            result = self.run_session(APP_RC="13")
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn(f"BOOT_ATTEMPT_{attempt}_FAILED_REBOOTING", result.stdout)
            self.assertEqual(self.failures(), attempt)
            self.assertTrue(self.armed())
            self.assertTrue(self.rebooted())
            self.assertFalse((self.root/"attached").exists())
            (self.device/"BOOT_ALPINE_ONCE").unlink()  # the hook consumes it

    def test_third_consecutive_failure_falls_back_to_stock(self):
        (self.device/"BOOT_FAILURES").write_text("2\n")
        result = self.run_session(APP_RC="13")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("THIRD_CONSECUTIVE_FAILURE_STOCK_CONTINUES", result.stdout)
        self.assertEqual(self.failures(), "3")
        self.assertFalse(self.armed())
        self.assertFalse(self.rebooted())

    def test_manual_rearm_after_fallback_starts_afresh(self):
        (self.device/"BOOT_FAILURES").write_text("3\n")
        result = self.run_session()
        self.assertIn("PW3_BOOT_ATTEMPT=1", result.stdout)
        self.assertEqual(self.failures(), "0")

    def test_unreadable_counter_is_a_last_attempt(self):
        (self.device/"BOOT_FAILURES").write_text("junk\n")
        result = self.run_session(APP_RC="13")
        self.assertIn("THIRD_CONSECUTIVE_FAILURE_STOCK_CONTINUES", result.stdout)
        self.assertFalse(self.armed())

    def test_preflight_failure_counts_and_reboots(self):
        (self.device/"alpine-os.img").write_text("changed")
        result = self.run_session()
        self.assertIn("IMAGE_SHA256_MISMATCH", result.stderr)
        self.assertIn("BOOT_ATTEMPT_1_FAILED_REBOOTING", result.stdout)
        self.assertTrue(self.armed())
        self.assertTrue(self.rebooted())
        self.assertNotIn("IMAGE_RESEALED", result.stdout)

    def test_unconsumed_marker_keeps_one_shot(self):
        (self.device/"BOOT_ALPINE_ONCE").touch()
        result = self.run_session(APP_RC="13")
        self.assertIn("PW3_PERSIST=off_marker_not_consumed", result.stdout)
        self.assertFalse((self.device/"BOOT_FAILURES").exists())
        self.assertFalse(self.rebooted())

    def test_unverified_cleanup_never_reboots(self):
        result = self.run_session(FAIL=str(self.live), APP_RC="13")
        self.assertEqual(result.returncode, 7)
        self.assertFalse(self.rebooted())
        self.assertNotIn("IMAGE_RESEALED", result.stdout)
        self.assertTrue(self.armed())

    def test_corrupt_image_never_attached(self):
        (self.device/"alpine-os.img").write_text("changed")
        result = self.run_session()
        self.assertIn("IMAGE_SHA256_MISMATCH", result.stderr)
        self.assertNotIn("mount-rw", self.log.read_text())

    def test_existing_session_blocks_a_second_runner(self):
        (self.root/"session.lock").mkdir()
        self.assertEqual(self.run_session().returncode, 7)
        self.assertFalse(self.log.read_text())

    def test_existing_image_on_second_loop_blocks_first_free_loop(self):
        other = self.root/"loop2"
        other.touch()
        result = self.run_session(OTHER_LOOP=str(other))
        self.assertEqual(result.returncode, 7)
        self.assertIn("IMAGE_ALREADY_ATTACHED", result.stderr)
        self.assertNotIn("mount-rw", self.log.read_text())

    def test_prior_live_mount_blocks_stock(self):
        with self.mounts.open("a") as f:
            f.write(f"mock {self.live}/dev tmpfs rw 0 0\n")
        self.assertEqual(self.run_session().returncode, 7)
        self.assertFalse(self.log.read_text())

    def test_unreadable_mounts_blocks_stock(self):
        self.mounts.unlink()
        self.assertEqual(self.run_session().returncode, 7)

    def test_busy_mount_prevents_detach(self):
        result = self.run_session(FAIL=str(self.live))
        self.assertEqual(result.returncode, 7)
        self.assertNotIn("losetup -d", self.log.read_text())

    def test_interrupt_uses_verified_cleanup(self):
        env = dict(os.environ, TRACE=str(self.log), OTHER_LOOP="", FAIL="", LIVE=str(self.live),
                   LOOP_STATE=str(self.root/"attached"), APP_SLEEP="0.5")
        with subprocess.Popen(["sh", self.runner, "--run"], env=env, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True) as proc:
            deadline = time.monotonic() + 4
            while "network=offline" not in self.log.read_text():
                if time.monotonic() >= deadline or proc.poll() is not None:
                    self.fail("Session never entered chroot")
                time.sleep(0.01)
            proc.terminate()
            stdout, stderr = proc.communicate(timeout=4)
        self.assertEqual(proc.returncode, 0, stderr)
        self.assertIn("SESSION_INTERRUPTED", stderr)
        self.assertIn("SAFE_STOCK_FALLBACK", stdout)
        self.assertFalse(self.live.exists())
        self.assertNotIn("reboot", self.log.read_text().split())
        self.assertFalse((self.root/"session.lock").exists())

    def test_home_stock_request_is_a_normal_exit(self):
        result = self.run_session(APP_RC="10")
        self.assertEqual(result.returncode, 0)
        self.assertIn("HOME_REQUEST_10_RELEASE_TO_STOCK", result.stdout)
        self.assertIn("PRIMARY_SESSION_CLEANLY_RELEASED", result.stdout)

    def test_crashed_session_resumes_only_after_release(self):
        result = self.run_session(APP_RC="13")
        self.assertEqual(result.returncode, 0)
        self.assertIn("SAFE_STOCK_FALLBACK", result.stdout)
        self.assertFalse((self.root/"attached").exists())
