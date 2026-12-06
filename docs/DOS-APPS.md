# DOS apps on r3i6nos: what it would cost (research, 2026-12-05)

**Status: research. The maintainer gave the exception for a DOS runtime (2026-12-05; ROADMAP section 46). No runtime package is built and nothing has run on an R36S.**

ansiapps now ships DOS programs (`ansiapps-dos`: IO Checker for DOS 0.4.1; the DOS kit is `ansiapps-packages/c/dos`). They are 32-bit
protected-mode programs (Open Watcom, DOS/32A), draw VESA 640x480 in 256 colours, and use the UltraSound, OPL3, Sound Blaster, speaker
and LPT sound. Touch is a mouse.

## Recommendation

1. **Policy: decided** (2026-12-05). Running DOS programs means an emulator; the exception to "No emulators" is one DOS runtime, an
   optional package (not in the image), no console emulators, no games or patches shipped.
2. **[S] Spike with Debian's own DOSBox**, pushed to a unit with `scripts/push-packages.sh`. Run IO Checker, "Run every benchmark",
   and keep `IOCHECK.TXT`. It replaces the estimate below with a measurement for very little work. Expect it to be too slow.
3. **[M] Ship DOSBox Staging, built from source with its ARM64 recompiler**, packed like `tools/ffmpeg-min` and `tools/runtimes`. It
   built without patches (below). Take it to the unit on the same visit as the stock spike, to compare.
4. **Do not port the DOS kit to SDL2 yet.** Revisit when there is a DOS app that people want on the R36S for itself.
5. Do not advertise R36S support on dos.ansiapps.com until a unit report exists.

## Options

| Option | Work | Runs | Speed | Note |
|---|---|---|---|---|
| A. Debian `dosbox` 0.74-3 + `libsdl1.2-compat-shim` | S to try, M to finish | any DOS program | interpreter only: poor | no compiling |
| B. DOSBox Staging from source | M | any DOS program | ARM64 recompiler: 0.75x to 4x the stock build (below) | a build and updates to own |
| C. DOSBox-X from source | L | any DOS program | not measured | what ansiapps-dos self-tests in; much larger; not in bookworm |
| D. SDL2 backend for the DOS kit (native) | L | only programs built on the kit | native | no emulator, no policy change |
| E. Whole-PC emulator (QEMU, 86Box) | - | - | far too slow here (judgment, not measured) | no |

## Measured (Debian 12 arm64 in Docker on an Apple silicon Mac; the released `IOCHECK-0.4.1-dosbox.zip`)

- It runs unchanged in Debian's DOSBox 0.74-3: VESA 640x480, FM, Sound Blaster and UltraSound found, self-run (`/A`) exit 0.
  Also over the SDL2 shim (SDL dummy drivers, at 20000 cycles: same figures).
- The arm64 build has **no dynamic core** (`"dynamic" is not a valid value for variable: core`).
- Without the shim it links real SDL 1.2, which has no KMSDRM driver, so it would not draw on r3i6nos (inferred, not tried).

| cycles | 640x480 8-bit redraws/s | frames/s in the sound benchmark | voices mixed in software | sound loads | host CPU, first page open |
|---|---|---|---|---|---|
| 3000 | - | - | - | - | 17% |
| 6000 | 45 | 23 | 18 | all 68 kept up | 28% |
| 10000 | 74 | 35 | 30 | all 68 kept up | 39% |
| 20000 | 149 | 70 | 61 | all 68 kept up | 60% |

- Peak memory 72 to 89 MiB. Emulating a tight 4-instruction 16-bit loop flat out: 119 (`core=normal`) and 170 (`simple`) million
  instructions a second on the Mac.
- Size: dosbox, the shim, SDL_net, SDL_sound, mikmod, speex, vorbisfile and libgl1 are about 4.5 MiB unpacked, 1.2 MB to download.
  X11 and GL libraries the image may lack are not counted.

## DOSBox Staging 0.81.2, built and measured (2026-12-05)

Commit `10de14255b48900d631985d7ffaf33ad7a9f707b`, Debian 12 arm64 in Docker, no patches: `meson setup --buildtype=release
-Duse_opengl=false -Duse_fluidsynth=false -Duse_mt32emu=false -Duse_slirp=false -Duse_sdl2_net=false -Duse_alsa=false`
(it reports `dynrec`, `ARMV8LE`; its `iir` subproject is fetched by meson, so a pinned build must pin that too).

