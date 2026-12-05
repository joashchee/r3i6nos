# r3i6nos's changes to DOSBox Staging 0.81.2 (GPL-2.0-or-later, as the files they change)

Applied by `scripts/build-dosbox-spike.sh` to the pinned commit: `r3i6nos.patch` (`git apply`), then `import-dbopl.py`, which copies
`dbopl.cpp` and `dbopl.h` from DOSBox 0.74-3's pinned source (never kept here) and adds a wrapper. Both changes are off unless the
config turns them on. Why: `docs/DOS-APPS.md`, "the speed plan".

| Setting | Does | Checked (Docker, 2026-12-06) |
|---|---|---|
| `[dosbox] r3_linecache` | a screen line is turned into 32-bit colour only when its 8-bit pixels or the palette changed; unchanged lines are found with `memcmp` | over IO Checker's whole self-run 1.55 million reused lines, none differing from a fresh conversion (`R3I6NOS_LINECACHE_VERIFY=1`); first page pixel-identical |
| `[sblaster] r3_fast_opl` | FM by classic DOSBox's DBOPL instead of Nuked OPL3 | same registers into both: 440 Hz both, loudness within 1% (one note and 18) |

DBOPL is less exact than Nuked; by ear is not checked. Nuked is what plays when the setting is off.

`timing.patch`, applied last, is for the spike only and no part of a runtime: with `R3I6NOS_TIMING` set the main thread's time by stage
(events, video lines, conversion, comparing, the frame's end, upload, present, ticks and mixing, processor, host events, sleep) is printed
on SIGUSR1 and at exit. It reads the ARM timer directly; in Docker its own cost was lost in the noise (a library clock cost about 25%).
