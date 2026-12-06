"""A DOS program that shows and records what the pad sends: keys, shift keys, mouse buttons and the mouse's position.

    python3 padtest.py build FOLDER      writes FOLDER/PADTEST.COM
    python3 padtest.py show FOLDER       prints FOLDER/R.BIN, what the program saw
    python3 padtest.py check FOLDER      FOLDER/R.BIN after pad.script: exits 1 if the program did not get what the pad map says

Records are three bytes: 'K' scan ascii (a key), 'S' flags 0 (shift 1/2, ctrl 4, alt 8), 'B' buttons x/4 (mouse buttons changed),
'P' x/4 y/4 (the mouse moved). Esc three times, or a minute, ends it. tests/test_dos_runtime.py checks the committed sample against it.
"""
import struct
import sys
from pathlib import Path

try:
    from probe import Code
except ImportError:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from probe import Code

LIMIT = 1092                               # BIOS ticks: a minute


class Asm(Code):
    def __init__(self):
        super().__init__()
        self.labels, self.jumps, self.data = {}, [], {}

    def label(self, name):
        self.labels[name] = len(self.b)

    def jump(self, opcode, target):        # a near jump or call: 16-bit displacement
        self(*opcode)
        self.jumps.append((len(self.b), target))
        self.b += b"\0\0"

    def at(self, opcode, name):            # an instruction whose 16-bit operand is a data address
        self(*opcode)
        self.fix.append((len(self.b), name))
        self.b += b"\0\0"

    def finish(self):
        where = {}
        for name, value in self.data.items():
            where[name] = 0x100 + len(self.b)
            self.b += value
        for offset, name in self.fix:
            self.b[offset:offset + 2] = self.w(where[name])
        for offset, target in self.jumps:
            self.b[offset:offset + 2] = self.w(self.labels[target] - (offset + 2))
        return bytes(self.b)


def program():
    c = Asm()
    c.data = {"title": b"r3i6nos pad test: press the pad; Esc (B) three times leaves\r\n$", "file": b"R.BIN\0",
              "handle": b"\0\0", "start": b"\0\0", "record": b"\0\0\0", "flags": b"\0", "mouse": b"\0", "x": b"\0", "y": b"\0", "escapes": b"\0"}
    c(0xB8, c.w(3), 0xCD, 0x10)                                    # text mode
    c.at((0xBA,), "title")
    c(0xB4, 0x09, 0xCD, 0x21)
    c(0x31, 0xC0, 0xCD, 0x33, 0xB8, c.w(1), 0xCD, 0x33)            # the mouse, shown
    c(0xB4, 0x3C, 0x31, 0xC9)
    c.at((0xBA,), "file")
    c(0xCD, 0x21)
    c.at((0xA3,), "handle")
    c(0xB8, c.w(0x40), 0x8E, 0xC0, 0x26, 0xA1, c.w(0x6C))          # es = BIOS data; ax = ticks
    c.at((0xA3,), "start")

    c.label("loop")
    c(0xB4, 0x11, 0xCD, 0x16)                                      # a key waiting?
    c.jump((0x0F, 0x84), "no key")
    c(0xB4, 0x10, 0xCD, 0x16)                                      # ah scan, al ascii
    c.at((0x88, 0x26), "record_scan")
    c.at((0xA2,), "record_value")
    c.at((0xC6, 0x06), "record")
    c(ord("K"))
    c.jump((0xE8,), "keep")
    c.at((0xA0,), "record_scan")
    c.jump((0xE8,), "hex")
    c.at((0x80, 0x3E), "record_scan")
    c(0x01)                                                        # Esc?
    c.jump((0x0F, 0x85), "no key")
    c.at((0xFE, 0x06), "escapes")
    c.at((0x80, 0x3E), "escapes")
    c(0x03)
    c.jump((0x0F, 0x84), "done")
    c.label("no key")

    c(0xB4, 0x02, 0xCD, 0x16, 0x24, 0x0F)                          # shift keys
    c.at((0x3A, 0x06), "flags")
    c.jump((0x0F, 0x84), "same flags")
    c.at((0xA2,), "flags")
    c.at((0xA2,), "record_scan")
    c.at((0xC6, 0x06), "record_value")
    c(0)
    c.at((0xC6, 0x06), "record")
    c(ord("S"))
    c.jump((0xE8,), "keep")
    c.label("same flags")

    c(0xB8, c.w(3), 0xCD, 0x33)                                    # bx buttons, cx x, dx y
    c(0xD1, 0xE9, 0xD1, 0xE9, 0xD1, 0xEA, 0xD1, 0xEA)              # x and y by four
    c(0x88, 0xD8)                                                  # al = buttons
    c.at((0x3A, 0x06), "mouse")
    c.jump((0x0F, 0x84), "same buttons")
    c.at((0xA2,), "mouse")
    c.at((0xA2,), "record_scan")
    c.at((0x88, 0x0E), "record_value")
    c.at((0xC6, 0x06), "record")
    c(ord("B"))
    c(0x51, 0x52)
    c.jump((0xE8,), "keep")
    c(0x5A, 0x59)
    c.label("same buttons")
    c.at((0x3A, 0x0E), "x")
    c.jump((0x0F, 0x85), "moved")
    c.at((0x3A, 0x16), "y")
    c.jump((0x0F, 0x84), "still")
    c.label("moved")
    c.at((0x88, 0x0E), "x")
    c.at((0x88, 0x16), "y")
    c.at((0x88, 0x0E), "record_scan")
    c.at((0x88, 0x16), "record_value")
    c.at((0xC6, 0x06), "record")
    c(ord("P"))
    c.jump((0xE8,), "keep")
    c.label("still")

    c(0xB8, c.w(0x40), 0x8E, 0xC0, 0x26, 0xA1, c.w(0x6C))
    c.at((0x2B, 0x06), "start")
    c(0x3D, c.w(LIMIT))
    c.jump((0x0F, 0x82), "loop")
    c.label("done")
    c.at((0x8B, 0x1E), "handle")
    c(0xB4, 0x3E, 0xCD, 0x21, 0xB8, c.w(3), 0xCD, 0x10, 0xB8, c.w(0x4C00), 0xCD, 0x21)

    c.label("keep")                                                # write the three bytes of "record"
    c.at((0x8B, 0x1E), "handle")
    c(0xB9, c.w(3))
    c.at((0xBA,), "record")
    c(0xB4, 0x40, 0xCD, 0x21, 0xC3)

    c.label("hex")                                                 # print al in hex, then a space
    c(0x50, 0xC0, 0xE8, 0x04)
    c.jump((0xE8,), "digit")
    c(0x58, 0x24, 0x0F)
    c.jump((0xE8,), "digit")
    c(0xB8, c.w(0x0E20), 0x31, 0xDB, 0xCD, 0x10, 0xC3)
    c.label("digit")
    c(0x04, 0x30, 0x3C, 0x39, 0x76, 0x02, 0x04, 0x07, 0xB4, 0x0E, 0x31, 0xDB, 0xCD, 0x10, 0xC3)

    # the second and third bytes of "record" have names of their own
    record = c.data.pop("record")
    c.data = {**c.data, "record": record[:1], "record_scan": record[1:2], "record_value": record[2:]}
    return c.finish()


