PW3-OS Alpine 3.24.3 image — direct integration candidate
=========================================================
Built from the official Alpine 3.24.3 armv7 minirootfs, Inkwell v1.2.0
MIT-licensed e-ink UI/network design, the PW3-OS BibleReader source on
feature/pw3-bible-reader, KOReader kindlepw2 v2026.07.1, and eight offline
games. Chess uses the Inkwell engine. Word validation uses the bundled ENABLE
dictionary. Select Games on the Alpine Home screen.

BUILD STATUS AND TESTING
------------------------
This is an integration candidate, NOT a flashed or hardware-proven image.
The existing Kindle Amazon bootloader/kernel/firmware are untouched.
Inkwell's own original system is hardware-proven upstream; this assembled
PW3-OS image, games, BibleReader, and KOReader launcher still require testing.
Official KOReader's GNU/softfloat ABI is not solved merely by including gcompat;
if building on Mac, PW3_STAGE can supply the project's separate GNU compatibility
runtime from the R13 stage. The CI build bundles the official KOReader release
but DOES NOT claim KOReader will launch until live verification.

FILES
-----
* alpine-os.img            New 768 MiB ext3 image; NOT your working alpine-debug.img
* alpine-os.img hash       In SHA256SUMS
* pw3os-boot-once.sh       Candidate one-shot runner adapted from validated Batch 4.4
* pw3-debugmount           Restricted ARM static mount helper source in bundle
* BUILD-MANIFEST.json      Source versions, app list, runtime caveats

DEVICE STAGING — ATTENDED AND REVERSIBLE
----------------------------------------
1. Before touching any running boot script, verify the existing Batch 4.4
   post-boot log reports a clean ext3/loop release and port 2223 firewall
   rule removal. Do not proceed after uncertain cleanup.
2. Verify the archive checksums on the host. Preserve the known-good stock
   startup path and a separate copy of each working runner, helper and image.
   The candidate expects alpine-os.img.sha256 and DEBUG_MOUNT_BRIDGE.sha256,
   both generated alongside the corresponding binaries. Keep matched sets.
3. Missing wifi.conf, or a file named OFFLINE or wifi.off under /mnt/base-us/pw3os,
   selects offline Home. Keys and a Wi-Fi network are optional. An offline
   trial will have no SSH session. Plan the attended way back before arming.
4. The stock Upstart hook consumes BOOT_ALPINE_ONCE. That installed hook is
   external to this bundle. Confirm it consumes the trigger before running
   the candidate, verify independent stock recovery and keep the known-good
   boot path accessible. The bundle contains no hook installer.
   PERSISTENT BOOT: once armed, the runner re-creates BOOT_ALPINE_ONCE at the
   start of every attempt, so every boot enters Alpine. This relies on the
   hook deleting the marker BEFORE it runs the runner; if the marker is still
   present the runner logs PW3_PERSIST=off_marker_not_consumed and stays
   one-shot. To stop persistent boot, delete BOOT_ALPINE_ONCE from stock.
5. The candidate verifies the entire image before attaching it writable.
   After each verified clean unmount the runner re-hashes the image and
   rewrites alpine-os.img.sha256 (IMAGE_RESEALED, PW3_BOOT_UPTIME reseal_*),
   so the next boot accepts that state and rejects any later change, such as
   a write cut short by power loss. Retain a pristine, independently verified
   copy. Never replace an expected digest by hand to clear an integrity failure.
6. The runner returns control to stock after verified cleanup, including on
   Home exit. Settings > Stock Kindle UI is the only button that returns to
   stock, one time only: the next boot enters Alpine again. Restart and Power
   off release and reseal the image, then reboot (into Alpine) or power off. BOOT_FAILURES counts consecutive failed attempts and
   is written before each attempt, so a crash or power loss also counts. The
   first and second failures reboot into Alpine; the third leaves the marker
   unset and stock continues (THIRD_CONSECUTIVE_FAILURE_STOCK_CONTINUES).
   Re-arming by hand after that fallback starts a fresh count. A shutdown
   signal never triggers a reboot. Uncertain detach/unmount still blocks
   handback without rebooting. Power loss, the reboot from the stock hook,
   stock cold-boot fallback, and real panel/input timing still require
   device evidence. Keep the original firmware and recovery intact.

