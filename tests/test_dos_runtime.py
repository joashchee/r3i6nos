"""tools/dos-runtime: the launcher r3i6nos-run-dos (with a stand-in emulator), the DOS test programs and the pad sample."""
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
RT = REPO / "tools" / "dos-runtime"
RUN = RT / "run"
SAMPLE = REPO / "tools" / "runtimes" / "samples" / "DOS" / "Pad_Test" / "PADTEST.COM"
RECORD = Path(__file__).resolve().parent / "fixtures" / "lfntest-dosbox-x.bin"      # what DOSBox-X 2026.10.01 answered, lfn on
sys.path.insert(0, str(RT / "test"))
sys.dont_write_bytecode = True
import lfntest   # noqa: E402
import padtest   # noqa: E402
import probe     # noqa: E402

FAKE = """#!/usr/bin/env python3
import os, pathlib, sys
a = sys.argv[1:]
if "--version" in a:
    print("dosbox-staging, version 0.81.2"); sys.exit(0)
confs = [a[i + 1] for i, w in enumerate(a) if w == "-conf"]
print("ARGS", " ".join(w for w in a if w.startswith("--")))
for c in confs:
    print("== CONF", os.path.basename(c)); print(pathlib.Path(c).read_text())
print("ENV", os.environ.get("R3I6NOS_PAD"), os.environ.get("R3I6NOS_PAD_MAP"))
print("CWD", os.getcwd())
sys.exit(int(os.environ.get("FAKE_RC", "0")))
"""


class Launcher(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        rt = self.tmp / "rt"
        rt.mkdir()
        (rt / "dosbox").write_text(FAKE)
        (rt / "dosbox").chmod(0o755)
        self.env = dict(os.environ, R3I6NOS_DOS_RT=str(rt), R3I6NOS_DOS_CONFIG=str(self.tmp / "config"))
        self.env.pop("R3I6NOS_PAD_MAP", None)

    def folder(self, name, *files, **texts):
        d = self.tmp / name
        d.mkdir()
        for f in files:
            (d / f).write_bytes(b"MZ")
        for f, text in texts.items():
            (d / f.replace("__", ".").replace("_", "-")).write_text(text)
        return d

    def run_dos(self, target, **env):
        return subprocess.run(["bash", str(RUN), str(target)], env=dict(self.env, **env), capture_output=True, text=True, timeout=60)

    def program(self, target):
        done = self.run_dos(target)
        self.assertEqual(done.returncode, 0, done.stderr)
        return done.stdout.split("c:\n", 1)[1].split("\nexit", 1)[0]

    def test_the_runtime_settings_and_the_start(self):
        d = self.folder("IOCHECK.idos", "IOCHECK.EXE", "OTHER.COM")
        (d / "dosbox.conf").write_text("[autoexec]\nWRONG\n")
        done = self.run_dos(d)
        self.assertEqual(done.returncode, 0, done.stderr)
        out = done.stdout
        for line in ("r3_partial_upload = true", "r3_lfn = true", "r3_fast_opl = true", "lpt_dac = covox", "cycles = 8000", "texture_renderer = opengles2",
                     f'mount c "{d}"', "ARGS --noprimaryconf --nolocalconf", "ENV 1 None"):
            self.assertIn(line, out)
        self.assertNotIn("WRONG", out)                          # a dosbox.conf made for another host is not used
        self.assertNotIn(f"CWD {d.resolve()}\n", out)
        self.assertEqual(self.program(d), "IOCHECK.EXE")

    def test_which_program(self):
        self.assertEqual(self.program(self.folder("My-Game", "MYGAME.EXE", "SETUP.EXE")), "MYGAME.EXE")
        self.assertEqual(self.program(self.folder("one", "ONLY.EXE", "HELPER.BAT")), "ONLY.EXE")
        self.assertEqual(self.program(self.folder("scripts", "RUN.BAT", "X.COM", "Y.COM")), "RUN.BAT")
        self.assertEqual(self.program(self.folder("lone", "padtest.com")), "padtest.com")
        self.assertEqual(self.program(self.folder("named", "A.EXE", "B.EXE", r3i6nos_run__txt="B.EXE /fast\r\n")), "B.EXE /fast")
        self.assertEqual(self.program(self.folder("file", "GAME.EXE") / "GAME.EXE"), "GAME.EXE")

    def test_a_folder_may_change_settings_and_keys(self):
        d = self.folder("keys", "K.EXE", r3i6nos_dos__conf="[cpu]\ncycles = 12000\n", r3i6nos_pad__txt="x = space\n")
        out = self.run_dos(d).stdout
        self.assertLess(out.index("cycles = 8000"), out.index("cycles = 12000"))
        self.assertLess(out.index("cycles = 12000"), out.index("CONF start.conf"))
        self.assertIn(f"ENV 1 {d}/r3i6nos-pad.txt", out)

    def test_what_cannot_be_run_is_said(self):
        for target, words in ((self.folder("two", "A.EXE", "B.EXE"), "which program"), (self.tmp / "none", "does not exist"),
                              (self.folder("long", "A.EXE", r3i6nos_run__txt="Long Program Name.exe\n"), "is not in"), (self.folder("odd", "A.EXE", r3i6nos_run__txt="A+B.EXE\n"), "not a DOS program name")):
            done = self.run_dos(target)
            self.assertEqual(done.returncode, 2, done.stdout)
            self.assertIn(words, done.stderr)

    def test_the_exit_status_and_the_version(self):
        self.assertEqual(self.run_dos(self.folder("bad", "B.EXE"), FAKE_RC="3").returncode, 3)
        self.assertIn("dosbox-staging", subprocess.run(["bash", str(RUN), "--version"], env=self.env, capture_output=True, text=True).stdout)


class Programs(unittest.TestCase):
    def test_the_committed_pad_sample_is_what_its_source_makes(self):
        self.assertEqual(SAMPLE.read_bytes(), padtest.program())

    def test_the_pad_check_finds_what_is_missing(self):
        good = [("P", 80, 24)] + [("K", k, 0) for k in (0x1C, 0x48, 0x49, 0x44, 0x0E, 0x0F, 0x39, 0x3B, 0x50, 1, 1, 1)] + \
               [("S", 2, 0), ("S", 4, 0), ("B", 1, 0), ("B", 0, 0), ("B", 2, 0), ("B", 0, 0), ("P", 108, 32)]
        self.assertEqual(padtest.check(good), [])
        self.assertTrue(padtest.check(good[:-1]))
        self.assertTrue(padtest.check([]))

    def test_probe_programs_play_harmonic_notes(self):
        for hz in probe.NOTES:
            self.assertEqual(hz % probe.FUNDAMENTAL, 0)
            block, number = probe.fm_pitch(hz)
            self.assertAlmostEqual(number * probe.OPL_RATE / (1 << (20 - block)) / hz, 1, delta=0.002)
            self.assertAlmostEqual(probe.gus_pitch(hz) / 1024 * probe.GUS_RATE / probe.GUS_PERIOD / hz, 1, delta=0.002)
        self.assertIn(b"BEGIN.TMP\0", probe.probe(gus=True, fm=True))

    def test_the_long_name_record_of_dosbox_x_reads_as_right(self):
        _, steps = lfntest.build()
        results = lfntest.parse(RECORD.read_bytes(), steps)
        self.assertEqual(len(results), len(steps))
        self.assertEqual(lfntest.check(results), [])
        results["climb out"]["failed"] = False
        self.assertIn("climb out: should have failed", lfntest.check(results))


if __name__ == "__main__":
    unittest.main()
