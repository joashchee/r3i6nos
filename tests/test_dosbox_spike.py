"""tools/dosbox-spike with stand-in emulators: the comparison, the video fallback, the report, a hang; probe.py and lfntest.py."""
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOL = Path(__file__).resolve().parent.parent / "tools" / "dosbox-spike"
SPIKE = TOOL / "dosbox-spike"
RECORD = Path(__file__).resolve().parent / "fixtures" / "lfntest-dosbox-x.bin"      # what DOSBox-X 2026.10.01 answered, lfn on
sys.path.insert(0, str(TOOL))
sys.dont_write_bytecode = True
import lfntest   # noqa: E402
import probe     # noqa: E402

FAKE = """#!/usr/bin/env python3
import pathlib, re, shutil, sys, time
conf = pathlib.Path(sys.argv[2]).read_text()
x = "-nomenu" in sys.argv
if x and "fullscreen = false" in conf and {fail_window}:
    print("LOG: crash"); sys.exit(11)
if {hang}:
    time.sleep(60)
c = pathlib.Path(re.search(r'mount c "(.*)"', conf).group(1))
if "PROBE.COM" in conf:
    time.sleep(0.2); (c / "BEGIN.TMP").write_text(""); time.sleep(0.4); (c / "END.TMP").write_text(""); time.sleep(0.2)
elif "LFNTEST.COM" in conf:
    shutil.copy({record!r}, c / "R.BIN")
    (c / "Left Behind Folder").mkdir(); (c / "Left Behind Folder" / "Kept Long Name.text").write_text("")
else:
    time.sleep(1.2)
    (c / "IOCHECK.TXT").write_text("Mixing in software   505 voices at 22 kHz\\nnoise\\nUltraSound 14   14 14 44100 14/14 100% 70 kept up\\nFM 9   9 9 0 0/0  53% 37 too slow\\n")
"""


class Spike(unittest.TestCase):
    def run_spike(self, fail_window=False, hang=False, **env):
        tmp = Path(tempfile.mkdtemp())
        box = tmp / "box"
        box.write_text(FAKE.format(fail_window=fail_window, hang=hang, record=str(RECORD)))
        box.chmod(0o755)
        (tmp / "IOCHECK").mkdir()
        (tmp / "IOCHECK" / "IOCHECK.EXE").write_bytes(b"MZ")
        full = dict(os.environ, R3I6NOS_DOSSPIKE_BOX=str(box), R3I6NOS_DOSSPIKE_XBOX=str(box), R3I6NOS_DOSSPIKE_IOCHECK=str(tmp / "IOCHECK"),
                    R3I6NOS_DOSSPIKE_OUT=str(tmp / "out"), R3I6NOS_PORTQUIT=str(tmp / "none"), R3I6NOS_DOSSPIKE_TICKS="28", **env)
        done = subprocess.run([sys.executable, str(SPIKE)], env=full, capture_output=True, text=True, timeout=200)
        return done, (tmp / "out" / "r36s-report.txt").read_text(), tmp / "out"

    def test_both_emulators_long_names_and_io_checker(self):
        done, text, out = self.run_spike()
        self.assertEqual(done.returncode, 0, done.stderr + text)
        self.assertEqual(text.count("INFO probe "), 14, text)
        self.assertEqual(text.count("INFO compare "), 9, text)                       # seven probes, two cycle settings
        self.assertIn("PASS long file names: all 45 calls", text)
        conf = lambda n: next(out.glob(f"run-*/{n}/dosbox.conf")).read_text()
        self.assertIn("r3_partial_upload = true", conf("640-still"))
        self.assertIn("r3_fast_opl = true", conf("640-still"))
        self.assertIn("r3_lfn = false", conf("640-still"))
        self.assertIn("r3_lfn = true", conf("lfn"))
        self.assertIn("oplemu = fast", conf("x-640-still"))
        self.assertIn("cycles = fixed 8000", conf("x-8000"))
        for name in ("staging-8000", "x-8000", "staging-12000", "x-12000"):
            self.assertTrue(list(out.glob(f"run-*/IOCHECK-{name}.TXT")), name)
        self.assertIn("INFO real time: FELL BEHIND: clock 53 to 100%, 37 to 70 frames a second over 2 sound loads", text)
        self.assertNotIn("noise", text)
        self.assertEqual(text.splitlines()[-1], "end")

    def test_another_way_to_a_window_is_tried_and_kept(self):
        done, text, _ = self.run_spike(fail_window=True, R3I6NOS_DOSSPIKE_PASSES="x-640-still,x-13h-changing")
        self.assertEqual(done.returncode, 0, done.stderr + text)
        self.assertIn("INFO video x surface-gles2: no figures: exit 11", text)
        self.assertIn("INFO video x: fullscreen", text)
        self.assertEqual(text.count("INFO video x surface-software"), 1)             # the second probe starts with what worked

    def test_a_hang_is_ended_and_said(self):
        done, text, _ = self.run_spike(hang=True, R3I6NOS_DOSSPIKE_TIMEOUT="2", R3I6NOS_DOSSPIKE_PASSES="x-8000")
        self.assertEqual(done.returncode, 1)
        self.assertIn("FAIL finished: exit none: killed after the time limit", text)
        self.assertEqual(text.splitlines()[-1], "end")


class Programs(unittest.TestCase):
    def test_probe_programs(self):
        quiet, loud = probe.probe(mode="text", changing=False), probe.probe(gus=True, fm=True, busy=True)
        self.assertLess(len(quiet), 220)
        self.assertGreater(len(loud), 3000)
        self.assertIn(b"BEGIN.TMP\0", quiet)
        self.assertIn(b"\xf4", quiet)                                              # halts
        self.assertIn(b"\x03\x05\x31\xc2\x47", loud)                               # works
        self.assertAlmostEqual(probe.RATE, 70.0, places=1)

    def test_the_sound_probes_play_harmonic_notes(self):
        for hz in probe.NOTES:
            self.assertEqual(hz % probe.FUNDAMENTAL, 0)
            block, number = probe.fm_pitch(hz)
            self.assertAlmostEqual(number * probe.OPL_RATE / (1 << (20 - block)) / hz, 1, delta=0.002)
            self.assertAlmostEqual(probe.gus_pitch(hz) / 1024 * probe.GUS_RATE / probe.GUS_PERIOD / hz, 1, delta=0.002)

    def test_the_long_name_record_of_dosbox_x_reads_as_right(self):
        code, steps = lfntest.build()
        self.assertIn(b"Long File Name Probe.text\0", code)
        results = lfntest.parse(RECORD.read_bytes(), steps)
        self.assertEqual(len(results), len(steps))
        self.assertEqual(lfntest.check(results), [])

    def test_a_wrong_answer_is_found(self):
        _, steps = lfntest.build()
        results = lfntest.parse(RECORD.read_bytes(), steps)
        results["climb out"]["failed"] = False
        self.assertIn("climb out: should have failed", lfntest.check(results))
        self.assertTrue(lfntest.check(lfntest.parse(RECORD.read_bytes()[:100], steps)))


if __name__ == "__main__":
    unittest.main()