RUNTIME
-------
PW3-OS graphical menu, ordered in three columns:
Bible | KOReader | Games
Wi-Fi | Settings
Terminal is inside Settings. Notes removed.
Games opens Memory Match, Sudoku, Arithmetic Cages, Mini Crosswords, Mahjong
Solitaire, Solo Tiles, Word Tiles or Chess. Games and their content are local.
When configured, Wi-Fi starts in parallel with Home. The stock runner may
load the driver before entering Alpine. Key-only SSH on port 2223 additionally
requires authorized_keys and a successful temporary wlan0 firewall rule.
PW3_BOOT_UPTIME markers record preflight, image hash start/end, Alpine entry
and Home dispatch. These are seconds since kernel boot. The first e-ink frame
must be measured separately. Remove the OFFLINE file to allow configured Wi-Fi
on a later session.
Persistent init logs: /mnt/base-us/pw3os/logs/alpine-own-init.log
Heartbeats are off by default. For an attended diagnostic boot, create
DEBUG_HEARTBEAT next to wifi.conf. Remove it before the next normal boot.
Settings > SSH shows the live listener. On a fresh install SSH is off even
with authorized_keys. Stage the public keys before boot, join Wi-Fi and tap
SSH: off to enable key-only Dropbear on port 2223. Tap SSH: on to stop new
connections. Existing sessions can finish. The userstore SSH_ENABLED marker
restores the preference on a later eligible boot. SSH: unavail. means the
network/key/firewall prerequisites or controller are unavailable. SSH: saved
means the previous preference is on but the listener is down; tap to clear.
The existing runner owns the wlan0 firewall exception for the entire eligible
session and removes it during cleanup. Toggling SSH does not toggle Wi-Fi.
After a cold start with Wi-Fi off, enabling Wi-Fi schedules it for the next
boot. Turning it off and back on during a network-capable session
continues to disconnect/reconnect live. OFFLINE always overrides preferences.
Upstart runner logs: /mnt/base-us/pw3os/boot-once.log

WARNING: The supplied runner is adapted from the previously successful
short SSH sessions but is now unbounded and starts a graphical application.
The ability to resume stock after LONG-RUNNING Alpine and USB operations
has not been independently verified. This archive is not an automatic
firmware installer and does not replace an independent rescue mechanism.

LEGACY IMAGE CLEANUP
--------------------
Legacy `alpine.img` and `alpine-debug.img` are not used by this boot runner.
Remove them only after a successful stock reboot and verified release of the
new Alpine image, loop mount and temporary SSH firewall rule. Do not remove
any image that is still referenced by an installed fallback/Upstart script.
The original Amazon root/kernel and recovery must remain intact.

CODEX HOME AND NETSURF OPTIONAL STAGE
-------------------------------------
The small app overlay includes the rebuilt Codex 'home' binary containing the
five user-supplied locally rotating wisdom verses. It may be deployed into
running Alpine after backing up the previous /usr/local/bin/home and checking
its ELF ABI and checksum; it is NOT a stock-firmware installer.

NetSurf framebuffer is staged inside the Alpine image and a codex-browser
launcher is included in the overlay, but the physical PW3 EPDC/input backend
has NOT been implemented or verified. The launcher only allows --diagnose
and RAM-only --offscreen-test; there is no Browser home icon yet.

codex-display-probe is a read-only framebuffer capability helper. Do not run
against stock firmware or assume it enables screen writes. Its optional
--read-only /dev/fb0 mode is for a later explicitly attended test. No automatic
display tests or physical firmware writes are required by this bundle.

SEPARATE NETSURF TESTING
---------------------------------------------
The GitHub Actions workflow codex-netsurf-offscreen.yml produces Xvfb screenshots
of ARMv7 NetSurf actually rendering local HTML/CSS. Its screenshot artifact is
codex-netsurf-armv7-offscreen-visual. Open the PNG and review browser.log,
and verify the image-pixel test passed before claiming the browser can render.

The full Alpine image build separately publishes codex-netsurf-armv7-trial,
containing codex-netsurf-test-bundle.tar.gz. Unpack it into a NEW private
directory INSIDE an existing Alpine installation (never the stock filesystem).
Run 'sh codex-browser-trial.sh --diagnose' and then '--offscreen-test' to test
dependencies and process startup with the actual old Kindle kernel. The latter
has NO VISIBLE DISPLAY OUTPUT; see the included README-NETSURF-TRIAL.txt.

The standalone test bundle does not install a Browser tile. Physical Kindle
EPDC refresh, touch, navigation, suspend and exit-to-Home are still blocked
pending attended tests. QEMU screenshots exercise the software rendering path. Physical browser
input and panel behavior require an attended test.
