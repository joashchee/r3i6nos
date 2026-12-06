"""A DOS program that exercises the long file name calls (INT 21h AH=71h) and writes what came back, and the reading of it.

    python3 lfntest.py build FOLDER        writes FOLDER/LFNTEST.COM
    python3 lfntest.py check FOLDER        reads FOLDER/R.BIN after LFNTEST ran there with FOLDER as C:, prints it, exits 1 on a wrong answer

The same program runs on DOSBox-X with `[dos] ver=7.1, lfn=true`, whose answers are the reference.
"""
import struct
import sys
from pathlib import Path

try:
    from probe import Code
except ImportError:                                        # run from elsewhere
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from probe import Code

LONG = "Long File Name Probe.text"
FOLDER = "A Folder With Spaces"
INNER = FOLDER + "\\Inner File.data"
RENAMED = "Renamed Long Name.text"
FIND = ("attr", 0, 4), ("size", 0x20, 4), ("long", 0x2C, 48), ("short", 0x130, 14)


class Program:
    def __init__(self):
        self.c = Code()
        self.data = {}
        self.steps = []                                    # (label, [(field, length)])

    def text(self, value):
        key = "s" + str(len(self.data))
        self.data[key] = value.encode("ascii") + b"\0"
        return key

    def buffer(self, name, length):
        self.data[name] = bytes(length)
        return name

    def at(self, opcode, name, offset=0):                  # an instruction whose 16-bit operand is a data address
        self.c(*opcode)
        self.c.fix.append((len(self.c.b), (name, offset)))
        self.c.b += b"\0\0"

    def write(self, name, length, offset=0):
        self.at((0x8B, 0x1E), "results")                   # mov bx,[results]
        self.c(0xB9, self.c.w(length))
        self.at((0xBA,), name, offset)
        self.c(0xB4, 0x40, 0xCD, 0x21)

    def call(self, label, ax, bx=None, cx=None, dx=None, si=None, di=None, bx_from=None, keep=None, dumps=()):
        """One INT 21h with carry set before (an old DOS leaves it); AX, flags, BX and CX are recorded, then any buffers."""
        for opcode, value in ((0xBB, bx), (0xB9, cx), (0xBA, dx), (0xBE, si), (0xBF, di)):
            if isinstance(value, str):
                self.at((opcode,), value)
            elif value is not None:
                self.c(opcode, self.c.w(value))
        if bx_from:
            self.at((0x8B, 0x1E), bx_from)
        self.c(0xB8, self.c.w(ax), 0xF9, 0xCD, 0x21)
        self.at((0xA3,), "record", 0)
        self.c(0x9C, 0x58)
        self.at((0xA3,), "record", 2)
        self.at((0x89, 0x1E), "record", 4)
        self.at((0x89, 0x0E), "record", 6)
        if keep:
            self.at((0xA1,), "record", 0)
            self.at((0xA3,), keep)
        self.write("record", 8)
        fields = []
        for field, name, offset, length in dumps:
            self.write(name, length, offset)
            fields.append((field, length))
        self.steps.append((label, fields))

    def search(self, label, pattern, more):
        found = [(field, "find", offset, length) for field, offset, length in FIND]
        self.call(label, 0x714E, cx=0x0010, si=1, dx=pattern, di="find", keep="search", dumps=found)
        for i in range(more):
            self.call(f"{label} next {i}", 0x714F, si=1, di="find", bx_from="search", dumps=found)
        self.call(f"{label} close", 0x71A1, bx_from="search")

    def com(self):
        for name, length in (("record", 8), ("results", 2), ("handle", 2), ("search", 2), ("find", 0x13E), ("out", 300), ("fs", 64), ("bytes", 4)):
            self.buffer(name, length)
        c = self.c
        out_name = self.text("R.BIN")
        c(0xB4, 0x3C, 0x31, 0xC9)
        self.at((0xBA,), out_name)
        c(0xCD, 0x21)
        self.at((0xA3,), "results")
        name, folder, inner = self.text(LONG), self.text(FOLDER), self.text(INNER)
        renamed, plain, hi = self.text(RENAMED), self.text("PLAIN.TXT"), self.text("hi")
        root = self.text("C:\\")

        def close(label):
            self.call(label, 0x3E00, bx_from="handle")

        self.call("volume", 0x71A0, dx=root, di="fs", cx=64)
        self.call("create long", 0x716C, bx=0x2002, cx=0, dx=0x12, si=name, keep="handle")
        self.call("write", 0x4000, cx=2, dx=hi, bx_from="handle")
        close("close 1")
        self.call("make folder", 0x7139, dx=folder)
        self.call("create inner", 0x716C, bx=0x2002, cx=0, dx=0x12, si=inner, keep="handle")
        close("close 2")
        self.call("create plain", 0x716C, bx=0x2002, cx=0, dx=0x12, si=plain, keep="handle")
        close("close 3")
        self.search("all", self.text("*.*"), 8)
        self.search("inner", self.text(FOLDER + "\\*.dat?"), 1)
        self.call("find missing", 0x714E, cx=0, si=1, dx=self.text("no such long name.zzz"), di="find")
        self.call("enter folder", 0x713B, dx=self.text(FOLDER.upper()))
        self.call("where", 0x7147, dx=0, si="out", dumps=[("path", "out", 0, 40)])
        self.call("open inside", 0x716C, bx=0, cx=0, dx=1, si=self.text("inner file.data"), keep="handle")
        close("close 4")
        self.call("to root", 0x713B, dx=self.text("\\"))
        self.call("short form", 0x7160, cx=1, si=inner, di="out", dumps=[("path", "out", 0, 40)])
        self.call("long form", 0x7160, cx=2, si=self.text(INNER.lower()), di="out", dumps=[("path", "out", 0, 64)])
        self.call("open long", 0x716C, bx=0, cx=0, dx=1, si=name, keep="handle")
        self.call("read", 0x3F00, cx=2, dx="bytes", bx_from="handle", dumps=[("bytes", "bytes", 0, 2)])
        close("close 5")
        self.call("create over", 0x716C, bx=0, cx=0, dx=0x10, si=name)
        self.call("rename", 0x7156, dx=name, di=renamed)
        self.call("attributes", 0x7143, bx=0, dx=renamed)
        self.call("climb out", 0x716C, bx=0, cx=0, dx=1, si=self.text("..\\..\\..\\..\\etc\\hostname"))
        self.call("folder not empty", 0x713A, dx=folder)
        self.call("delete renamed", 0x7141, si=0, dx=renamed)
        self.call("delete inner", 0x7141, si=0, dx=inner)
        self.call("remove folder", 0x713A, dx=folder)
        self.call("delete plain", 0x7141, si=0, dx=plain)
        self.call("make again", 0x7139, dx=self.text("Left Behind Folder"))
        self.call("leave a file", 0x716C, bx=0x2002, cx=0, dx=0x12, si=self.text("Left Behind Folder\\Kept Long Name.text"), keep="handle")
        close("close 6")
        self.at((0x8B, 0x1E), "results")
        c(0xB4, 0x3E, 0xCD, 0x21, 0xB8, c.w(0x4C00), 0xCD, 0x21)
        where = {}
        for key, value in self.data.items():
            where[key] = 0x100 + len(c.b)
            c.b += value
        for offset, ref in c.fix:
            key, add = ref if isinstance(ref, tuple) else (ref, 0)
            c.b[offset:offset + 2] = c.w(where[key] + add)
        return bytes(c.b)


