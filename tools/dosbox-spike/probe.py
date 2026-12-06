"""Tiny DOS programs for the diagnostic spike: each turns on exactly one set of things, then lasts a known span of DOS time.

probe(...) returns the bytes of a .COM file. The program sets a video mode, optionally starts 32 UltraSound voices and/or 18 FM
channels, makes the timer tick 70 times a second, creates BEGIN.TMP, waits `ticks` ticks (halted between them, or running a loop),
optionally changing a palette colour at each tick so every line of the screen must be drawn again, creates END.TMP and leaves a second
later.
The emulator's CPU time between the two files, over ticks/70 seconds of DOS time, is what that set of things costs.
"""
import math
import struct

DIVISOR = 17045                      # 1193182 / 17045 = 70.0 ticks a second
RATE = 1193182 / DIVISOR
MODES = {"text": (0x0003, None), "13h": (0x0013, None), "640x480": (0x4F02, 0x0101)}
GUS = 0x240
# What the sound probes play is for ears too (the maintainer, 2026-12-06: unrelated pitches lump into noise): every voice sounds a note of
# one A major chord over two octaves, each a whole multiple of 110 Hz, so together they are one consonant sound
FUNDAMENTAL = 110
NOTES = [FUNDAMENTAL * n for n in (4, 5, 6, 8, 10, 12, 16)]       # A4 C#5 E5 A5 C#6 E6 A6
OPL_RATE = 49716
GUS_RATE = 19294                     # samples a second with 32 voices
GUS_PERIOD = 64                      # samples in one cycle of the wave in the card's memory


def fm_pitch(hz):
    """(block, F-number) of the OPL's two frequency registers."""
    for block in range(8):
        number = round(hz * (1 << (20 - block)) / OPL_RATE)
        if number < 1024:
            return block, number
    raise ValueError(hz)


def gus_pitch(hz):
    """The UltraSound's frequency register: 1024 is one sample of the wave each output sample; its lowest bit is not used."""
    return 2 * round(hz * GUS_PERIOD * 512 / GUS_RATE)


class Code:
    def __init__(self):
        self.b = bytearray()
        self.fix = []                # (offset of a 16-bit address, data name)

    def __call__(self, *parts):
        for p in parts:
            self.b += bytes([p]) if isinstance(p, int) else p

    def w(self, value):
        return struct.pack("<H", value & 0xFFFF)

    def addr(self, name):
        self.fix.append((len(self.b), name))
        self.b += b"\0\0"

    def out8(self, port, value):
        self(0xBA, self.w(port), 0xB0, value & 0xFF, 0xEE)

    def out16(self, port, value):
        self(0xBA, self.w(port), 0xB8, self.w(value), 0xEF)

    def create(self, name):          # make an empty file and close it
        self(0xB4, 0x3C, 0x31, 0xC9, 0xBA)
        self.addr(name)
        self(0xCD, 0x21, 0x89, 0xC3, 0xB4, 0x3E, 0xCD, 0x21)


def gus_voices(c, voices=32):
    def reg8(reg, value):
        c.out8(GUS + 0x103, reg)
        c.out8(GUS + 0x105, value)

    def reg16(reg, value):
        c.out8(GUS + 0x103, reg)
        c.out16(GUS + 0x104, value)

    def settle():
        c(0xBA, c.w(GUS + 0x107), bytes([0xEC]) * 64)

    reg8(0x4C, 0)
    settle()
    reg8(0x4C, 1)
    settle()
    end = 255
    for a in range(end + 1):         # four cycles of a sine in the card's memory
        reg16(0x43, a)
        reg8(0x44, 0)
        c.out8(GUS + 0x107, round(48 * math.sin(2 * math.pi * a / GUS_PERIOD)) & 0xFF)
    reg8(0x0E, 0xC0 | (voices - 1))
    for v in range(voices):
        c.out8(GUS + 0x102, v)
        reg8(0x00, 0x03)
        reg8(0x0D, 0x03)
        reg16(0x01, gus_pitch(NOTES[v % len(NOTES)]))
        reg16(0x02, 0)
        reg16(0x03, 0)
        reg16(0x04, end >> 7)
        reg16(0x05, (end & 0x7F) << 9)
        reg16(0x0A, 0)
        reg16(0x0B, 0)
        reg16(0x09, 0xA000)
        reg8(0x0C, 7)
        reg8(0x00, 0x08)             # looping, running
    reg8(0x4C, 0x03)                 # running, sound out
    c.out8(GUS, 0x08)


