#!/usr/bin/env python3
"""make_samples.py OUT - the pictures `nttview-report` and `nttview-demo` read on the unit (tools/nttview/commands.txt): a ZX Spectrum screen, a Commodore 64
Koala picture and an Amiga IFF ILBM, each drawn here from bars and checks, so none of it is anyone else's work (CLAUDE.md rule 2). Standard library only."""
import struct
import sys
from pathlib import Path


def spectrum():
    bitmap = bytes((0xAA if (y // 8 + x) % 2 else 0x0F) for y in range(192) for x in range(32))
    # attributes: paper walks the eight colours, ink is its opposite, bright on the lower half
    attrs = bytes((0x40 if row >= 12 else 0) | ((col // 4) % 8) << 3 | (7 - (col // 4) % 8) for row in range(24) for col in range(32))
    return bitmap + attrs


def koala():
    bitmap = bytes([0x1B]) * 8000                                   # the four two-bit colours side by side in every cell
    screen = bytes(((i % 15) + 1) << 4 | ((i + 5) % 16) for i in range(1000))
    colour = bytes((i // 40) % 16 for i in range(1000))
    return struct.pack("<H", 0x6000) + bitmap + screen + colour + b"\x00"


def ilbm(w=320, h=200, planes=4):
    def chunk(tag, body):
        return tag + struct.pack(">I", len(body)) + body + (b"\0" if len(body) & 1 else b"")
    bmhd = struct.pack(">HHhhBBBBHBBhh", w, h, 0, 0, planes, 0, 0, 0, 0, 10, 11, w, h)
    cmap = bytes(v for i in range(1 << planes) for v in (i * 17, 255 - i * 17, (i * 51) % 256))
    row_bytes = (w + 15) // 16 * 2
    body = bytearray()
    for y in range(h):
        pixels = [(x // 20 + y // 25) % (1 << planes) for x in range(w)]
        for p in range(planes):
            bits = bytearray(row_bytes)
            for x, v in enumerate(pixels):
                if v >> p & 1:
                    bits[x // 8] |= 0x80 >> (x % 8)
            body += bits
    inner = b"ILBM" + chunk(b"BMHD", bmhd) + chunk(b"CMAP", cmap) + chunk(b"BODY", bytes(body))
    return b"FORM" + struct.pack(">I", len(inner)) + inner


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    for name, data in (("spectrum.scr", spectrum()), ("koala.koa", koala()), ("amiga.iff", ilbm())):
        (out / name).write_bytes(data)


if __name__ == "__main__":
    main()
