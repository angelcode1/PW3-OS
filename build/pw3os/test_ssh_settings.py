"""Exercise the shipped SSH control protocol with a foreground Dropbear stand-in."""
import os
from pathlib import Path
import signal
import subprocess
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor

SOURCE = Path(__file__).with_name("pw3-ssh.c")


class SSHSettingsTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.binary = self.root / "pw3-ssh"
        names = dict(CONTROL="control", PREF="pref", KEYS="keys", KEYFILE="installed",
                     PID="pid", DAEMON="dropbear")
        flags = [f'-DSSH_{key}="{self.root / val}"' for key, val in names.items()]
        subprocess.run(["cc", "-Wall", "-Wextra", "-Werror", *flags,
                        '-DSSH_INTERFACE="wlan0"', SOURCE, "-o", self.binary], check=True)
        daemon = self.root / "dropbear"
        daemon.write_text("#!/usr/bin/env python3\nimport os, pathlib, signal, sys\n"
                          "assert sys.argv[1:-1] == ['-F','-E','-R','-s','-l','wlan0','-p','2223','-P']\n"
                          "pathlib.Path(sys.argv[-1]).write_text(str(os.getpid()))\nsignal.pause()\n")
        daemon.chmod(0o700)
        (self.root / "keys").write_bytes(b"fixture public key\r\n")

    def start(self, mode="ssh"):
        proc = subprocess.Popen([self.binary, "serve"], start_new_session=True,
                                env=dict(os.environ, PW3_NETWORK=mode),
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.addCleanup(os.killpg, proc.pid, signal.SIGTERM)
        self.assertEqual(proc.wait(timeout=3), 0)
        self.addCleanup(self.cmd, "off")

    def cmd(self, op):
        return subprocess.run([self.binary, op], timeout=5).returncode

    def test_live_toggle_and_idempotence(self):
        self.start()
        self.assertEqual(self.cmd("status"), 2)
        self.assertEqual(self.cmd("ready"), 0)
        with ThreadPoolExecutor(max_workers=2) as pool:
            self.assertEqual(list(pool.map(self.cmd, ["on", "on"])), [1, 1])
        self.assertTrue((self.root / "pref").is_file())
        self.assertEqual((self.root / "installed").read_bytes(), b"fixture public key\n")
        self.assertEqual((self.root / "installed").stat().st_mode & 0o777, 0o600)
        self.assertEqual(self.cmd("status"), 1)
        pid = int((self.root / "pid").read_text())
        self.assertEqual(self.cmd("off"), 0)
        self.assertEqual(self.cmd("off"), 0)
        with self.assertRaises(ProcessLookupError):
            os.kill(pid, 0)
        self.assertFalse((self.root / "pref").exists())

    def test_saved_preference_restores_only_after_network_setup(self):
        (self.root / "pref").touch()
        self.start()
        self.assertEqual(self.cmd("status"), 4)
        self.assertFalse((self.root / "pid").exists())
        self.assertEqual(self.cmd("ready"), 1)
        self.assertEqual(self.cmd("status"), 1)

    def test_offline_allows_clearing_saved_preference(self):
        (self.root / "pref").touch()
        self.start("offline")
        self.assertEqual(self.cmd("ready"), 2)
        self.assertEqual(self.cmd("on"), 2)
        self.assertEqual(self.cmd("off"), 0)
        self.assertEqual(self.cmd("status"), 2)
        self.assertFalse((self.root / "pid").exists())

    def test_failed_enable_keeps_listener_off(self):
        self.start()
        self.cmd("ready")
        (self.root / "keys").unlink()
        self.assertEqual(self.cmd("on"), 3)
        self.assertFalse((self.root / "pref").exists())
        (self.root / "keys").write_text("test")
        (self.root / "dropbear").unlink()
        self.assertEqual(self.cmd("on"), 3)
        self.assertEqual(self.cmd("status"), 0)
