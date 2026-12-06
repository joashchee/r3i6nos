#!/usr/bin/env python3
"""import-dbopl.py DOSBOX_0.74-3_SOURCE STAGING_SOURCE - put classic DOSBox's OPL emulator (DBOPL, GPL-2.0-or-later) into DOSBox Staging.

Its two files are copied from the pinned 0.74-3 source (never kept in this repository), freed of 0.74's mixer glue, and given a
small wrapper (r3_fastopl) that Staging's opl.cpp calls. Every edit must match or this fails.
"""
import pathlib
import sys

old, new = pathlib.Path(sys.argv[1]) / "src/hardware", pathlib.Path(sys.argv[2]) / "src/hardware"


h = (old / "dbopl.h").read_text()
assert h.count('#include "adlib.h"\n#include "dosbox.h"') == 1 and h.count("struct Handler : public Adlib::Handler {") == 1
h = h.replace('#include "adlib.h"\n#include "dosbox.h"', '#include "dbopl_compat.h"')
(new / "dbopl.h").write_text("#pragma once\n" + h[:h.index("struct Handler : public Adlib::Handler {")] + "void InitTables( void );\n\n}\n")

c = (old / "dbopl.cpp").read_text()
assert c.count('#include "dosbox.h"') == 1
c = c.replace('#include "dosbox.h"', '#include "dbopl_compat.h"')
a = c.index("Bit32u Handler::WriteAddr(")
b = c.index("\n}\n", c.index("void Handler::Init(")) + 3
c = c[:a] + c[b:]
assert "Handler::" not in c
(new / "dbopl.cpp").write_text(c)

(new / "dbopl_compat.h").write_text("""// The names DBOPL (from DOSBox 0.74-3) expects of its old host
#pragma once
#include <cstddef>
#include <cstdint>
typedef uint8_t Bit8u;
typedef int8_t Bit8s;
typedef uint16_t Bit16u;
typedef int16_t Bit16s;
typedef uint32_t Bit32u;
typedef int32_t Bit32s;
typedef uintptr_t Bitu;
typedef intptr_t Bits;
#define INLINE inline
#define GCC_INLINE inline __attribute__((always_inline))
#define DB_FASTCALL
#define GCC_UNLIKELY(x) __builtin_expect((x), 0)
#define GCC_LIKELY(x) __builtin_expect((x), 1)
""")
(new / "r3_fastopl.h").write_text("""// r3i6nos: the lighter OPL emulator behind a plain interface (GPL-2.0-or-later)
#pragma once
#include <cstdint>
void r3_fastopl_init(uint32_t rate);
void r3_fastopl_write(uint32_t reg, uint8_t value);
void r3_fastopl_frame(int16_t out[2]);
void r3_fastopl_frames(int16_t* out, uint32_t count); // interleaved stereo, up to 256 frames
""")
(new / "r3_fastopl.cpp").write_text("""// r3i6nos: classic DOSBox's DBOPL in place of Nuked OPL3 when [sblaster] r3_fast_opl is set (GPL-2.0-or-later)
#include "r3_fastopl.h"

#include <algorithm>
#include <memory>

#include "dbopl.h"

static std::unique_ptr<DBOPL::Chip> chip;

void r3_fastopl_init(const uint32_t rate)
{
	DBOPL::InitTables();
	chip = std::make_unique<DBOPL::Chip>();
	chip->Setup(rate);
}

void r3_fastopl_write(const uint32_t reg, const uint8_t value)
{
	chip->WriteReg(reg, value);
}

// Unscaled: fed the same registers it is as loud as Staging's Nuked OPL3 (classic DOSBox doubles it in its own mixer)
static int16_t clipped(const Bit32s sample)
{
	return static_cast<int16_t>(std::clamp<Bit32s>(sample, -32768, 32767));
}

void r3_fastopl_frames(int16_t* out, const uint32_t count)
{
	Bit32s samples[2 * 256];
	if (chip->opl3Active) {
		chip->GenerateBlock3(count, samples);
		for (uint32_t i = 0; i < 2 * count; ++i) {
			out[i] = clipped(samples[i]);
		}
	} else {
		chip->GenerateBlock2(count, samples);
		for (uint32_t i = 0; i < count; ++i) {
			out[2 * i] = out[2 * i + 1] = clipped(samples[i]);
		}
	}
}

void r3_fastopl_frame(int16_t out[2])
{
	r3_fastopl_frames(out, 1);
}
""")
m = new / "meson.build"
t = m.read_text()
assert t.count("'opl.cpp',") == 1
m.write_text(t.replace("'opl.cpp',", "'opl.cpp',\n    'dbopl.cpp',\n    'r3_fastopl.cpp',"))
print("import-dbopl: done")
