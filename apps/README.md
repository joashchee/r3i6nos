# Default apps

> New apps start from the r3i6nos-ansiapps theme (`docs/R3I6NOS-ANSIAPPS-THEME.md`), whose font is **ANSIapps Mono** by default (`docs/ANSIAPPS-MONO-FONT.md`): print icons, status, gamepad and key glyphs by name from it. The IO Checker and NTTFiles are on it.

Built into every image (`/opt/loveos/defaults`), so the menu is never empty: **native `.deb` apps only** (NTTFiles, the native IO Checker, and PortMaster for testing; since 2026-11-18 the
LÖVE builds of the IO Checker are not in the image). Anything on the games card (`EASYROMS`) is listed beside them, and a file of the same name there replaces the built-in one.

## IO Checker

The R36S's hardware check, three ways (spec: `docs/IO-CHECKER.md`): what goes in (every button, both sticks, the D-pad, the
power and volume keys, with presses, chatter, axis ranges and the buttons never pressed), what comes out (full-screen video
test patterns and a measured frame rate; test tones on each channel that you mark heard or silent; file checks and speed on
both cards), **what the OTG port brings** (USB devices, video out, MIDI in and out, storage, Ethernet, a keyboard, a mouse, game controllers: native build only so far), the system, and a **device report** at `EASYROMS/IO_Checker/r36s-report-<build>.txt`. It replaced the R36S Input
Checker (2026-11-09), which measured the pad's layout.

