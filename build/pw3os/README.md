# PW3-OS — integrated Alpine 3.24.3 image builder

Build **our** Kindle OS from the existing PW3-OS `feature/pw3-bible-reader` source, using upstream Inkwell's *hardware/UI/startup reference*, not its games or application suite. This is a source build, not a stock firmware flash.

## Build on Mac

Docker Desktop, Colima, or OrbStack must be running. From the cloned `PW3-OS` repository (check out `feature/pw3-bible-reader` or the integration branch containing this builder):

```sh
sh build/pw3os/build-mac.sh
```

Artifacts appear under `out/pw3os/`. The build downloads official Alpine 3.24.3 ARMv7, resolves Alpine APK dependencies, builds Inkwell home/Wi-Fi/settings/terminal/splash without games or notes, compiles our e-ink BibleReader and two puzzle modes with pinned Zig 0.14.1, downloads public WEB/KJV/ASV verse archives, and bundles official KOReader `kindlepw2` v2026.07.1.

For the compatibility runtime already on your Mac, use:

```sh
export PW3_STAGE="$HOME/Downloads/pw3-os-r13-alpine-dual-libc-fix/stage-r13-fixed/rootfs"
sh build/pw3os/build-mac.sh
```

This copies `opt/koreader-compat` if present. Its presence **does not guarantee live KOReader success**. To build with locally obtained Life Bible study content, set `PW3_LIFE_APK` to a local APK path. It is only mounted into the Mac Docker build, never committed or sent to GitHub. Avoid uploading proprietary APK/content or personal material to public Actions.

Use `PW3_OUTPUT=/path/to/empty/directory` to select another destination. The builder refuses to overwrite nonempty output directories.

## GitHub Actions

The `PW3-OS Alpine 3.24.3 image with Bible, KOReader and puzzles` workflow runs the **same Dockerfile and Python build script**. It builds a public-domain Bible-only image because the private Life Bible APK and your R13 stage are not in GitHub. The build uploads a SHA-verified 768-MiB ext3 image, an adapted one-shot runner and restricted mount helper as a downloadable Actions artifact.

On `feature/pw3-bible-reader`, push changes to this directory to trigger CI. After the workflow exists on `main`, it can also be run with **Actions → Run workflow**. Check the run status and uploaded artifact; publishing a workflow does not constitute a passing build.

## Included apps

- PW3-OS BibleReader: repository C app, public offline WEB/KJV/ASV, optional richer local Life Bible content
- KOReader: official KindlePW2 bundle, plus optional local dual-libc runtime
- **Games folder** with Memory Match, Sudoku, Arithmetic Cages, Mini Crosswords, Mahjong Solitaire, Solo Tiles, Word Tiles and Chess
- Home order: Bible, KOReader, Games / Wi-Fi, Settings. Terminal is inside Settings.
- Inkwell-derived essential utilities: home launcher, Wi-Fi, settings (including Terminal), terminal binary, splash (MIT attribution)
- Alpine Wi-Fi (`wpa_supplicant`), Dropbear SSH on 2223, persistent logs in userstore

Chess uses the pinned MIT Inkwell engine. The other games use PW3-OS code.

## Boot/recovery

Reuse the **existing verified one-shot Upstart hook** on the Kindle. Do not overwrite Amazon bootloader/kernel/partitions. The image is a new separate file (`alpine-os.img`). Do not switch it in until the earlier Batch 4.4 cleanup and stock fallback are confirmed. See `README-DEPLOY.txt` in the generated artifact. Once armed, the runner keeps re-arming that hook so every boot enters Alpine; the third consecutive failed boot falls back to stock (README-DEPLOY.txt, steps 4–6). The graphical and KOReader integration remain unverified on physical hardware.