def build():
    p = Program()
    code = p.com()
    return code, p.steps


def parse(raw, steps):
    out, at = {}, 0
    for label, fields in steps:
        if at + 8 > len(raw):
            break
        ax, flags, bx, cx = struct.unpack_from("<4H", raw, at)
        at += 8
        step = {"ax": ax, "failed": bool(flags & 1), "bx": bx, "cx": cx}
        for field, length in fields:
            chunk = raw[at:at + length]
            at += length
            if field in ("attr", "size"):
                step[field] = int.from_bytes(chunk, "little")
            elif field == "bytes":
                step[field] = chunk.decode("latin-1")
            else:
                step[field] = chunk.split(b"\0")[0].decode("latin-1")
        out[label] = step
    return out


def found(results, label):
    """{long name: short name} of a search."""
    names = {}
    for key, step in results.items():
        if (key == label or key.startswith(label + " next")) and not step["failed"]:
            names[step["long"]] = step["short"]
    return names


def check(results, folder=None):
    wrong = []

    def want(what, ok):
        if not ok:
            wrong.append(what)

    def ok(label):
        want(f"{label}: failed with {results.get(label, {}).get('ax')}", label in results and not results[label]["failed"])

    for label in ("volume", "create long", "write", "make folder", "create inner", "create plain", "enter folder", "where", "open inside",
                  "to root", "short form", "long form", "open long", "read", "rename", "attributes", "delete renamed", "delete inner",
                  "remove folder", "delete plain", "make again", "leave a file"):
        ok(label)
    for label in ("find missing", "create over", "climb out", "folder not empty"):
        want(f"{label}: should have failed", results.get(label, {}).get("failed") is True)
    if wrong:
        return wrong
    want("volume: no long names flagged", results["volume"]["bx"] & 0x4000)
    want("create long: action not 'created'", results["create long"]["cx"] == 2)
    all_found = found(results, "all")
    for name in (LONG, FOLDER, "PLAIN.TXT"):
        want(f"search: {name!r} not listed (got {sorted(all_found)})", name in all_found)
    want("search: the long file has no short name", "~" in all_found.get(LONG, ""))
    want("search inside a folder", list(found(results, "inner")) == ["Inner File.data"])
    want(f"where: {results['where']['path']!r}", results["where"]["path"] == FOLDER)
    want(f"short form: {results['short form']['path']!r}", "~" in results["short form"]["path"])
    want(f"long form: {results['long form']['path']!r}", results["long form"]["path"].endswith(INNER))
    want(f"read: {results['read']['bytes']!r}", results["read"]["bytes"] == "hi")
    if folder is not None:
        kept = sorted(str(p.relative_to(folder)) for p in Path(folder).rglob("*") if p.name not in ("R.BIN", "LFNTEST.COM"))
        want(f"host folder afterwards: {kept}", kept == ["Left Behind Folder", "Left Behind Folder/Kept Long Name.text"])
    return wrong


def main(argv):
    if len(argv) != 3 or argv[1] not in ("build", "check"):
        print(__doc__)
        return 2
    folder = Path(argv[2])
    code, steps = build()
    if argv[1] == "build":
        (folder / "LFNTEST.COM").write_bytes(code)
        return 0
    results = parse((folder / "R.BIN").read_bytes(), steps)
    for label, step in results.items():
        if " next " in label and step["failed"]:
            continue
        extra = " ".join(f"{k}={v!r}" for k, v in step.items() if k not in ("ax", "failed", "bx", "cx"))
        print(f"{label:22} {'error ' + str(step['ax']) if step['failed'] else 'ok':9} {'' if step['failed'] else extra}")
    wrong = check(results, folder)
    print(f"{len(results)} of {len(steps)} calls answered, {len(wrong)} wrong")
    for line in wrong:
        print("WRONG", line)
    return 1 if wrong or len(results) != len(steps) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
