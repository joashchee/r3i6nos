# r3i6nos's changes to DOSBox Staging 0.81.2 (GPL-2.0-or-later, as the files they change)

Applied by `scripts/build-dosbox-spike.sh` to the pinned commit: `r3i6nos.patch` (`git apply`), then `import-dbopl.py`, which copies
`dbopl.cpp` and `dbopl.h` from DOSBox 0.74-3's pinned source (never kept here) and adds a wrapper. Both changes are off unless the
config turns them on. Why: `docs/DOS-APPS.md`, "the speed plan".

| Setting | Does | Checked (Docker, 2026-12-06) |
|---|---|---|
| `[dosbox] r3_linecache` | a screen line is turned into 32-bit colour only when its 8-bit pixels or the palette changed; unchanged lines are found with `memcmp` | over IO Checker's whole self-run 1.55 million reused lines, none differing from a fresh conversion (`R3I6NOS_LINECACHE_VERIFY=1`); first page pixel-identical |
| `[dosbox] r3_partial_upload` | with `output=texture`, only the rows the renderer says changed are uploaded, and nothing when none did; a new texture or a given-up frame gets the whole picture | over IO Checker's whole self-run at two speeds, the sent copy never differed from the picture (`R3I6NOS_UPLOAD_VERIFY=1`); screenshots identical; a still screen's upload time goes to nothing |
| `[sblaster] r3_fast_opl` | FM by classic DOSBox's DBOPL instead of Nuked OPL3 | same registers into both: 440 Hz both, loudness within 1% (one note and 18) |

DBOPL is less exact than Nuked; by ear is not checked. Nuked is what plays when the setting is off.

## Long file names (`lfn.patch`, `r3_lfn.cpp`, `r3_lfn.h`; applied after the others)

| Setting | Does | Checked (Docker, 2026-12-06) |
|---|---|---|
| `[dos] r3_lfn` | INT 21h AH=71h for mounted folders: volume information, find first/next/close, open and create, make, remove, change and report folders, delete, rename, attributes, short and long forms. Long paths are turned into the short names Staging already gives such files | `lfntest.py`: 45 calls answered as DOSBox-X 2026.10.01 with `lfn=true` answers them (its record is `tests/fixtures/lfntest-dosbox-x.bin`), and the host folder as expected; off, the calls answer as Staging always did |

Not served: file information by handle, time conversion, making a short name (71A6h-71A8h); images, CDs and overlay drives; names outside
ASCII; deleting by wildcard.