Upstream references: [Inkwell v1.2.0](https://github.com/pragyaangaur/Inkwell/tree/v1.2.0) (MIT); [KOReader v2026.07.1](https://github.com/koreader/koreader/releases/tag/v2026.07.1); [Alpine Linux 3.24.3](https://dl-cdn.alpinelinux.org/alpine/v3.24/releases/armv7/).

## Live application overlay

GitHub Actions publishes `pw3os-apps-overlay` with the complete game set (`pw3-games`, `pw3-puzzles`, `pw3-pocket`, `pw3-chess`) and the other app updates. Deploy to the **running** Alpine system over SSH (port 2223) after backing up `/etc/own/apps` and `/usr/local/bin/pw3-koreader`. Change the menu by restarting home, or at next boot. The Games chooser returns to itself when either puzzle exits. The KOReader launcher now executes its Lua runtime directly rather than Amazon's cvm/msg startup wrapper; runtime ABI support still needs device evidence. Never deploy this overlay over stock SSH into an unmounted Alpine image.

## Menu simplification

The home screen shows Bible, KOReader, Games, Wi-Fi, Settings (five items). The Settings screen has a live SSH toggle and a Terminal button next to Restart and Power off; it preserves stock Kindle recovery and Battery/About. Notes is not built. Deploy the overlay files to running Alpine over SSH without replacing the 768-MiB image.

## GNU soft-float KOReader ABI

The official kindlepw2 LuaJIT binary is an ARM soft-float EABI executable that needs `/lib/ld-linux.so.3`, not Alpine's musl loader. A default public GitHub Actions build **does not include this GNU runtime** and KOReader cannot run until it is provided. The existing local R13 stage at `$HOME/Downloads/pw3-os-r13-alpine-dual-libc-fix/stage-r13-fixed/rootfs/opt/koreader-compat` includes a tested relocated GNU loader. The KOReader launcher runs that loader explicitly from `/opt/koreader-compat/gnu/lib/ld-linux.so.3` with `--library-path`, rather than altering `/lib` or starting Amazon's framework. Deploy R13 privately to Alpine over SSH and verify `luajit -v` first. Do not commit proprietary Kindle files into this repo.

## KOReader updates on standalone Alpine

The pinned Kindle build checks Internet connectivity using a DNS-specific heuristic and normally uses the Amazon LIPC Wi-Fi backend. PW3-OS uses its own `wpa_supplicant`/`udhcpc`, so the build patches just the Kindle backend's online check when `/etc/own/name` is `PW3-OS`. A default route on wlan0 permits the actual HTTPS update attempt; real HTTPS errors remain visible. The patch also prevents KOReader toggling Alpine's Wi-Fi through unavailable Amazon services. The full image and small overlay include `koreader-kindle-device.lua`. Deploy this file to `/opt/koreader/frontend/device/kindle/device.lua` after a backup, and fully quit/reopen KOReader. It does not affect ordinary Kindle installations.

## KOReader GNU DNS and OTA metadata (PW3-OS only)

The relocated R13 GNU glibc 2.20 lacks `libnss_dns.so.2`/`libnss_files.so.2`, so GNU LuaSocket DNS fails even though Alpine's musl-based `curl` works. `koreader_ota.py` patches the exact pinned KOReader OTA source so **Check for updates** uses Alpine `curl` in PW3-OS only. It also disables official automatic OTA installation on PW3-OS to prevent removal of custom loader and Wi-Fi modifications. This is an OTA-specific workaround; it does **not** repair GNU name resolution in other KOReader features. For a live image, patch `/opt/koreader/frontend/ui/otamanager.lua` via the script after quitting KOReader; use the small `koreader-otamanager.lua` overlay for subsequent releases.

## Codex Home + NetSurf stage (draft)

The active Codex feature branch builds a replacement home executable in the
small overlay; this contains five locally rotating wisdom verses and wraps
long lines. It bundles the pinned Alpine ARMv7 NetSurf framebuffer package
and its dependency closure inside the **full** image, but only permits a
RAM-surface offscreen test until a physical PW3 EPDC/input adapter is verified.
The optional read-only framebuffer probe is not launched automatically.
See [Codex browser implementation](../../docs/CODEX-BROWSER-IMPLEMENTATION.md).


## Offline games and image builds

The game sources, drawing headers, clue packs and compressed ENABLE dictionary
are in the checkout. With Zig 0.14.1, Python 3 and file available locally, run
`python3 build/pw3os/game_build.py --output out/games`. On an ARM emulator,
run `qemu-arm out/games/pw3-games --list` and run each of pw3-puzzles,
pw3-pocket and pw3-chess with `--selftest`. Self-tests use a temporary directory.

To rebuild the full image offline, keep the builder image and a snapshot of its
external inputs. The one-time online command is
`python3 build/pw3os/prepare_image_inputs.py /absolute/path/to/inputs`.
Alternatively, extract a prepared inputs archive. Load the existing
`pw3os-alpine-builder:0.14.1` Docker image on the build host and run
`PW3_OFFLINE_INPUTS=/absolute/path/to/inputs sh build/pw3os/build-mac.sh`.
This mode verifies each file against inputs.json and uses Docker with networking
disabled. Keep the manifest with a trusted copy of the archive. The optional
private KOReader compatibility runtime can be supplied locally through PW3_STAGE.

A missing wifi.conf starts an offline graphical session. An empty file named
OFFLINE beside wifi.conf also selects offline operation while preserving the
saved credentials. The saved Wi-Fi off setting also skips driver setup on the next boot. SSH is off by default. With Wi-Fi configuration and public authorized_keys staged before boot, tap Settings → SSH to start or stop the listener. The selection persists on userstore. DEBUG_HEARTBEAT enables minute logging for a diagnostic session. The debug
SSH trial still requires Wi-Fi. See README-DEPLOY.txt for timing markers and
the boundary between filesystem checks and a hardware recovery test.
