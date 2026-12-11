# r3i6nos

Dedicated firmware for the R36S handheld (Rockchip RK3326): it boots to a
menu and runs only LÖVE games (11.5 stable, 12.0 nightly) and native
ARM64 Debian apps. No emulators, with one exception (2026-12-05, the maintainer; `docs/DOS-APPS.md`, ROADMAP section 46): **a DOS runtime** for DOS
programs, an optional package that is not in the image and ships no games, ROMs or sound patches. It opens no door to console or other emulators. The spec is
**`docs/r36s_love_only_firmware_specification.md`**; read it before any
architectural change. This file is the condensed operating rules only.

**`CHANGELOG.md`**: add a bullet whenever a change lands.
**`ROADMAP.md`**: tick items in the same commit as the work, and say what
is blocked and on what. **Every open item carries an effort rating right after
its checkbox, `- [ ] [S] ...`**, so a phase can be picked by least or most
effort (`scripts/roadmap_effort.py --list S`, `--count`; `scripts/check.sh`
fails on an open item without one): **S** an hour or less, **M** a few hours
to a day, **L** several days, **XL** a week or more. It rates the hands-on work
left once nothing blocks it; what blocks it (a unit run, a decision, another
item) is said beside the item, not folded into the rating. A new item is
rated when it is written; rerate one when what is left changes size.

**The ansiapps hub:** this app's entry is `~/Coding/ansiapps-apps/apps/r3i6nos.md`, written only by r3i6nos's sessions (run `./check.py r3i6nos`
there). r3i6nos depends on ansiapps-packages (nttplay, nttview and the engines' ports), neumetik (its port), ansiapps-mono-font (the font's tables) and musicue, nttfiles and the other ports in
`scripts/ports.conf` (their builds); their state is read from their own entries, never copied here.

## Layout

- `overlay/`: files copied onto the image's root filesystem as-is
  (`usr/local/bin/`, `etc/systemd/system/`). Paths mirror the device.