def fm_channels(c):
    def write(bank, reg, value):
        c.out8(0x388 + 2 * bank, reg)
        c.out8(0x389 + 2 * bank, value)

    write(1, 0x05, 0x01)             # OPL3
    slots = (0, 1, 2, 8, 9, 10, 16, 17, 18)
    for bank in (0, 1):
        for ch, op in enumerate(slots):
            for o in (op, op + 3):
                write(bank, 0x20 + o, 0x21)
                write(bank, 0x40 + o, 0x20)
                write(bank, 0x60 + o, 0xF0)
                write(bank, 0x80 + o, 0x05)
            write(bank, 0xC0 + ch, 0x31)
            block, number = fm_pitch(NOTES[(bank * 9 + ch) % len(NOTES)])
            write(bank, 0xA0 + ch, number & 0xFF)
            write(bank, 0xB0 + ch, 0x20 | (block << 2) | (number >> 8))


def probe(mode="640x480", changing=True, gus=False, fm=False, busy=False, ticks=700):
    c = Code()
    ax, bx = MODES[mode]
    if bx is not None:
        c(0xBB, c.w(bx))
    c(0xB8, c.w(ax), 0xCD, 0x10)
    if gus:
        gus_voices(c)
    if fm:
        fm_channels(c)
    c.out8(0x43, 0x36)
    c.out8(0x40, DIVISOR & 0xFF)
    c.out8(0x40, DIVISOR >> 8)
    c.create("begin")
    c(0xB8, c.w(0x40), 0x8E, 0xC0, 0xFB)                       # es = BIOS data, interrupts on
    c(0x26, 0xA1, c.w(0x6C), 0x89, 0xC6, 0xB9, c.w(ticks))     # si = the tick count, cx = ticks to see
    top = len(c.b)
    if busy:
        c(0x03, 0x05, 0x31, 0xC2, 0x47)                        # add ax,[di] / xor dx,ax / inc di
    else:
        c(0xF4)                                                # hlt: until the next interrupt
    c(0x26, 0xA1, c.w(0x6C), 0x39, 0xF0)                       # ax = ticks; changed?
    c(0x74, (top - (len(c.b) + 2)) & 0xFF)
    c(0x89, 0xC6)
    if changing:                                               # colour 0 turns between black and nearly black
        c(0x80, 0x36)
        c.addr("flag")
        c(0x01)
        c.out8(0x3C8, 0)
        c(0x42, 0xA0)
        c.addr("flag")
        c(0xEE, 0xEE, 0xEE)
    c(0x49)
    c(0x75, (top - (len(c.b) + 2)) & 0xFF)
    c.create("end")
    c(0x26, 0xA1, c.w(0x6C), 0x89, 0xC6, 0xB9, c.w(70))        # a second more, so the emulator is still there to be measured
    tail = len(c.b)
    c(0xF4, 0x26, 0xA1, c.w(0x6C), 0x39, 0xF0)
    c(0x74, (tail - (len(c.b) + 2)) & 0xFF)
    c(0x89, 0xC6, 0x49)
    c(0x75, (tail - (len(c.b) + 2)) & 0xFF)
    c.out8(0x43, 0x36)
    c.out8(0x40, 0)
    c.out8(0x40, 0)
    c(0xB8, c.w(0x0003), 0xCD, 0x10, 0xB8, c.w(0x4C00), 0xCD, 0x21)
    data = {"begin": b"BEGIN.TMP\0", "end": b"END.TMP\0", "flag": b"\0"}
    where = {}
    for name, value in data.items():
        where[name] = 0x100 + len(c.b)
        c.b += value
    for offset, name in c.fix:
        c.b[offset:offset + 2] = c.w(where[name])
    return bytes(c.b)