| App | Where it goes | Source |
|---|---|---|
| LÖVE 11.5 (not in the image; a card's `Love 11.5/`) | `Love 11.5/IO_Checker.love` | `io-checker-love/` |
| LÖVE 12.0 (not in the image) | `Love 12.0/IO_Checker.love` | `io-checker-love/` (same code, packed twice; it says the runtime it runs on) |
| Native ARM64 | `native_deb/IO_Checker_Native.deb` | `io-checker-native/` (C and SDL2 on `theme/r3i6nos_ansiapps.h`) |

- LÖVE: `scripts/configure_rootfs.sh` packs the folder with `scripts/pack_love.py` (same bytes every time). `model.lua` (logic, the
  report's text), `probe.lua` (the system and the cards, plain Lua io) and `view.lua` (the screen on the theme) are pure, and
  `tests/test_io_checker.lua` tests them and drives `main.lua` through every page under a fake LÖVE and a fake pad. The theme is
  read from `/opt/loveos/theme` (`R3I6NOS_THEME` overrides).
- Native: `scripts/build_native_apps.sh` cross-compiles it in a Debian 12 container and packs the `.deb` (the `native` job in
  `.github/workflows/build.yml`); `scripts/smoke_native.sh` runs its `--selftest` under qemu. `io-checker-native --screenshot out.bmp
  [page]` draws a page to a file; `--report` writes the device report without a window (over SSH; with no window it has no power windows, CLAUDE.md rule 14: the Device report item in the app measures the idle list and the Motion pattern). NTTFiles: `nttfiles --report` (a window; the power section: idle, then identifying the test corpus).

**Leaving:** B or Quit on the list, or hold Select+Start (raw 13 and 14) for a second, which goes back to the list from any page. (The IO Checker's own; NTTFiles and MusiCue leave only from the main menu's Quit.)
The input page goes back by itself after **15 seconds** without input (counted down in the last 10), so a dead Select or Start cannot
trap anyone. Esc on a keyboard.

**Button numbers** on screen count from 1, as LÖVE does; the layout is the measured one (`docs/hardware-findings.md`). Power and
the volume keys are not joystick buttons: their pills light from keyboard key events, if the system delivers them (not yet seen).

**Not run on a real R36S** in this form. Tested here: the logic, every page as text, the file checks and report in temporary folders,
the LÖVE app under a fake LÖVE, and the native build's self-test and screenshots.

## NTTFiles, the file manager

`native_deb/NTTFiles.deb`, a default app: a two-panel file manager whose viewer opens about 150 formats. It was Commander, in `apps/commander-native/`,
until 2026-12-10; it now has its own repository (`~/Coding/nttfiles`; its README says what it does) and is built for the image by
`scripts/build-nttfiles.sh`.

## Font Editor (`fontedit-native/`, not in the image)

`native_deb/Font_Editor.deb` (C and SDL2, on the theme): touches up ANSIapps Mono with the pad, and other monospace bitmap fonts (`--font FILE.bdf`). Its first panel is the font's **multi-cell glyphs**
(the 677 multi-cell names: icons, key caps, shoulders, sticks, knobs, and the wide and tall versions), each opened whole on one canvas drawn across the seam between its cells. Edits are saved after every stroke to `FontEdit/edits-ansiapps-mono.txt` and are carried
to the font's own repository (`ansiapps-mono-font`; the importer is open, ROADMAP section 44). Controls, the file format, the rules it follows and what is untested: **`docs/FONT-EDITOR.md`**. Build: `scripts/build-native-local.sh fontedit-native`;
check: `scripts/check.sh --app fontedit-native --theme`.

## Adding an app: its own build, apart from the firmware

Each native app builds on its own; the firmware only bundles the results.

- `apps/<name>-native/app.conf` is the app's manifest (deb name, binary, package, source file, `THEME=1` to compile against `theme/`,
  `DEFAULT=1` to put it in the image, description). `scripts/build_native_app.sh <name>-native [--smoke]` builds that one app in a Debian 12 container
  into `build/native/<NAME>.deb`, and `--smoke` runs its `--selftest` under qemu. **`scripts/build-ports.sh`** refreshes every port and this repo's apps in one command (out-of-date or missing only; `--all`, `--list`, or names); **`scripts/build-native-local.sh <app>`** is the one-app version for any native app, and **`scripts/build-commander.sh`** is that for NTTFiles with no arguments, on this
  Mac (Docker or Colima only, CLAUDE.md rule 10): it takes the version from the app's source, builds in `debian:bookworm` arm64, smoke-tests, and leaves `build/native/<NAME>.deb`
  (`--no-smoke` skips the test); it needs no firmware workflow. `scripts/check.sh` compiles and self-tests every `app.conf`.
- `.github/workflows/native-app.yml` is the reusable build (cache keyed on that app's files, smoke test, artifact `native-<name>-native-arm64`).
  An app's own `.github/workflows/app-<name>.yml` calls it on changes to that app (paths filter), by hand, and on a `<name>-v*` tag, which also publishes
  a GitHub release with the `.deb`. A new app gets its own `app-<name>.yml` calling `native-app.yml`.
- The firmware (`build.yml`, `scripts/build_native_apps.sh`) builds only the `DEFAULT=1` apps, through the same reusable workflow. An app that is
  not a default (a port, an extra) is released by its own workflow and never enters the image; the user drops its `.deb` in `native_deb/`.
- **LÖVE apps work the same way:** `apps/<name>-love/app.conf` (`TYPE=love`, `NAME`, `RUNTIMES`, optional `TESTS`, `DEFAULT`),
  `scripts/build_love_app.sh <name>-love` (Lua syntax check of every file, the app's tests under luajit, then `build/love-apps/Love <version>/<NAME>.love` per runtime),
  the reusable `.github/workflows/love-app.yml` (artifact `loveapp-<name>-love`) and a caller `app-<name>-love.yml` (tag `<name>-love-v*` releases one `.love` per runtime).
  It needs only python3 and luajit, no container. It does not run the app under real LÖVE (the runtimes are built by the firmware workflow); the app's fake-LÖVE tests stand in for that.
  `configure_rootfs.sh` only copies the built `.love` files into the image.
- **Ports** (open-source programs built from pinned upstream source) have `TYPE=port`, `scripts/build_port.sh` and `port-app.yml`; `apps/_port-template/` says how. They are
  user-installed `.deb` files in `native_deb/`, never part of the image, and may link only what the rootfs has. The first planned one is KlamANSI (`docs/KLAMANSI-PORT.md`).
- **NoCoGaMa** (`docs/NOCOGAMA-PORT.md`) is a user-installed **LÖVE** app of the maintainer's, built in its own private repo as one `.love` per runtime for `Love 11.5/` and `Love 12.0/`; nothing of it is in this repo.
- **Neumetik** (`docs/NEUMETIK-PORT.md`) is a user-installed native `.deb` (`Neumetik.deb`, built and tested under Docker, not yet on a unit): a C and SDL2 host over a Rust static library of Neumetik's crates, built in the Neumetik repo's `r36s/`; nothing of it is in this repo.
- **Crunchy** (`docs/CRUNCHY-PORT.md`) is a user-installed native `.deb` (`Crunchy.deb`, not yet on a unit): a C and SDL2 host over a Rust static library that compiles the desktop Crunchy's own core files, built in the Crunchy repo's `r36s/`; nothing of it is in this repo.
- **Chordica** (`docs/CHORDICA-PORT.md`) is a user-installed native `.deb` (`Chordica.deb`, not yet on a unit): the CHORDiCA 2009 control on the pad, a C and SDL2 host over a Rust static library of Chordica's own engine and the desktop's 2009 voicings, built in the Chordica repo's `r36s/`; nothing of it is in this repo.
- **TinyNTT** (`docs/TINYNTT.md`) is a user-installed native `.deb` (`TinyNTT.deb`, not yet on a unit): "Tiny Ant", an 8-bar, 4-track music loop editor (Song, Instruments, Tracks and Files panels on L1/R1; a piano roll; loop recording from the pad), a C and SDL2 host over a Rust static library of Neumetik's synthesizer, in the TinyNTT repo's `r36s/`. Songs are `.ntt` files in `EASYROMS/TinyNTT/songs`.
- **Command-line tools** (Composer, Painter, Animator; `docs/QJS-CLI-PORTS.md`) are `.deb` packages with `usr/share/r3i6nos/tool`: no menu entry, their commands in `/opt/loveos/bin` on every app's `PATH`. `tools/qjs-node/build.sh` makes them from a Node CLI.
- Not tried yet: the workflows themselves (they run on GitHub; first push will show) and `build_native_app.sh` in a Debian 12 container (no Docker here).

## Trying them on a Mac

```sh
scripts/fetch_love_mac.sh 11.5                 # official release, sha256-pinned -> vendor/love-mac/11.5/love.app
gh auth login                                  # once: the 12.0 build is a CI artifact and needs a login
scripts/fetch_love_mac.sh 12.0                 # the macOS build of the commit build_love.sh pins -> vendor/love-mac/12.0/
R3I6NOS_THEME=theme vendor/love-mac/11.5/love.app/Contents/MacOS/love apps/io-checker-love   # run it
scripts/preview_io_checker.sh 11.5 input      # draws a page once with a fake R36S pad -> build/preview/io-checker-11.5-input.png
scripts/preview_io_checker.sh 12.0 sound
```

`vendor/` and `build/` are gitignored. The preview needs a desktop session (it opens a window for a moment).
The 12.0 download has not been run end to end: artifacts expire after 90 days, and the first run prints the
artifact's sha256 so it can be pinned in `fetch_love_mac.sh`. A Mac cannot run the native ARM64 `.deb`; build the C app
with `cc ... $(sdl2-config --cflags --libs)` instead (see `scripts/check.sh`) and run `--screenshot out.bmp` for a demo frame.


## PortMaster (`portmaster/`, third-party, for testing)

Not an r3i6nos app and not on the theme: the pinned PortMaster release (MIT) packed as `PortMaster.deb` by `scripts/build-portmaster.sh`, a default app for now. What it is,
how it is launched, what it needs and what is untested: `docs/PORTMASTER.md`.
