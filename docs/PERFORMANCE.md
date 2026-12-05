# Performance on the R36S: what every port considers (CLAUDE.md rule 19)

The rule (the maintainer, 2026-12-05): every R36S port actively considers each thing below for speed, and says what it did with it. Using
one is not required; **having looked, and writing down the answer, is.**

## The checklist

| Consider | What is known (source) | Cautions |
|---|---|---|
| **Real-time priority** for threads with deadlines (sound first) | `SCHED_FIFO` up to 20 for what the menu starts, 10 is enough; granted on the unit with no click at 128 or 256 frames in PlayFont's spike (`docs/SOUND.md`) | only a thread that blocks between buffers; never one that can spin; a refusal is normal |
| **More cores and threads** | four Cortex-A35 at 1512 MHz (`docs/hardware-findings.md`) | measure per thread first; synchronising can cost more than it gains; more busy cores, more battery |
| **The CPU's own instructions** | ARMv8.0 with NEON; build with `-mcpu=cortex-a35` | **never `-march=native` or a build option that implies it:** a build on a Mac died on the unit with SIGILL (DOSBox spike, 2026-12-05). Test on an emulated ARMv8.0 CPU (`qemu-aarch64 -cpu cortex-a53`) when building third-party code |
| **GPU** (Mali-G31) | OpenGL ES 3.2 through the stock card's blob; SDL's `opengles2` renderer works (`docs/hardware-findings.md`) | no desktop OpenGL, no Panfrost on kernel 4.4; the stock card also has an OpenCL library, **not checked** on r3i6nos |
| **Video decoder (VPU) and 2D engine (RGA)** | in the stock device tree and kernel modules; nothing loads them and Debian has no userspace library for them (`docs/VIDEO-DECODE.md`) | real work before any port can use them |
| **Runtime** | LÖVE 12.0 runs LuaJIT with the JIT on, 11.5 with it off: about 10 times slower on pure Lua (`docs/hardware-findings.md`); LÖVE has threads | |
| **Memory and storage** | about 898 MB for Linux; the cards' measured speeds are in `docs/hardware-findings.md` | no swap to rely on |
| **Power** | the other side of every item (rule 14, `docs/POWER.md`): idle must cost almost nothing | |

Other chips and what is in them: `docs/r36s-chips.md`.

## What a port writes

A **Performance** section in its README: each row above as *used*, *not used* (why) or *to try* (with a roadmap item), and the figures that
decided it. Measure on the unit where possible: the report's `== power ==` section gives each busy thread; a port that asks for real-time
priority reports whether it was granted; anything not measured on the unit is called untested. Look again when a report misses a goal or a
new hot path appears.