def records(raw):
    return [(chr(raw[i]), raw[i + 1], raw[i + 2]) for i in range(0, len(raw) - 2, 3)]


def check(seen):
    """What is wrong with what the program saw while pad.script played; nothing when every control arrived."""
    wrong = []
    keys = [a for kind, a, _ in seen if kind == "K"]
    # A, Up, R1+Up, L1+R1, X, Y, R3, Fn, the right stick down, B three times: scan codes in that order
    want = [0x1C, 0x48, 0x49, 0x44, 0x0E, 0x0F, 0x39, 0x3B, 0x50, 0x01, 0x01, 0x01]
    if keys != want:
        wrong.append(f"keys {[f'{k:02X}' for k in keys]}, wanted {[f'{k:02X}' for k in want]}")
    shifts = [a for kind, a, _ in seen if kind == "S"]
    for flag, name in ((0x02, "Shift (L2)"), (0x04, "Ctrl (R2)")):
        if flag not in shifts:
            wrong.append(f"{name} never held: {shifts}")
    buttons = [a for kind, a, _ in seen if kind == "B"]
    if buttons != [1, 0, 2, 0]:
        wrong.append(f"mouse buttons {buttons}, wanted left (Select) then right (Start)")
    moves = [(a * 4, b * 4) for kind, a, b in seen if kind == "P"]
    if not moves:
        wrong.append("the mouse never moved")
    else:
        (x0, y0), (x1, y1) = moves[0], moves[-1]
        if not 80 <= x1 - x0 <= 150:                       # a second at 120 pixels a second
            wrong.append(f"the left stick moved the mouse {x1 - x0} across in a second")
        if y1 <= y0:
            wrong.append("the left stick did not move the mouse down")
    return wrong


def main(argv):
    if len(argv) != 3 or argv[1] not in ("build", "show", "check"):
        print(__doc__)
        return 2
    folder = Path(argv[2])
    if argv[1] == "build":
        (folder / "PADTEST.COM").write_bytes(program())
    elif argv[1] == "show":
        for kind, a, b in records((folder / "R.BIN").read_bytes()):
            print(kind, f"{a:02X} {b:02X}" if kind != "P" else f"x {a * 4} y {b * 4}")
    else:
        wrong = check(records((folder / "R.BIN").read_bytes()))
        for line in wrong:
            print("WRONG", line)
        print(f"pad test: {len(wrong)} wrong")
        return 1 if wrong else 0
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