IO Checker's self-run at `cycles=max`, two runs each where two figures are given:

| IO Checker figure | stock 0.74 `normal` | Staging `normal` | Staging `dynamic` |
|---|---|---|---|
| voices mixed in software | 156, 126 | 220 | 535, 505 |
| integer, million loops/s | 19, 19 | 11 | 36, 37 |
| maths, million operations/s | 39, 40 | 24 | 29, 31 |
| 640x480 8-bit redraws/s | 599 | 636 | 1003 |

- So the recompiler gives about **3 to 4 times** stock on sound mixing, about 2 times on integer loops, and is **slower (0.75x) on the
  maths test**. IO Checker runs, with UltraSound, FM and Sound Blaster; LPT sound is not listed with this stock-style config (Staging
  names that setting differently).
- Size: 10.8 MiB stripped binary and 4 MiB of resources. Beyond SDL2 and the C libraries it links libpng, zlib, opusfile and speexdsp.
- Peak memory about 207 MiB against stock's 77 MiB, but the two drew differently (Staging needs an X display here: it aborts on SDL's
  dummy and offscreen drivers; stock ran on dummy). So memory and idle CPU (45% of a core at 6000 cycles, 61% at 20000) are not a fair
  comparison. Whether it opens a window on the unit's KMSDRM without desktop OpenGL is **untested**.

Applied to the estimate below, Staging on the R36S would be somewhere around **3000 to 27000 cycles**, depending on the work. IO Checker
needs about 20000 to hold 70 frames a second in its sound test, so only a unit run can say whether that is reached.

## Estimated for the R36S (not measured)

The unit's Cortex-A35 ran QuickJS about 20 times slower than the Mac (`docs/hardware-findings.md`). Scaling the runs above that way gives
**roughly 2000 to 8000 cycles** for Debian's DOSBox: the low end from CPU time on IO Checker itself, the high end from the tight loop.
The methods disagree widely and a VM's timers inflate the low end. At 6000, IO Checker's sound test drew 23 frames a second against 70.
A web search found no usable RK3326 benchmark.

## The spike package for a unit (built 2026-12-05, not yet run on one)