- `menu/`: the boot menu, a LÖVE 11.5 app installed at `/opt/loveos/menu`; its Settings has Network and SSH (a root helper, `overlay/usr/local/bin/r3i6nos-net`, does the work) Battery (`docs/BATTERY.md`; its top bar shows the charge) Sound mixer (`docs/SOUND.md`: Volume and Boost from `/etc/asound.conf`, the codec, a test sound) Data card (`docs/STORAGE.md`: format the second-slot card as exFAT or ext4 and open it; the root helper `r3i6nos-format`) Date and time (`docs/CLOCK.md`; asked on a card's first boot, set by the root helper `r3i6nos-clock`, kept across restarts) Device reports (`menu/reports.lua`, rule 9) and About (`docs/ABOUT.md`: the build, the unit, Check for updates).
- `apps/`: the apps (each has an `app.conf`, native or LÖVE, and its own workflow, `.github/workflows/app-<name>.yml`; only `DEFAULT=1` apps enter the image). The default apps built into the image (`/opt/loveos/defaults`): the native ARM64 IO Checker (`docs/IO-CHECKER.md`: input, video, sound, files, USB and OTG, a device report; its LÖVE 11.5 and 12.0 builds are no longer in the image, since 2026-11-18, only native `.deb` apps are), PortMaster (for testing, below), and NTTFiles (the file manager and viewer, below; its source is not in `apps/`). See `apps/README.md`.
- **NTTFiles lives in its own repository, `~/Coding/nttfiles` (it was Commander in `apps/commander-native/` until 2026-12-10):** a native ARM64 two-panel file manager whose viewer identifies and opens about 150 formats and plays Rec demo recordings, WAV and, with ffmpeg, video. A default app in the image: **`scripts/build-nttfiles.sh`** runs its `r36s/build-deb.sh` against this checkout (the font's tables) and puts `NTTFiles.deb` in `build/native/`; CI's `nttfiles` job does the same from GitHub. **Where older docs, the roadmap and the changelog say Commander, they mean NTTFiles.** Its own rules, roadmap and tests are there. **Built and tested in Docker and on a Mac; untested on a unit under the new name.**
- `theme/`: the r3i6nos-ansiapps text-mode theme for LÖVE (`.lua`) and C/SDL2 (`.h`): font, screen, list dialogs; installed at `/opt/loveos/theme`. See `docs/R3I6NOS-ANSIAPPS-THEME.md`. **The code is the UI kit's `r36s` module** (`ansiapps-packages/ui/kit`, vendored at `src/ui/r36s/`, lock `ansiapps-ui.lock.json`, since 2026-12-09); `theme/r3i6nos_*` is a byte-identical mirror made by `scripts/mirror-kit-theme.sh`: **never edit it, change the kit and re-sync** (the kit's `docs/` hold the theme and mapping documents; ours are pointers). Only `theme/font/` is r3i6nos's own. **`theme/font/ansiapps-mono/` is ANSIapps Mono, the one official font of the ansiapps family and of every app, at 10x20** (`docs/ANSIAPPS-MONO-FONT.md`, ROADMAP section 43; it is drawn in its own repository, `~/Coding/ansiapps-mono-font`, and `scripts/build_ansiapps_font.py` imports its tables here): the 256 CP437 characters and 5,099 code points in all, 2,216 named glyphs (gamepad and key states, piano, music, UI, icons, the portrait maker's parts, game glyphs) and 113 `.wide` and 28 `.tall` counterparts; glyphs are printed by name, a multi-cell glyph as one string (a tall one row by row, `<name>` then `<name>.row2`); **every app has it** (the C theme always includes it, `R3_WITH_MONO` is always on; the Lua theme's `T.init` calls `T.useMono(true)`): print a glyph by name with `r3_puts_mono` / `scr:glyph`. **No CC BY-SA font is left in the repository**; the font is MIT.
- `apps/fontedit-native/` (`docs/FONT-EDITOR.md`, ROADMAP section 44): the **Font Editor**, a native C and SDL2 app (not in the image) that touches up ANSIapps Mono with the pad, its **multi-cell glyphs** (the 677 names more than one cell) first, one canvas across the seam; its edits are text (`edits-ansiapps-mono.txt`) that a person carries to the font's own repository (the Python merge into R3i6nos Mono's build is gone with that font; ROADMAP section 44). `fontedit --font FILE.bdf` edits other bitmap fonts. **Built and self-tested; untested on a unit.**
- `tools/ffmpeg-min/`: the minimal GPL ffmpeg (one 5.3 MiB binary: the decoders NTTFiles' Play tab and Diskette's audio and video lists need, WebP/TIFF/PSD stills, and Rec demo's H.264 + AAC encode; `scripts/build-ffmpeg-min.sh` builds and checks it; `configure_rootfs.sh` installs it at `/usr/bin/ffmpeg` with its GPL terms; ROADMAP section 20).
- `/usr/bin/nttplay` (built by `scripts/build-nttplay.sh` from ansiapps-packages, installed by `configure_rootfs.sh`, always in the image; ROADMAP section 27): Neumetik's players as a command-line tool, `nttplay probe FILE` and `nttplay decode FILE` (16-bit stereo PCM on stdout, like ffmpeg's pipe), for NTTFiles and Hydrolik. **nttplay is the only decoder of the ansiapps formats, and there is one copy of it (rule 15).**
- `/usr/bin/nttview` (built by `scripts/build-nttview.sh` from `~/Coding/ansiapps-packages/c/nttview`, only read; installed by `configure_rootfs.sh`, always in the image; ROADMAP section 45): the retro picture decoder as a command-line tool, `nttview probe FILE`, `nttview decode FILE` (a PNG on stdout), `nttview formats`, with `nttview-report` and `nttview-demo` (`tools/nttview/`). Like nttplay (rule 15) it is **the one decoder of retro pictures and there is one installed copy**: frontends run it, none carries its own. RECOIL (MIT) inside; the nttview source stays proprietary. **Untested on a unit.**
- `tools/runtimes/` (`docs/RUNTIMES.md`, ROADMAP section 33): the game-engine runtimes Pyxel, Ren'Py and Solarus (PortMaster's, pre-extracted, no mount, no root), each a manifest and a command; `scripts/build-runtimes.sh` makes `build/runtimes/r3i6nos-runtime-<name>.deb` (tool packages for `native_deb/` or `scripts/push-packages.sh`, not in the image), the menu lists games in a card's `Pyxel/`, `Renpy/` and `Solarus/` folders, `samples/` has one game each. **Built and tested in Docker; untested on a unit.** Third-party engines: rules 8-14 and 16 are for the makers that will be built on them.
- **MusiCue lives in its own private repository, `~/Coding/musicue` (moved out on 2026-11-22; ROADMAP section 36)**, the R36S port of the maintainer's web app Cue, now also to be built for other platforms. A native C and SDL2 app that is a user-installed package (not in the image), built on this repo's text-mode theme: `r36s/build-deb.sh` there makes `r36s/build/pkg/MusiCue.deb` and reads `theme/` and `NOTICE` from this checkout (`../r3i6nos`, or `R3I6NOS_DIR`); its line is in `scripts/ports.conf`. It has `musicue-sync` (Python), `musicue-render` (the Key and Tempo renderer) and a device report, power section and Rec demo; the theme headers are changed here, never copied there. **Built and tested in Docker and on a Mac; run on a unit in part (two reports, 2026-11-20).**
- `tools/dos-runtime/` (`docs/DOS-APPS.md`, ROADMAP section 46): **the DOS runtime** for ansiapps' DOS apps, DOSBox Staging 0.81.2 with r3i6nos's patches (changed-rows upload, a lighter FM emulator, long file names, the pad as keys and mouse), packed by `scripts/build-dos-runtime.sh` as `build/runtimes/r3i6nos-runtime-dos.deb` (a tool package, not in the image, GPL); the menu lists programs in a card's `DOS/` folders, Select + Start held leaves. **Built, tested in Docker and run on a unit** (2026-12-06, from temporary menu entries: pad, sound, Select + Start); the menu's `DOS/` listing has not.
- `tools/streamtools/` (`docs/STREAM-TOOLS.md`, ROADMAP section 34): yt-dlp, gallery-dl and streamlink as tool packages, the backends a native or LÖVE app runs for web video, pictures and live streams (yt-dlp with a private QuickJS-ng for YouTube's challenges; the image's ffmpeg-min joins streams); `scripts/build-streamtools.sh` makes `build/streamtools/r3i6nos-{ytdlp,gallery-dl,streamlink}.deb` (reproducible, every source hash-pinned, not in the image), updated through the catalog since yt-dlp goes stale in weeks; `.github/workflows/app-streamtools.yml` builds, tests and uploads them (artifact `streamtools-arm64`). **Built and tested in Docker plus one real YouTube request; untested on a unit.** Rule 15's one-copy idea applies: apps are frontends, none bundles its own.
- `tools/qjs-node/`: the shims and builder that turn a Node-style CLI into one QuickJS executable (`docs/QJS-CLI-PORTS.md`); an app's folder is only ever read, never copied in.
- `corpus/`: the test corpus, one file of each format the apps read (NTTFiles' ~130 and the other apps'), sorted into sub-folders (music, audio, images, art, video, documents, text, data, archives, disks, programs, fonts, models, apps; `corpus/README.md`), installed at `/opt/loveos/test-files` and copied to EASYROMS by `flash-macos.sh`; `scripts/build_corpus.sh` remakes it.
- `scripts/`: host-side tools. `check.sh` runs everything CI runs.
- `tests/`: Python (`unittest`) and Lua tests; no hardware needed.
- `vendor/`, `build/`, `local_hardware_assets/`: fetched, built or captured, gitignored.
- `docs/DEVICE-REPORTS.md`: the device report every R36S port has (rule 9) and its file format.
- `docs/POWER.md`: the power section every device report has (rule 14), and what the background work (the hot-plug daemon, the toast poll, the periodic jobs) costs the battery, and the `== power ==` section of `r3i6nos-report` that measures it on the unit.
- `docs/SCREEN-MIRROR.md`: the unit's screen on a computer or TV over a wired link (changed text cells to a web page, not VNC); the `== usb gadget ==` and `== usb ethernet ==` sections of `r3i6nos-report` answer what the OTG port can do (ROADMAP section 28).
- `docs/HOTPLUG.md`: the toast over the top bar when headphones, a USB device or DC power is plugged in or out (rule 13); `r3i6nos-hotplug` writes the events, `theme/r3i6nos_toast.{h,lua}` show them.
- `docs/DEMO-RECORDINGS.md`: Rec demo, the screenshots and video every R36S port records to a `Demo` folder (rule 11).
- `docs/TWO-SLOT-SETUP.md`: the console prepares its own card from the original (`overlay/usr/local/bin/r3i6nos-setup`, a no-op on every normal boot; the web guide at r3i6nos.ansiapps.com/bootdisk is in the ansiapps-site repo); trials T1-T10 are untested on a unit.
- `docs/SAVED-SETTINGS.md`: the menu's saved settings (Wi-Fi network and key, time zone, clock, sound levels, battery history) kept on the data card by `overlay/usr/local/bin/r3i6nos-persist` (ROADMAP section 37): restored on a fresh system card before the menu, saved at shutdown and on a change; the Wi-Fi key (made from the password, which is never stored) on exFAT/FAT is readable by anyone who holds the card. **Untested on a unit.**
- `docs/STORAGE.md`: the two card slots: the system card (TF1, `/roms`) and the data card (TF2, `/roms2`), mounted by role by `r3i6nos-cards`.
- `docs/APP-DATA.md`: where an app keeps its data (rule 16): the data card first, the move and merge offers, the one engine `r3i6nos-appdata`.
- `docs/PACKAGES-OTA.md`: adding and upgrading `.deb` bundles over the network or SSH with no card out: `r3i6nos-pkg` (install, install-love, check, get, update), `scripts/push-packages.sh`, the signed catalog (`scripts/publish-packages.sh`, `scripts/catalog.py`) and system packages with rollback (the root helper `r3i6nos-sysupdate`, `scripts/build-system-package.sh`) are built (ROADMAP section 29 phases 1, 2, 3 and 5; the signing key is the maintainer's, made once with `publish-packages.sh keygen`); Settings > Packages, Roll back and Move are still proposed.
- `docs/BRAND.md`: the logo (the butterfly "3i6", grey "r" and "n", no "os"); the boot logo is `docs/brand/boot-logo.png`, made into the BMP by `scripts/make_boot_logo.py` and put on BOOT by `inject-boot.sh`. The art is the maintainer's: never redraw it.
- `apps/portmaster/` and `docs/PORTMASTER.md`: PortMaster (third-party, MIT) packed as a default app for testing (`scripts/build-portmaster.sh`); it keeps itself and its ports on `/roms/ports`, runs as the login user, installed ports are menu entries of type `port`; rules 8-14 and 16 are for apps made for r3i6nos and do not apply to it; **untested on a unit**.
- `docs/hardware-findings.md`: what the stock card showed (kernel 4.4.189, no panfrost, boot flow). Read it before touching boot or graphics.

## Rules

1. **Say what was not run on a real R36S.** The image and its apps have
   run on a real unit since 2026-11-09 (device reports in each repo, the roadmap's sections 8-17), but a claim about behaviour on the
   device is "untested" until a report or the maintainer says otherwise (ROADMAP section 2). The gamepad mapping is measured
   (memory: R36S controller mapping), not assumed.
2. **No copyrighted or proprietary content in the repo, in CI artifacts or in a release:** no ROMs, BIOS files,
   or proprietary emulator assets. **The Mali GPU blob (`libmali`), kernel modules,
   bootloader and boot files come from the user's own card at flash time
   (`capture-card.sh`, `inject-boot.sh`, `inject-rootfs.sh`) and live only in
   the gitignored `local_hardware_assets/` and on that user's cards.** Record the licence and source of every
   vendored base, kernel or runtime.
3. **Only RK3326 R36S boards.** Allwinner and other clones (spec section 1)
   must never get this image; keep the identification steps in the flashing docs.
4. **Overlay scripts stay small and dependency-light** (bash, Python 3
   standard library): they run at boot on 1 GB of RAM. Path overrides go
   through `R3I6NOS_*` environment variables so tests can run on a laptop.
5. **The menu never scrolls:** whole pages, `Page n/m` in the foot.
6. **No telemetry, no network at boot, no accounts.** Settings > Network and SSH (`docs/NETWORK.md`) and About's Check for updates (`docs/ABOUT.md`) only act when a person chooses them; SSH is off and has no shared host keys in the image.
7. **Keep the user's data safe:** the games card (`EASYROMS`) is theirs. Boot
   scripts only read it; never format, repartition or delete from it. **One exception (2026-11-11, `docs/TWO-SLOT-SETUP.md`):** the setup service may add and
   format the games partition on the card it is setting up, only when that card has no partition 3 and the space after ROOTFS is empty; never on any other card. **Second exception (2026-11-16, `docs/STORAGE.md`, "Format the data card"):** Settings > Data card may erase, partition and format the card in the second slot, only when a person chose it and confirmed (the dialog starts on No); the root helper `r3i6nos-format` never touches the boot card and refuses when it cannot tell which card that is. **Third exception (2026-11-17, `docs/APP-DATA.md`):** `r3i6nos-appdata` may delete files from `<App>/` on the system card, only after a person chose Move all or Merge in the app's dialog and only after each file's copy is verified on the data card; never anything outside `<App>/`. **Fourth (2026-11-17, `docs/PACKAGES-OTA.md`):** `r3i6nos-pkg install` may write `native_deb/<name>.deb` (and its `.prev`) on a card and `remove` may delete them, only when a person ran that command; the boot-time watcher still only reads. **Fifth (2026-11-30, `docs/STORAGE.md`, "Housekeeping at boot"):** `r3i6nos-tidy` may delete, at every boot, the platform litter a computer leaves on BOOT and both cards (macOS `._` AppleDouble files, `.DS_Store`, Windows `Thumbs.db`, each only when its signature matches, and `.fseventsd`, `.Spotlight-V100`, `.TemporaryItems` at a volume's root); never a waste bin, never through a symbolic link, never on a setup boot.
8. **Every app made for r3i6nos starts from the r3i6nos-ansiapps theme** (`theme/`, `docs/R3I6NOS-ANSIAPPS-THEME.md`): the font is **ANSIapps Mono, the only font of every app, native or LÖVE** (10x20; its CP437 characters are the
   font's own; `docs/ANSIAPPS-MONO-FONT.md` is the guide and the policy), **64 columns by 24 rows** on the 640x480 screen, row 0 the reserved top bar, rows 1-20 the display view, rows 21-23
   the three-row command line (reply, prompt, status), list dialogs and their button rules as KlamANSI does them, only the 16 VGA colours in
   pairs that pass 4.5:1 (**a native app may offer true-colour themes instead, opt-in, as NTTFiles does since 2026-11-16: slots 0-15 keep
   their roles, every pair of every theme still passes 4.5:1, **Nord is the default** (the UI kit, maintainer 2026-12-03; NTTFiles, Font Editor, IO Checker since 2026-12-09), VGA Classic stays a choice; `docs/R3I6NOS-ANSIAPPS-THEME.md`, "True colour"**), nothing scrolls. New apps, LÖVE or native, copy the menu's structure; an app that cannot follow it says why in its README.
   The font is MIT, copyright Joash Chee (since its 0.2.2): keep `NOTICE`, `theme/font/ansiapps-mono/` (`LICENSE-MIT`, `README.txt`; `OFL.txt` only repeats the MIT text for other repos' builds) and the headers of the generated font files intact; never hand-edit them, change the font in its repository and re-run `scripts/build_ansiapps_font.py`.
9. **Every R36S port has a device report** (`docs/DEVICE-REPORTS.md`): one action on the unit (an app's Start menu item
   **Device report** and a `--report` flag; a command-line tool's `<command>-report`, which Settings > Device reports starts)
   that checks and measures what only the R36S can answer (the system, the pad's GUID, sound, the games card and its filesystem,
   speed against the app's goal, peak memory, every "untested on the unit" item a program can answer) and writes
   **`<App data folder>/r36s-report.txt`** (`$R3I6NOS_APP_DATA`, rule 16; `/roms/<App>/` or `/roms2/<App>/`) for Claude to read: `STATUS key: value` lines (PASS, FAIL, INFO, SKIP), sections, a summary,
   and `end` last. **A report that needs a setup (a charger out, an adapter or a cable in, headphones) lists it first on a screen and waits for a keypress** (A runs, B cancels; `docs/DEVICE-REPORTS.md`, "Setup the report needs"). **One that must be run several times counts them ("run 2 of 3": a `# RUNS: n` header, a file for each run, never one replacing another)**. Native ports use `theme/r3i6nos_report.h`; tools get `tools/qjs-node/report.py` from `package-tool.sh`. A new port
   is not done until its report exists and is tested; when a report comes back, update the port and both roadmaps from it.
10. **Every R36S port has a local build script** that makes its card file on this Mac with one command and no arguments: a native or
   tool port's **`r36s/build-deb.sh`** in its own repo (Docker only; it builds in Debian 12 arm64 and runs the package's self-test;
   `--clean-room` also installs it with `deb_watcher.py` in a clean Debian 12), a LÖVE port's `scripts/build.sh`. It fetches what it
   needs (a pinned tarball, checked by hash) or says where to put it, and leaves the file where the `PORTS` list (`scripts/ports.conf`, read by
   `flash-macos.sh` and **`scripts/build-ports.sh`**, which refreshes every port's build in one command) looks for it; that list names the script as
   the port's build command. A new port is not done until its script has been run and its line is in `scripts/ports.conf`.
11. **Every R36S port has a Rec demo** (`docs/DEMO-RECORDINGS.md`) next to its Device report: an item **Rec demo** in its menu right after
   **Device report** (and a `--rec-demo` flag; a command-line tool's `<command>-demo`, which Settings > Rec demos starts). It first opens a
   **checklist of the hero features** (all ticked) so the person picks which ones the demo shows; then it runs the real app through a scripted
   tour of the ticked ones on a **pre-generated demo file** (original, made by a script in the port, using every hero feature in the port's README
   hero list) and saves, in **`$R3I6NOS_APP_DATA/Demo/`** (rule 16): numbered PNG screenshots of the running app, **`demo-<timestamp>.mp4`**
   (30-90 s, with the app's own audio; the timestamp is `YYYYMMDD-HHMMSS`), a copy of the demo file and `rec-demo.txt` (the log, in the report
   grammar, `end` last). **The video always opens on the app's splash screen (rule 12) with a clear version line: the version, the git commit and the
   date**, so a video says which build made it. **While it runs, everything else is locked out:** no input but a cancel, the menu's and other
   processes' work paused or stopped, so the unit's full power goes to this one task, and a **progress bar** (step, bar, time) shows. The tour
   drives the app's real input path on a stepped clock, so a recording is the same on any unit. A new port is not done until Rec demo
   exists and a self-test checks the tour covers every hero feature; say untested what has not run on the unit.
12. **Every R36S port has a splash screen** made to the r3i6nos-ansiapps theme (rule 8; KlamANSI's is the example): the app's name and art on the 64x24
   screen, the version, commit and date, and the load's progress and any error, shown at once at start and before anything heavy runs. Rec demo's
   video starts on it.

13. **Every R36S port shows the hot-plug toast** (`docs/HOTPLUG.md`): when the 3.5 mm headphone jack, a USB device (OTG) or the DC power port is plugged in or
   out, a **toast over the top bar flashes for 3 seconds** saying what changed (from `/run/r3i6nos-hotplug/events`, written by the root service `r3i6nos-hotplug`;
   `theme/r3i6nos_toast.h` for native ports, `theme/r3i6nos_toast.lua` for LÖVE). **A failure stays until a key is pressed**, and that key is used up (it clears the
   toast and does nothing else). A new port wires it in (poll each frame, `key` first on every input, draw after composing) and says untested what has not run on the unit. It also announces a pad, the battery (low, critical, full) and the TF cards in and out. **A Rec demo shows no toast; a failure stops and closes it, then the failure(s) show** (rule 11).
14. **Every R36S port's device report has a `== power ==` section, for making the port use less energy** (`docs/POWER.md`; reference:
   `power_section` in `overlay/usr/local/bin/r3i6nos-report`). It measures, from `/proc` and `/sys` only, in one window (30 s by default, on
   battery): **the port's own process** (CPU as a % of a core, wake-ups a second, resident and peak memory, and its busiest threads), **the
   draw in mW** (`current_now` x `voltage_now`, only while the battery says `Discharging`; otherwise one SKIP that says to unplug) with the
   time left at that draw, and the **busiest other processes**, so a surprise shows. It measures **two states** where the app has them: **idle**
   (open, nothing pressed, which must cost almost nothing: block on input or a timer, redraw only when something changed, never a busy loop,
   never `vsync` at 60 fps for a still screen) and **working** (the hero features, as Rec demo's tour drives them). Each has a **goal** (a
   missed one is a `FAIL` line), and a final `INFO` line says what to cut first. Rec demo's tour is the load, so a number is the same on any
   unit. **A new port is not done until its power section exists and is tested**; say untested what has not run on a unit, and repeat on a
   unit at 100%, 50% and 20% charge before trusting a small difference. When a report comes back, fix what it flags and put the new figures
   in the port's roadmap (the menu's 60% idle, found by it on 2026-11-12, is the example).

15. **One nttplay, one installed copy per platform.** nttplay (Neumetik's players as a command-line tool) is the only decoder of the ansiapps formats, so
   what they support cannot drift between apps. **Every app that plays them is a frontend that runs it and nothing else decodes:** NTTFiles is the file
   browser frontend, Hydrolik the music player frontend, and the next ones follow. **No frontend, package or card file carries, bundles or builds in its own
   copy of nttplay, or links Neumetik's readers.** The platform installs it once and every frontend finds that copy (on r3i6nos the image's
   `/usr/bin/nttplay`, from `scripts/build-nttplay.sh`; on another platform its one installed location, found on the `PATH` or named by `$NTTPLAY` or the app's
   own variable such as `R3I6NOS_NTTPLAY`); a frontend that cannot find it says so on screen. A format that is missing, or a sound that is wrong, is fixed in
   Neumetik, and every frontend gets the fix when that one copy is rebuilt. A test or development run may build a copy to decode with, but it is never packed.
   A port's build script fails if its package contains nttplay (Hydrolik's does).

16. **Every app made for r3i6nos (native or LÖVE) keeps its data on the data card when a valid one is in, and in one place only** (`docs/APP-DATA.md`). **On every launch,
   after its splash (rule 12) and before heavy work,** an app calls `r3_appdata_init("<App>")` (`theme/r3i6nos_appdata.h`; LÖVE: `appdata.init("<App>")` from `theme/r3i6nos_appdata.lua`, user data through `io.open`, not `love.filesystem`; the engine is
   `r3i6nos-appdata`, written once) and uses the folder it returns, `$R3I6NOS_APP_DATA`, for every write and every read of user data; it never builds
   `/roms/<App>` or `/roms2/<App>` itself. The check looks at **both** cards' `<App>/` folders: **(a)** a valid data card (mounted by role, writable,
   64 MiB free) and data only on the system card: **offer to move all of the app's data to the data card** (default Not now; Keep is remembered
   against the card's id); **(b)** data on both: **offer to merge into one card** (data card recommended; same path with different content keeps the
   newer and puts the other in `.merge-conflicts/`, never deleted); **(c)** no valid data card: use the system card, no question; the data card was
   used before and is now out: say "Needs the data card", never crash. **Copy, verify (size and SHA-256), then delete the source file; a journal
   resumes a power-cut; only `<App>/` is touched; free space and battery are checked first** (rule 7's third exception). Unattended runs (`--report`,
   `--rec-demo`) never ask and never move: they use the resolved folder. A new port is not done until it calls `r3_appdata_init` / `appdata.init`, names its folder (`DATA_DIR` in `app.conf`), its report
   and Rec demo write to `$R3I6NOS_APP_DATA`, its README lists what is app data, and its self-test covers the card-out case; say untested what has not
   run on the unit. A third-party game in `Love 11.5/` or `Love 12.0/` is not an r3i6nos app and is exempt.

17. **Every app made for r3i6nos has a main menu and follows the input mapping** (`docs/r3i6nos-mapping.md`; ROADMAP section 39). **L1 + R1 opens the main menu,
   whose first items are, in this order: About, Colour theme, Keymap (the app's input map: help, test, remap; mapping doc), Device report (rule 9), Rec demo (rule 11), Benchmark, Quit**, then the app's own. Never
   renamed, reordered or missing; **Benchmark alone is hidden when the app has nothing to measure.** **Quit is how an app is left, and only the main menu's Quit leaves (no pad button, chord or keyboard key, desktop builds included: no Esc, no Q): r3i6nos apps do not use
   Select + Start to leave.** Keyboard: backquote the main menu, backslash the contextual menu. A panel may remap the one-touch buttons while it has the focus. The system chords are the same everywhere: L2 + R2 the contextual menu, **Fn the next panel (a carousel; Fn is only ever the
   panel key, never a modifier)**, L1 + Fn the first panel, R1 + Fn the previous panel. The one-touch buttons (D-pad, A, B, X, Y, Select, Start) are the app's
   own, from what it does, the document's table being the default; the right stick and D-pad move the selection, the left stick the cursor or pointer, with
   FM1-NTT's stick dead zone (0.35) and a conservative top rate (6 steps a second, the pointer 120 px/s); **R1 held is "increase": up/down become Page up/down, left/right Home/End, the pointer 3 times as fast**. **The virtual mouse (L3) and virtual keyboard (R3) are per app: an app says whether it has them. While one shows it
   overrides Select and Start (and, for the keyboard, the D-pad and the face buttons).** A new app is not done until it has the menu with these items and a
   self-test that checks them; an app that cannot follow the mapping says why in its README. A third-party game or port is exempt and keeps
   `r3i6nos-portquit`. **Built so far (2026-11-20):** the C theme has the reader and the menu (`theme/r3i6nos_input.h`, `theme/r3i6nos_mainmenu.h`) and the native IO Checker, MusiCue and (2026-11-20) NTTFiles follow them (the C theme's Keymap has help and test, not remap yet: `theme/r3i6nos_keymap.h`); the Lua theme has the reader and the Keymap (`theme/r3i6nos_input.lua`, `theme/r3i6nos_keymap.lua`) and the boot menu follows them (2026-11-24; Quit powers the unit off; its own Rec demo and report flags are open); the other LÖVE apps still leave with Select + Start until each has Quit.

18. **Every wait shows a progress bar** (`docs/DEVICE-REPORTS.md`, "Progress"; `docs/R3I6NOS-ANSIAPPS-THEME.md`). Whenever a person has to wait for something to finish
   (a load, a scan, a copy or move, a fetch, a render or an encode, a format, an install, an update, a report, a recording), the app shows a **determinate progress bar**
   (step, bar, time so far; a percentage or `n of m`) from the moment the wait starts, never a frozen screen or a bare "please wait". Where the total is truly unknown
   the bar is replaced by a moving indicator plus a counter and the time, and the code says why. **The Device report always has one** (rule 9): every report, in the
   app (`--report` and the menu item) and from Settings > Device reports, writes its `progress` (`step`, `steps`, `doing`) from the first check and shows the bar over
   the whole run, including each pass of a multi-run report. Rec demo (rule 11) and the splash's load (rule 12) already do. A new app is not done until each wait
   it has shows a bar and its self-test checks that the report's progress reaches `step = steps`; say untested what has not run on the unit.

19. **Every R36S port actively considers the hardware for speed** (the maintainer, 2026-12-05; the checklist and what is known are in **`docs/PERFORMANCE.md`**): **real-time priority** (sound and other deadline threads,
   `docs/SOUND.md`), **more cores and threads**, the **CPU's own instructions** (build for the Cortex-A35, never `-march=native`), the **GPU** (OpenGL ES), the **video decoder and 2D engine**, the runtime (LuaJIT), memory,
   storage and anything else the board has. Its README has a **Performance** section saying for each *used*, *not used* (why) or *to try* (a roadmap item), with the figures; measured per thread before and after where possible,
   weighed against the battery (rule 14). A new port is not done until that section exists; say untested what has not run on the unit.

## Check before committing

**Shell: never write `A && B || C`** (CI's older shellcheck fails it as SC2015 and the Mac's does not): use `if ...; then ...; else ...; fi` or one `[ x ] || fail` per line. `scripts/check.sh` has a grep step for it.

`scripts/check.sh` (Python tests, Lua test, `bash -n`, shellcheck). Report
tools that were not installed rather than calling the run clean.
**While working on one native app**, `scripts/check.sh --app <folder under apps/>` (for example `io-checker-native`; add `--theme` when the theme headers changed) runs only that app's compile, `--selftest`, Python tests and scripts' lint in seconds (`scripts/check-app.sh`). It does not replace the full `scripts/check.sh` before a commit that touches anything else.
