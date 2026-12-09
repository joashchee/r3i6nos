# Default apps

> New apps start from the r3i6nos-ansiapps theme (`docs/R3I6NOS-ANSIAPPS-THEME.md`), whose font is **ANSIapps Mono** by default (`docs/ANSIAPPS-MONO-FONT.md`): print icons, status, gamepad and key glyphs by name from it. The IO Checker and Commander are on it.

Built into every image (`/opt/loveos/defaults`), so the menu is never empty: **native `.deb` apps only** (Commander, the native IO Checker, and PortMaster for testing; since 2026-11-18 the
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
  [page]` draws a page to a file; `--report` writes the device report without a window (over SSH; with no window it has no power windows, CLAUDE.md rule 14: the Device report item in the app measures the idle list and the Motion pattern). Commander: `commander --report` (a window; the power section: idle, then identifying the test corpus).

**Leaving:** B or Quit on the list, or hold Select+Start (raw 13 and 14) for a second, which goes back to the list from any page. (The IO Checker's own; Commander and MusiCue leave only from the main menu's Quit.)
The input page goes back by itself after **15 seconds** without input (counted down in the last 10), so a dead Select or Start cannot
trap anyone. Esc on a keyboard.

**Button numbers** on screen count from 1, as LÖVE does; the layout is the measured one (`docs/hardware-findings.md`). Power and
the volume keys are not joystick buttons: their pills light from keyboard key events, if the system delivers them (not yet seen).

**Not run on a real R36S** in this form. Tested here: the logic, every page as text, the file checks and report in temporary folders,
the LÖVE app under a fake LÖVE, and the native build's self-test and screenshots.

## Commander, the file manager

`native_deb/Commander.deb` (`commander-native/`, C and SDL2): a two-panel file manager in the style of Norton Commander and Midnight
Commander, and the first app on the **r3i6nos-ansiapps theme** (`docs/R3I6NOS-ANSIAPPS-THEME.md`, C header `theme/r3i6nos_ansiapps.h`).
Row 0 is the top bar (free space), rows 1-20 are two 32-column panels (the active one double-framed, 18 entries a page, `Page` as `n/m` in
its edge), rows 21-23 are the command line: a tip or the last result, the folder as the prompt (or the line being typed), and the selected
file's mode, size and date with its place in the list (a progress bar while it works). **The panels start (2026-11-20): with a valid data card in, the left on it (`/roms2`) and the right on the system card (`/roms`); otherwise the left on `/roms` and the right on `$HOME`.**

| Button | Does |
|---|---|
| D-pad up / down | move |
| D-pad left / right | switch panel (the left panel is active after left) |
| R1 + up / down, R1 + left / right | page up / down, first / last entry (R1 held is "increase", `docs/r3i6nos-mapping.md`) |
| Fn, L1 + Fn, R1 + Fn | the other panel, the left panel, the other panel (in the viewer: next, first, previous tab) |
| right stick | the same as the D-pad, up to 6 steps a second |
| A | open a folder, or view a file (see **The viewer** below) |
| B | parent folder (the folder you came from stays selected); cancels a running job |
| X | tag / untag the entry and move down; **Y** tags all or none |
| Start, or L2 + R2 | the commands menu: View, Copy, Move, Rename, Make directory, Delete, Tag all, Untag all, Sort by, Hidden files, Swap panels, Other panel = this folder, File colours |
| **L1 + R1** | **the main menu (rule 17):** About, Colour theme, Keymap (help for the folders and the viewer, and a test that shows each press), Device report, Rec demo (not built yet), Quit, then Commands. Benchmark is hidden: the report times the playback and the identifying. **Only the main menu's Quit leaves the app** (not B, not Select + Start, not a key) |

A keyboard works too: F2 rename, F3 view, F5 copy, F6 move, F7 new folder, F8 delete, ` (backquote) the main menu, \ (backslash) the commands menu, Tab switch panel, Insert/Space tag.
**Device report** (main menu, or `commander --report`) asks first (A runs, B cancels; unplug the charger for the battery's draw), then writes `r36s-report.txt` in Commander's data folder: the system, the power section, and **`== playback ==`** (`docs/PLAYBACK.md`): every way Commander plays something, timed, with advice on the cores, the GPU and the VPU.
Rename and new folder use the command line: Up/Down step the last letter through a list, Right adds a letter, Left deletes one, A accepts,
B cancels (a keyboard just types).

### The viewer

A on a file works out what it is from its bytes (magic numbers first, then the name, then a look at the bytes: the same order of rules
the ansiapps catalogue app Diskette uses, rewritten in C in `formats.h`) and opens it in tabs. **Left/Right** (or X/Y) switch tabs,
**Up/Down** and L1/R1 turn pages, L2/R2 go to the first and last page, A or B close it. It opens on the most useful tab: the picture,
the art or the contents when there is one, else the text, else Hex for unknown binary data.

| Tab | Shows |
|---|---|
| **Info** | the type and category, the exact size, and that format's details (below) |
| **Picture** | PNG (every colour type and depth, interlaced), JPEG (baseline; a big photo is decoded at 1/8 size, which is still sharper than the screen; EXIF orientation applied; a **progressive** one through `ffmpeg` when the unit has one, otherwise Info says so), GIF (first frame), BMP (1-32 bits, RLE), ICO/CUR, TGA, QOI, PCX, PBM/PGM/PPM, **Colours** (2026-11-16, maintainer's request): the panels are in **true colour** and each kind of file has its own: folders, links, archives, pictures and ANSI art, sound and tracker music, video, documents, source and data, disk images, packages and ROMs, programs and hidden names (`filekind.h`, by name only: nothing is opened, and the execute bit is not used, because the games card shows every file as executable). **Start menu > Colour theme** picks one of **13 themes** (`theme/r3i6nos_themes.h`): VGA Classic (the 16 DOS colours; the default until 2026-12-09, now **Nord**), Dark, Light, High Contrast, Solarized Dark and Light, Nord (the default), Gruvbox Dark, Dracula and four monochromes (White, Green, Amber, Paper). The picker shows each theme as the cursor reaches it, **A** keeps it and **B** puts the old one back. **File colours** in the same menu turns the kind colours off. Both are kept in `settings.conf` in Commander's **app data folder** (`theme=` and `file_colours=`; `R3I6NOS_COMMANDER_CONF` names another file) and read at start (**2026-11-17, CLAUDE.md rule 16:** that folder is `Commander/` on the data card when a valid one is in, else on the system card; at each start Commander asks to move its data to the data card, or to merge it when it is on both, `docs/APP-DATA.md`; **app data is `settings.conf`, `r36s-report.txt` and `Demo/`**, nothing else: what Commander browses is not its data); `commander --theme "Nord" --screenshot out.bmp` draws one. Every colour pair of every theme passes 4.5:1 (`tests/test_themes.c`, `commander --selftest`). The viewer's pictures, ANSI art and videos keep their own colours; the viewer's text pages, the dialogs and the toast follow the theme. The screen mirror shows the nearest VGA colours. **Untested on the unit:** how the themes look on the R36S's own panel (its gamma and the 640x480 LCD), and whether the many-coloured file list is readable at arm's length.

**Aseprite sprites** (`.ase`, `.aseprite`; below), and WebP, TIFF and PSD (these three through `ffmpeg` when the unit has one, otherwise Info says so), drawn over the whole display view: a small one enlarged by a whole number, a big one shrunk, transparency on a dark checkerboard |
| **Art** | ANSI art (escape codes, iCE colours, 256 and 24-bit colours brought to the 16), NFO and DIZ (code page 437), BIN, XBin (its palette and font, packed or not), ArtWorx ADF, iCE Draw IDF: drawn with the VGA font at its own 8x16, 25 rows a page (wider art in narrower cells, so nothing scrolls sideways) |
| **Contents** / **Text** / ... | what is inside: the files of a ZIP (and LÖVE `.love`, jar/apk, msix, `.mxl`), TAR, `.tar.gz`, `.tar.xz`, `.tar.zst`, RAR 4/5, Cabinet, cpio, LHA, ar, ISO 9660 (the top folder); a `.deb`'s control file and file list; a disk image's partitions (MBR or GPT) with each one's filesystem and label; the text of a PDF, RTF, HTML, docx/pptx/xlsx, odt and EPUB; a `.gz`, `.xz` or `.zst` unpacked; a tracker module's instrument names and message; a MIDI's names, lyrics and markers; an SQLite database's tables; a dBase table's fields; a program's libraries |
| **Text** (**Source** next to a document's Text) | the file as text: UTF-8, UTF-16 with a byte-order mark, or code page 437 byte for byte when it is not UTF-8 (DOS text and NFO files) |
| **Play** | sound and video, which start at once: **A** pauses and plays on (or plays again from the start once it has finished), Left/Right leave the tab and stop the sound, B closes. **A Rec demo's own files** (`docs/DEMO-RECORDINGS.md`): the `demo-<time>-frames.r3f` Rec demo keeps after every run (the latest only) plays by itself, drawn with the theme's renderer and with the `demo-<time>.wav` beside it as its sound; a PCM `.wav` (8 or 16 bit, mono or stereo) plays by itself; the `demo-<time>.mp4` and any other video or sound (MP3, Ogg, FLAC, AIFF, a WAV that is not PCM) play **through `ffmpeg` when the unit has one** (no H.264 or AAC decoder is built in; the image installs `tools/ffmpeg-min/`, a 5.3 MiB build, as `/usr/bin/ffmpeg`: ROADMAP section 20): it decodes to raw frames and PCM on pipes, so the picture shows in the display view and nothing else opens. Without ffmpeg the Info tab says so. **MIDI, RMID, the Tracker's module formats and music written as text** (ABC, MusicXML, MML, ...) play through **`nttplay`** (Neumetik's players as a command-line tool, always in the image at `/usr/bin/nttplay`; `R3I6NOS_NTTPLAY` names another; ROADMAP section 27): `nttplay probe` gives the length (or its own reason when it cannot read the file, which Info shows), `nttplay decode FILE -ar 44100` the sound on a pipe; without it Info says so and the file falls back to its text or bytes. Picture and sound keep time by the sound's own clock. **MIDI, tracker modules, music as text and Monkey's Audio (`.ape`) play through `/usr/bin/nttplay`**; Info then also shows what `nttplay probe` knows and the file's own readers did not (title, artist, album, genre, date, copyright, length, channels, where a repeat comes back to, message). |
| **Hex** | the bytes (the first 4 MiB) |

**Aseprite sprites** (`.ase`, `.aseprite`: pixel art made on a PC; read only, no editing; `apps/commander-native/ase.h`, written from the public file-format description with no library) open on **Picture** with frame 1. On a sprite with more than one frame **Left/Right step the frames** (and wrap round) and **X/Y change the tab**; the foot says `frame 2/5, 100 ms`. The frame is the visible image layers laid in order, each cel raw or zlib-compressed (or linked to another frame's cel, which keeps its own offset and opacity), with layer and cel opacity, the cel's offset, the layer's background flag and the blend modes normal, multiply, screen, overlay, darken, lighten, colour dodge, colour burn, hard light, soft light, difference, exclusion, addition, subtract and divide; 32-bit RGBA, 16-bit grayscale and 8-bit indexed (through the palette, new or old chunk, with the transparent index). A layer hidden by its own flag or by a group above it is not drawn. **Not drawn, and said so** (the foot says `some layers not drawn`, Info's **Not drawn** line says which): tilemap layers, the blend modes hue, saturation, colour and luminosity, and the opacity or blend mode of a group (only its visibility is honoured). **Info** gives the size, colour depth, the frame count with every frame's time, the layers (name, group, tilemap, hidden: the first 12), the tags (name, frames, direction: the first 8), and for an indexed sprite the palette size and the transparent index. A sprite bigger than 24 megapixels or a file over 32 MiB opens on Info and says why. **Untested on the unit:** the speed of a big sprite sheet with many frames and layers on the RK3326 (each frame step composites every visible layer again), and how the frame stepping feels on the pad.

The rest of what Rec demo writes needs nothing new: the numbered PNGs open as pictures, `rec-demo.txt` and `demo-ffmpeg.log` as text, and the copy of the demo file by its own type.

What **Info** knows, by family:

- **Pictures:** dimensions, colour type and depth, interlacing, resolution, PNG text chunks and APNG frames, JPEG coding (baseline,
  progressive, CMYK...) and EXIF (camera, lens, date taken, exposure, aperture, ISO, focal length, flash, orientation, GPS present),
  GIF frames and looping, ICO's pictures, Aseprite frames, layers, tags and palette, WebP (lossy, lossless, extended), HEIC/AVIF and PSD size, SVG width/height/view box, TIFF tags.
- **Sound and music:** WAV (coding, rate, channels, bits, length, INFO tags), AIFF, FLAC (stream info, Vorbis comments, cover art), MP3
  (ID3v1 and v2.2-2.4 tags, MPEG version and layer, bit rate, VBR length from Xing/VBRI), Ogg Vorbis/Opus/FLAC/Theora (comments, length
  from the last page), MIDI (format, tracks, timing, tempo, time and key signature, notes and channels, length through tempo changes,
  RIFF RMID too), MOD, S3M, XM, IT, MTM, STM (title, channels, patterns, instruments, tracker), Neumetik's `.ntt`, and the names of
  AHX, HivelyTracker, Sawteeth, Klystrack, Musicline, ProTrekkr, DigiBooster, OctaMED, Oktalyzer and more. Music as text (ABC,
  MusicXML, kern, ChordPro, Alda, MML...) is named, with ABC's and MusicXML's titles.
- **Video:** MP4/MOV/M4A (brand, length, tracks and codecs, size, iTunes tags), Matroska/WebM (title, length, codecs, size, sound),
  AVI (size, frame rate, length, codecs), FLV, MPEG.
- **Archives and disks:** the counts and sizes above, compression ratio, encryption, comments; Office/OpenDocument/EPUB properties
  (title, author, dates, pages, words); a `.love`'s title and save folder from `conf.lua` (and whether `main.lua` is there); a `.deb`'s
  package, version, architecture and description; bzip2, lzip, 7-Zip, RPM details (xz and zstd are unpacked: their Info says what is inside); ISO volume, publisher, El Torito, Joliet.
- **Programs:** ELF kind, machine, loader, libraries, stripped or not, and **whether it runs on the R36S** (ARM64 Linux; 32-bit ARM and
  other machines are named as not); Windows PE (machine, GUI or console, .NET, build date), Mach-O, Java class version, WebAssembly, Lua
  and LuaJIT bytecode, scripts' interpreters.
- **Fonts:** TrueType/OpenType/TTC/WOFF names (family, style, version, designer, licence), glyph count, weight; WOFF2 and PSF console fonts.
- **Data and documents:** SQLite (page size, text encoding, writer's version, tables), dBase, Parquet, PDF (version, title, author,
  producer, pages, pictures, encryption), legacy Office, RTF, email (from, to, subject, date) and mbox (message count), BitTorrent
  (name, tracker, files), glTF/GLB, OBJ and STL (vertices, faces, triangles), SAUCE records on text art.
- **Text:** encoding, lines and the longest line, words, line endings, JSON well-formedness, CSV columns, XML root element, and counts
  for subtitles, playlists, calendars, contacts, cue sheets.

Everything reads with limits (32 MiB read for one page, 16 MiB unpacked from one member, 48 MiB to list a `.tar.gz`, `.tar.xz` or
`.tar.zst`, 5,000 entries listed, 24 megapixels decoded), so a huge or damaged file gives a shorter page, never a crash. Nothing is
written, except what Start does (below). Not done: 7-Zip, bzip2 and Brotli data are not unpacked (their archives are named and
described, not listed), arithmetic-coded JPEGs, HEIC and AVIF pictures are described but not drawn (WebP, TIFF and PSD are drawn through ffmpeg, when the unit has one), and
sound and video play only as the Play tab allows (above: WAV and Rec demo's frames by themselves, the rest through ffmpeg).

**Files inside archives.** On the Contents tab of a ZIP (and `.love`, jar/apk, msix), a TAR (plain, `.tar.gz`, `.tar.xz`, `.tar.zst`),
an `ar` archive or a `.deb` (its data part's files, under the control file), one member is picked, shown in the select colours, and
**Up/Down** move the pick (the page follows it), **L1/R1** go a page, **L2/R2** to the first and last member. **A** takes the picked
member out into a temporary file and opens it in the viewer, as any other file (a picture, text, another archive, up to 4 deep);
**B** goes back to the list at the same member, and the temporary file is removed. **Start** (Tab, F1 or `s` on a keyboard) extracts
the member into the other panel's folder under its own name, without its folders, and never over a file that is already there
(it says so). A folder, a link, an encrypted member, one packed by a method that is not supported (ZIP's deflate and stored are) and
one over 48 MiB say why they cannot be opened. A document in a ZIP (docx, odt, EPUB) still shows its text instead. A cpio (newc, CRC or old ASCII) opens the same way.
**7-Zip, RAR, Cabinet, LHA, ISO, lzip and `.tar.bz2` go through `bsdtar`** (the image's `libarchive-tools`): Commander runs `bsdtar -tvf` to list (5,000 members, 4 MiB of text, 30 s) and
`bsdtar -xOf` to take a member (48 MiB, 120 s), as an unprivileged child with a 700 MiB memory limit, then shows and extracts it as any other member. Without `bsdtar` those
formats keep their details page (and the native RAR, Cabinet and ISO lists). A 7-Zip, RAR or Cabinet with a password, a damaged one or a method libarchive lacks says it could not be unpacked. A plain `.bz2`
(no tar inside) is still only named: bsdtar cannot read it. (On the unit: untested.) Reopening the list after B reads the archive again, so a big
`.tar.xz` takes the same few seconds on the way back as on the way in (on the unit: untested).

**What it will and won't do:** copy and move go to the other panel's folder and **never overwrite unasked**: a name that already exists opens a dialog for it, **Overwrite**
(a file is replaced, a link replaced, a folder merged into the existing one; never a file over a folder or the reverse), **Keep both** (the new one is
`name (2).ext`, then `(3)`) or **Skip** (counted in the result); B cancels the whole copy before anything is written. Delete asks first with **No** preselected, says when folders are included, and never follows a link (a link is
copied as a link and deleted as a link). A folder cannot be copied into itself, and `/` is never moved or deleted. Work runs in
slices from the main loop with a progress bar, so B can cancel it (the half-written file is removed). A move on one filesystem is a rename; across
filesystems it copies, then deletes each item only after that item copied without error. Tagged entries are what an action works on; with none
tagged, it is the entry under the cursor. It runs as the `loveos` user, so system folders are read-only to it.

**Checked here** (by `commander --selftest`, run by `scripts/check.sh` and in CI under qemu): the file operations against a temporary folder
(copy, links, skipped names, copy-into-itself, move by rename and by copy, a failed copy keeping its source, delete not following links, cancel,
rename, new folder), the panels (sorting, hidden files, paging), every dialog, the viewer's tabs, and the formats: identification,
Info and Contents of 30 small files made in code by `make_selftest_data.py` (which writes `selftest_data.h`), with every picture
decoder checked against Pillow's pixels, and four Aseprite sprites made in code by `make_ase.py` (which writes `selftest_ase.h`: RGBA with hidden, group, tilemap, hue-blend, linked and multiply cels over three frames, grayscale, indexed and the old palette chunk) checked pixel by pixel against a plain composite written in the script, the frame stepping on the pad's keys, and `tests/test_ase.sh` (every cut length, every byte set to 0x00, 0xFF, 0x7F and 0x80, and 3,000 random damages, under the address and undefined-behaviour sanitizers). Looked at as pictures
(`R3I6NOS_FM_SHOTS=dir commander --selftest` saves each screen; `commander --view FILE --screenshot out.bmp` draws one file's viewer).
`commander --info FILE` and `--content FILE` print the two pages as text, for trying formats on a laptop. **Not run on a real R36S:** the
buttons, how it looks on the panel, speed on the SD card (and how long a big JPEG or a `.tar.gz` listing takes on the RK3326), and exFAT quirks (no permissions or links there, so copies of links to the card fail and say so).

## Font Editor (`fontedit-native/`, not in the image)

`native_deb/Font_Editor.deb` (C and SDL2, on the theme): touches up ANSIapps Mono with the pad, and other monospace bitmap fonts (`--font FILE.bdf`). Its first panel is the font's **multi-cell glyphs**
(the 677 multi-cell names: icons, key caps, shoulders, sticks, knobs, and the wide and tall versions), each opened whole on one canvas drawn across the seam between its cells. Edits are saved after every stroke to `FontEdit/edits-ansiapps-mono.txt` and are carried
to the font's own repository (`ansiapps-mono-font`; the importer is open, ROADMAP section 44). Controls, the file format, the rules it follows and what is untested: **`docs/FONT-EDITOR.md`**. Build: `scripts/build-native-local.sh fontedit-native`;
check: `scripts/check.sh --app fontedit-native --theme`.

## Adding an app: its own build, apart from the firmware

Each native app builds on its own; the firmware only bundles the results.

- `apps/<name>-native/app.conf` is the app's manifest (deb name, binary, package, source file, `THEME=1` to compile against `theme/`,
  `DEFAULT=1` to put it in the image, description). `scripts/build_native_app.sh <name>-native [--smoke]` builds that one app in a Debian 12 container
  into `build/native/<NAME>.deb`, and `--smoke` runs its `--selftest` under qemu. **`scripts/build-ports.sh`** refreshes every port and this repo's apps in one command (out-of-date or missing only; `--all`, `--list`, or names); **`scripts/build-native-local.sh <app>`** is the one-app version for any native app, and **`scripts/build-commander.sh`** is that for Commander with no arguments, on this
  Mac (Docker or Colima only, CLAUDE.md rule 10): it takes the version from `commander.c`, builds in `debian:bookworm` arm64, smoke-tests, and leaves `build/native/Commander.deb`
  (`--no-smoke` skips the test); it needs no firmware workflow. `scripts/check.sh` compiles and self-tests every `app.conf`.
- `.github/workflows/native-app.yml` is the reusable build (cache keyed on that app's files, smoke test, artifact `native-<name>-native-arm64`).
  An app's own `.github/workflows/app-<name>.yml` calls it on changes to that app (paths filter), by hand, and on a `<name>-v*` tag, which also publishes
  a GitHub release with the `.deb`. Copy `app-commander.yml` for a new app.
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