`scripts/build-dosbox-spike.sh` (Docker only) makes `build/dosbox-spike/DOSBox_spike.deb` (about 2.8 MB): DOSBox Staging as above, IO
Checker for DOS 0.4.1 and `tools/dosbox-spike/dosbox-spike`. A trial, not the runtime, not an r3i6nos app (no theme, menu or Rec demo) and
never published. The script installs it with the real `deb_watcher.py` in a clean Debian 12 and runs it under a virtual X display: all
three passes finished and kept all 68 voices at 70 frames a second (a Mac's CPU, so no guide to the unit).

On the unit:

1. Settings > SSH, then on the Mac: `scripts/push-packages.sh UNIT build/dosbox-spike/DOSBox_spike.deb`.
   Or with the data card in the Mac: `cp -X build/dosbox-spike/DOSBox_spike.deb /Volumes/R3I6NOSDATA/native_deb/`, eject, put it back.
2. Unplug the charger (for the battery draw), start **DOSBox_spike** in the menu and press nothing. IO Checker tests itself three times
   (recompiler flat out; recompiler at 20000 cycles; the same again with the audio thread at `SCHED_FIFO` 10; interpreter flat out):
   about six minutes here, probably longer there; each pass is ended after six minutes. Compare the second and third by ear. Listen and watch. **Select+Start held 2 s** stops it.
3. Bring back the `DOSSpike/` folder from the data card (else the system card): `r36s-report.txt`, and a `run-<time>/` folder with each
   pass's `IOCHECK.TXT` and DOSBox log.

**First run on the unit (2026-12-05): all passes died with SIGILL.** The build had `-march=native` (Staging's `use_zlib_ng` default) and
was compiled on an Apple CPU. KMSDRM with OpenGL ES had opened a display and ALSA a sound output before that. The build now targets
the Cortex-A35, and its self-test also starts IO Checker on an emulated ARMv8.0 CPU with each emulator core and fails on an illegal
instruction (the emulation reproduced the crash; it is too slow to finish a pass). The Mac figures above were
made with the native flags.

**Real-time priority** (the maintainer's request; `docs/SOUND.md`): only DOSBox's SDL audio thread, set by the launcher, never the
emulation thread (it can keep a core busy, which at real-time priority would starve it). Whether it helps is unmeasured: that thread
mostly copies what the emulation thread mixed, so a late emulation thread would still be heard. The report gives each pass's time
waiting for a core for both threads, where the kernel offers it. In the Docker self-test (a Mac's CPU, a stock
kernel, dummy sound) the audio thread's wait fell from 9.6 to 0.2 ms in each second with it, and IO Checker's figures did not change.

The report says which video setting opened a window (OpenGL ES, with or without the mouse, then software), each DOSBox thread's share of a
core (the multi-core question), peak memory, CPU clock, battery draw and IO Checker's figures. (The first of them works: below.)

## On the unit (2026-12-05, one R36S, one run of the spike, build `spike3`)

DOSBox Staging draws on KMSDRM with OpenGL ES (the first video setting tried) and opens ALSA. CPU at 1512 MHz, governor `performance`.

| Run | Result | Time | Underruns logged | Draw |
|---|---|---|---|---|
| recompiler, flat out | **not finished**, ended at the limit | 361 s | 2 | 1794 mW |
| recompiler, 20000 cycles | finished | 179 s (94 s in Docker) | 1 | 1735 mW |
| the same, audio thread `SCHED_FIFO` 10 (granted) | finished | 180 s | 0 | 1735 mW |
| interpreter, flat out | **not finished**, ended at the limit | 360 s | 1 | 1825 mW |

- **At 20000 cycles the unit ran at about half speed.** IO Checker's clock column (its own time against the real-time clock) read 40 to
  53% and it drew 29 to 37 frames a second against 70; every sound load was "too slow". (An earlier note here turned that into "8000 to
  10600 cycles sustained"; **wrong**, as the second spike showed: the cost does not shrink in step with cycles.) IO Checker's other figures (redraws, loops, voices mixed) are in emulated time and equal Docker's: they
  say nothing about the unit's speed.
- **One core is the limit:** the `dosbox` thread 93 to 96% of a core, the audio thread 4%, Mali's threads 1 to 3%. More threads have
  little to take away (what video work sits inside the main thread was not measured).
- **Flat out is unusable here:** both runs spent minutes in single 800x600 modes of the graphics test. Not a crash; why `cycles=max`
  crawls there was not looked into. The recompiler reached the first 800x600 mode in about 23 s, the interpreter in 47 s.
- **Real-time priority:** no difference in IO Checker's figures; one underrun without it and none with, too few to mean anything. The
  4.4.189 kernel gives no `schedstat`, so waiting time was not measured. What was heard is not recorded yet.
- Memory peak 156 to 186 MB. The draw is about 0.4 to 0.5 W above the 1.3 W of an earlier r3i6nos report (`docs/POWER.md`; not the
  same screen or charge).

### The second spike on the unit (2026-12-05, build `spike4`, one run)

| Run | Clock against real time | Frames/s | Underruns | Time (Docker) | Draw |
|---|---|---|---|---|---|
| 8000 | 54 to 78% | 13 to 27 | 0 | 253 s (148) | 1749 mW |
| 8000, real-time sound | 54 to 77% | 13 to 27 | 0 | 251 s (148) | 1781 mW |
| 10000 | 53 to 72% | 18 to 25 | 3 | 228 s (130) | 1789 mW |
| 10000, real-time sound | 53 to 73% | 18 to 25 | 0 | 229 s (130) | 1786 mW |

- **It does not keep real time at 8000 either.** Host time per emulated second fits a fixed part plus a part per cycle (from 8000 and
  20000; the 10000 figures land on the line): lightest sound load about **0.87 s fixed** + 0.05 s per 1000 cycles, heaviest about
  **1.35 s fixed** + 0.055. So on this build the lightest load would keep up only to about 2500 cycles, and the heaviest not at all.
  An extrapolation from one unit and one program; no run below 8000.
- **What the fixed part is was not measured** (candidates: drawing 640x480 at 70 Hz, UltraSound and FM synthesis, mixing, scaling and
  upload). All of it is on the one `dosbox` thread (94 to 95% of a core).
- **Real-time sound priority:** no change in speed. Underruns without and with it: 1 and 0 (20000), 0 and 0 (8000), 3 and 0 (10000).
  It has never logged more with it; the counts are small. What was heard is not recorded yet.

### What the second spike is

Same package name, so it replaces the first. Four runs of IO Checker's self-run with the recompiler at **8000, 8000 with real-time sound
priority, 10000, 10000 with it**. Each run's report says whether the emulator **kept real time** (IO Checker's clock at 97% or more in
every sound load; frames below 70 with the clock at 100% mean the program wants more cycles, not that the emulator is late) and how many
sound underruns DOSBox logged. About 10 minutes if it keeps up. Its results replace `r36s-report.txt` in `DOSSpike/`; each run's own
folder stays. The steps below describe the first spike; they are the same but for the runs.

### The third spike, a diagnosis (build `spike6`, built 2026-12-05, not yet run on a unit)

Twelve probes. Each probe is a small DOS program made by `tools/dosbox-spike/probe.py`: it
turns on one set of things, ticks at 70 Hz for 10 seconds of DOS time, and the report gives the speed kept and the CPU time of the
`dosbox` thread (and the busiest others) **per second of DOS time**. Halted between ticks unless it says busy.

| Probes | What the difference shows |
|---|---|
| text, 320x200, 640x480; each with the screen still or changing at every tick | what drawing a video mode costs |
| 640x480 changing with SDL's software renderer | the video path outside the emulator |
| plus 32 UltraSound voices; plus 18 FM channels; both | what each sound chip costs |
| busy processor at 3000 and 8000 cycles, and 8000 on the interpreter | what a cycle costs, and what the recompiler saves |

In Docker every probe runs at full speed and the two sound probes were checked to make sound. About 5 minutes on the unit.
An IO Checker run at 3000 cycles, meant to test the fit above, is left out: it did not finish in 600 s even in Docker (its graphics test). The palette change makes the screen flicker very faintly; the sound probes are loud square and FM tones.

### The third spike on the unit (2026-12-05, build `spike6`, one run)

CPU of the `dosbox` thread per second of DOS time (1000 ms is one whole core), recompiler at 3000 cycles, halted unless busy:

| Probe | ms | Speed |
|---|---|---|
| text, still / changing | 660 / 819 | 99% |
| 320x200 (mode 13h), changing | 280 | 99% |
| 640x480, still / changing | 673 / 823 | 100% / 99% |
| 640x480 changing, SDL software renderer | 989 | 93% |
| plus 32 UltraSound voices | 926 | 99% |
| plus 18 FM channels | 1151 | 80% |
| plus both | 1252 | 74% |
| busy at 3000 / 8000 cycles | 885 / 998 | 99% / 92% |
| busy at 8000, interpreter | 1520 | 62% |

- **A still 640x480 or text screen alone costs two thirds of a core**, with the emulated processor halted. 320x200 changing costs 280 ms,
  so most of it follows the picture's size. A tick-by-tick change adds about 150 ms. No still 320x200 probe, and no profile, so which
  code that is has not been shown.
- **FM costs about 330 ms** (18 channels), the **UltraSound about 100 ms** (32 voices); together they add up. OpenGL ES saves about
  170 ms against the software renderer.
- **A cycle is cheap with the recompiler:** about 22 ms per 1000 cycles in the probe's tight loop (87 on the interpreter). IO Checker's
  fit gave about 50 to 55: real code costs more than the loop.
- **It agrees with the second spike:** these parts at IO Checker's loads give about 78% (lightest, 8000) and 59% (heaviest); measured 78
  and 56%.
- **This corrects "more threads have little to take away" (the first spike):** that was read from per-thread totals. Video and FM work
  sit inside the one busy thread while three cores are mostly idle; moving them would need patches to DOSBox Staging.

**What follows.** 640x480 programs (ansiapps' own) leave under a fifth of a core for the processor with UltraSound, and nothing with 18
FM channels. 320x200 programs would have far more room: by these parts, about 400 ms of a core free with 320x200 and 18 FM channels;
**no real 320x200 program has been run.**

## What the runtime is for, and the speed plan (2026-12-05)

**Decided (the maintainer):** the DOS runtime is for **ansiapps' DOS apps** (640x480 in 256 colours, UltraSound, FM). Compatibility with
other DOS programs may be given up where that buys a big gain; where the gain is small, keep it.

**Profile** (callgrind, Docker, an unstripped build, the still 640x480 and FM probes; instruction counts, with a software renderer and
start-up work the unit does not have):

- Still screen: DOSBox's two largest functions are **`draw_unwrapped_line_from_dac_palette`** (every line of every frame turned from
  8-bit into 32-bit colour, changed or not) and **`start_line_handler`** (that line then compared with the last frame's).
- 18 FM channels: **Nuked OPL3** (`OPL3_ProcessSlot` and its envelope) is by far the largest, above both of those together.

**Settings that exist** (Docker probes, noisy at about 15%): `vga_render_per_scanline = false` made little difference; `dos_rate = 35`
cut the still 640x480 cost by about a quarter but halves the frames an app can show. Neither is measured on the unit.

| Step | What | Compatibility given up | Expected gain (not measured) |
|---|---|---|---|
| 1 | Compare the 8-bit line and the palette **before** converting; convert only what changed | none | large on still and mostly still screens |
| 2 | FM through a lighter OPL emulator (DOSBox 0.74's DBOPL, GPL), Nuked kept as a setting | a little FM accuracy, only when chosen | large when FM plays |
| 3 | Link-time and profile-guided optimisation | none | modest |
| 4 | If still short: palette lookup on the GPU (8-bit texture and a shader) for 256-colour VESA modes, other modes as they are | raster effects in those modes | removes the conversion for changing screens too |
| 5 | If still short: FM and drawing on other cores | timing risk | the rest of what sits on the one thread |

### Steps 1 and 2, built (2026-12-06; `tools/dosbox-spike/patches/`, build `spike7`)

Both are patches to Staging 0.81.2, off unless the config asks: `[dosbox] r3_linecache` and `[sblaster] r3_fast_opl`.

| Check (Docker) | Result |
|---|---|
| Line cache against a fresh conversion, IO Checker's whole self-run | 1.55 million reused lines, **0 differences**; first page pixel-identical |
| FM: the same register writes into Nuked and DBOPL | 440 Hz both; loudness within 1% (one note, 18 notes). Not judged by ear |
| Probes, `dosbox` thread, two rounds, without -> with | 640x480 still 157/153 -> 137/140 ms; 18 FM channels 188/178 -> 138/125; 640x480 changing 128/132 -> 128/130 |

The Mac's gain on the still screen is small (about 12%); the unit's, whose memory is far slower, is what the fourth spike measures: the
six probe pairs, then IO Checker with both changes at 8000 and 20000 cycles (without them: 54 to 78% and 40 to 53% of real time).

### The fourth spike on the unit (2026-12-06, build `spike7`, one run)

| Probe, `dosbox` thread ms per DOS second | without | with both changes |
|---|---|---|
| text still / 320x200 changing | 666 / 276 | 653 / 273 |
| 640x480 still / changing | 684 / 799 | 626 / 801 |
| 640x480 + 18 FM channels (speed) | 1140 (81%) | 892 (99%) |
| 640x480 + UltraSound + FM (speed) | 1243 (75%) | 993 (93%) |

| IO Checker, share of real time | without (second and first spikes) | with both |
|---|---|---|
| 8000, UltraSound loads / FM loads / heaviest | 77-78 / 65-66 / 54-56% | 70-71 / 71-73 / 60% |
| 20000, UltraSound loads / FM loads / heaviest | 53 / 47-48 / 40-42% | 53-54 / 53-55 / 45-47% |

- **The lighter FM emulator is a clear gain:** about 250 ms of a core with 18 channels, three quarters of what FM cost.
- **The line cache is not worth having as built:** 8% on a still 640x480 screen, nothing on a changing one, and IO Checker at 8000
  was **slower** on its UltraSound-only loads (78 to 71%). Those play no FM, so the cache is the likely cause (not isolated on the unit;
  no probe changes pixels). A guess at why: it saves a conversion but adds memory reads and copies, and this memory is slow.
- IO Checker still keeps real time at neither setting. Underruns: 1 at 8000, 0 at 20000. Draw 1.75 to 1.81 W. What the FM
  sounded like is not recorded yet.
- **Where the still screen's 630 ms go on the unit is still not known.** The Docker profile did not predict it.

### The fifth spike, timing the main thread (build `spike8`, built 2026-12-06, not yet run on a unit)

The emulator times its own stages (`patches/timing.patch`). Ten probes, all with the lighter FM: text, 320x200 changing, 640x480 still
(with the timers and without, which shows what they cost; with the line cache; with four screen parts a frame; at 35 Hz; with the mixer
off), 640x480 changing and with 18 FM channels. Then IO Checker at 8000 cycles without the line cache, which beside the fourth and second
spikes says whether that cache is what slowed it. About 8 minutes on the unit.

### The fifth spike on the unit: where the time goes (2026-12-06, build `spike8`, one run)

Main thread, ms per second of DOS time (lighter FM everywhere):

| Probe | upload | convert | compare and copy | present | all line events | `dosbox` thread CPU |
|---|---|---|---|---|---|---|
| text still | 369 | 167 | 86 | 26 | 666 | 745 |
| 320x200 changing | 92 | 44 | 38 | 112 | 297 | 308 |
| 640x480 still | **381** | 147 | 89 | 28 | 668 | 765 |
| 640x480 still, line cache | 380 | 61 | 122 | 26 | 612 | 720 |
| 640x480 still, 4 parts a frame | 389 | 148 | 90 | 24 | 666 | 700 |
| 640x480 still, 35 Hz | 195 | 75 | 46 | 17 | 344 | 415 |
| 640x480 still, mixer off | 379 | 146 | 89 | 25 | 662 | 741 |
| 640x480 changing | 386 | 150 | 178 | 107 | 844 | 887 |
| the same + 18 FM channels (mixing 104 against 19) | 386 | 150 | 179 | 113 | 852 | 971 |

- **Over half of a still 640x480 screen is `SDL_UpdateTexture`:** Staging's texture output uploads the whole 640x480 32-bit picture every
  emulated frame (70 a second), changed or not, while it presents only about 15 a second.
- **IO Checker at 8000** (no line cache, run saturated): upload 465 ms of each second, processor 219, compare 116, present 63, convert 45,
  frame-end and line rest the remainder, mixing 25.
- **The line cache** saves 86 ms of conversion and loses 33 of it again in comparing (its cached lines are cold memory).
- Four parts a frame saves nothing here; 35 Hz halves the screen cost; sound mixing with nothing playing is about 18 ms.
- **The timers cost about 80 ms (10%) on the unit** (765 against 686 untimed), unlike in Docker. So IO Checker's 62 to 76% here is
  lower than without them, and the question whether the line cache slowed the fourth spike is **not settled** by it.

**Next:** upload only the rows that changed, and nothing when none did (no compatibility cost). Rows that all change still pay the full
upload; for those, an 8-bit upload with the palette on the GPU (step 4), or the upload on another core.

### The changed-rows upload (2026-12-06, build `spike9`, not yet run on a unit)

`[dosbox] r3_partial_upload` (`patches/r3i6nos.patch`). In Docker: IO Checker's whole self-run at two speeds, the sent copy never differing
from the picture (366,607 of 2.45 million rows sent at 20000 cycles); screenshots identical off and on; upload time over a probe, without
the check: still 640x480 75 -> 0 ms, a screen whose every row changes 66-68 -> 58-59, 320x200 changing 15-18 -> 12-14. The spike runs four
probe pairs, then IO Checker at 8000 cycles uploading the whole picture and only the changed rows, timers off. About 12 minutes.

### The sixth spike on the unit: the changed-rows upload (2026-12-06, build `spike9`, one run)

| Probe, ms per DOS second | upload, whole -> rows | `dosbox` thread, whole -> rows |
|---|---|---|
| text still | 361 -> 1 | 740 -> 388 |
| 640x480 still | 382 -> 2 | 765 -> 394 |
| 320x200 changing | 86 -> 93 | 308 -> 303 |
| 640x480 changing (every row, every tick) | 385 -> 386 | 894 -> 900 |

| IO Checker at 8000, timers off | whole picture | changed rows |
|---|---|---|
| clock against real time | 60 to 75% | **100% on the seven loads without speaker and LPT; 82 and 84% on those two** |
| sound loads kept up | none | up to 51 voices |
| frames a second | 14 to 26 | 19 to 35 (35 is the program's own rate at 8000) |
| run time / main thread CPU | 249 s / 100% | 155 s / 88% |
| underruns / draw | 4 / 1769 mW | 1 / 1714 mW |

**First time IO Checker keeps real time on the unit.** Nothing is gained when every row changes. Whether any part of the screen looked
stale is not recorded yet.

### Long file names, and the comparison with DOSBox-X (build `spike10`, built 2026-12-06, not yet run on a unit)

- **Long file names** are done in DOSBox Staging as r3i6nos's own code (`[dos] r3_lfn`; `tools/dosbox-spike/patches/README.md`): the DOS
  test `lfntest.py` gets the same 45 answers as from DOSBox-X with `lfn=true`. Not yet run on the unit's exFAT card.
- **DOSBox-X** `dosbox-x-v2026.10.01` built for the Cortex-A35 with its ARM64 recompiler (18 MB stripped; the same libraries). It draws
  through SDL's window surface (`output=surface`); with `fullscreen=true` it crashed on the virtual display.
- **The comparison:** the same seven DOS probes on each, CPU measured from outside; the long-name test; IO Checker at 8000 and 12000
  cycles on each. Both use their lighter FM emulator; Staging uploads only changed rows. **Switch to DOSBox-X only if it is significantly
  faster** (the maintainer). Cycle settings are each emulator's own accounting: IO Checker's clock, frames and the CPU used are what compare.

### The comparison on the unit (2026-12-06, build `spike10`, one run, ended by a forced power-off)

| Probe | speed, Staging -> DOSBox-X | main thread CPU, ms per DOS second |
|---|---|---|
| text still | 100% -> **31%** | 304 -> 3256 |
| 320x200 changing | 100% -> 99% | 266 -> 623 |
| 640x480 still / changing | 100% / 100% -> 100% / 99% | 304 / 820 -> 409 / 895 |
| 640x480 + FM / + UltraSound + FM | 100% -> 99% | 391 / 489 -> 483 / 512 |
| busy, 20000 cycles | 99% -> 100% | 724 -> 832 |

- **DOSBox Staging used less CPU in every probe**, so DOSBox-X offers no significant gain: **r3i6nos stays with DOSBox Staging** (the
  maintainer's rule: switch only for a big gain).
- **Long file names pass on the unit's data card:** all 45 calls, and the folder as left.
- IO Checker, Staging, 8000: 97 to 100% of real time on the seven lighter loads (89 and 84% with speaker and LPT), 156 s, 2 underruns,
  89% of a core, 1683 mW.
- **IO Checker on DOSBox-X hung the unit.** At the graphics test's 800x600 mode its log repeats `surface consider=800x600` thousands of
  times: it seems to keep asking KMSDRM for a window the 640x480 panel cannot have. The screen showed the console at another resolution,
  flickering; the unit was powered off before the run's 7-minute limit. **Select+Start did nothing** (below).
- **`r3i6nos-portquit` was at fault for that:** it read sysfs's button bitmap as if each word were printed in full. The kernel drops leading
  zeros, so button codes above a short word came out wrong. Fixed, with a test in the kernel's format; **not yet run on a unit**. It may
  also be why runtimes that hung on 2026-11-22 could not be left. Ports and runtimes need an image or system package with the fix.
- By ear (the maintainer): cleaner than before, still noisy in the last three or four checks.

## Work a shipped runtime needs, whichever emulator

| Piece | Rating | Note |
|---|---|---|
| Tool package, launcher, generated `dosbox.conf` (640x480, no aspect correction or scaler, GUS on) | S | like `tools/runtimes/ags` |
| Menu: a `DOS/` folder on a card, `run_app.sh` type `dos` | S | `menu/scan.lua` |
| Pad: D-pad and buttons to keys (arrows, Enter, Esc, F10, Ctrl+Q) | S | DOSBox's mapper file |
| Pad: a stick as the mouse | M | DOSBox does not do it; a patch (published, GPL) or `/dev/uinput` (not known to work without root) |
| Leaving it | S | `r3i6nos-portquit`, as for ports |
| Report section, sample, tests | M | IO Checker for DOS is most of the report |
| From-source build and CI (options B, C) | M to L | |

## Not looked at

- **Battery:** a DOS program polls the screen, so the emulator stays busy while idle. Likely far above the menu's draw; unmeasured.
- Sound on the unit (latency, clicks), the Mali under SDL's renderer, how many third-party games are playable.
- Newer DOSBox Staging releases than 0.81.2 (whether they build on Debian 12).
- **Licences:** DOSBox, Staging and DOSBox-X are GPL-2.0-or-later: a separate package with its notice and source, as Solarus is. The kit's
  "no GPL" rule is about what is linked into ansiapps programs; check the aggregation before a release (not legal advice).
- **Option D detail:** the kit keeps DOS calls in `sys/` (`plat_dos.c`, 289 lines), but `sound/` writes chip registers, so a native
  backend needs its own software UltraSound and an OPL3 core with an allowed licence. The work belongs to ansiapps-packages. IO
  Checker for DOS itself is pointless natively: r3i6nos has an IO Checker.
