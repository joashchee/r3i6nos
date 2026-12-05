"""tools/dosbox-spike/dosbox-spike with a stand-in emulator: the passes, the video fallback, the report, a hang."""
import importlib.machinery
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SPIKE = Path(__file__).resolve().parent.parent / "tools" / "dosbox-spike" / "dosbox-spike"

FAKE = """#!/usr/bin/env python3
import pathlib, re, sys, time
conf = pathlib.Path(sys.argv[2]).read_text()
if "PROBE.COM" in conf:
    c = pathlib.Path(re.search(r'mount c "(.*)"', conf).group(1))
    assert (c / "PROBE.COM").read_bytes()[:1] in (b"\\xbb", b"\\xb8")
    import os, signal
    n = [0]
    def dump(*_):
        n[0] += 1
        print("r3time snapshot"); print("r3time events %d %d" % (n[0] * 900000000, n[0] * 100)); print("r3time line %d %d" % (n[0] * 600000000, n[0] * 70))
        print("r3time convert %d %d" % (n[0] * 100000000, n[0] * 70)); print("r3time end", flush=True)
    if os.environ.get("R3I6NOS_TIMING"):
        signal.signal(signal.SIGUSR1, dump)
    def wait(s):
        end = time.time() + s
        while time.time() < end: time.sleep(0.02)
    wait(0.3); (c / "BEGIN.TMP").write_text(""); wait(1.0); (c / "END.TMP").write_text(""); wait(0.5)
    sys.exit(0)
if "opengles2" in conf and {fail_gles}:
    print("ABORT: SDL: Could not initialize video: no OpenGL"); sys.exit(1)
if {hang}:
    time.sleep(60)
c = pathlib.Path(re.search(r'mount c "(.*)"', conf).group(1))
time.sleep(1.2)
(c / "IOCHECK.TXT").write_text("Processor, integer   36 million loops a second\\nMixing in software   505 voices at 22 kHz\\nnoise\\nUltraSound 14   14 14 44100 14/14 100% 70 kept up\\nFM 9   9 9 0 0/0  53% 37 too slow\\n")
print("ALSA lib pcm.c:(snd_pcm_recover) underrun occurred")
"""


class Spike(unittest.TestCase):
    def run_spike(self, fail_gles=False, hang=False, **env):
        tmp = Path(tempfile.mkdtemp())
        box = tmp / "box"
        box.write_text(FAKE.format(fail_gles=fail_gles, hang=hang))
        box.chmod(0o755)
        (tmp / "IOCHECK").mkdir()
        (tmp / "IOCHECK" / "IOCHECK.EXE").write_bytes(b"MZ")
        full = dict(os.environ, R3I6NOS_DOSSPIKE_BOX=str(box), R3I6NOS_DOSSPIKE_IOCHECK=str(tmp / "IOCHECK"),
                    R3I6NOS_DOSSPIKE_OUT=str(tmp / "out"), R3I6NOS_PORTQUIT=str(tmp / "none"), R3I6NOS_DOSSPIKE_TICKS="70", **env)
        done = subprocess.run([sys.executable, str(SPIKE)], env=full, capture_output=True, text=True, timeout=120)
        return done, (tmp / "out" / "r36s-report.txt").read_text(), tmp / "out"

    def test_the_default_run_times_the_probes_and_io_checker(self):
        done, text, out = self.run_spike()
        self.assertEqual(done.returncode, 0, done.stderr + text)
        self.assertEqual(text.count("INFO probe "), 10, text)
        self.assertEqual(text.count(" screen: "), 9, text)                     # every probe but the untimed one
        self.assertIn("INFO time 640-still screen: 600 ms per DOS second in 70 line events: convert 100", text)
        self.assertNotIn("time 640-still-untimed", text)
        conf = lambda n: next(out.glob(f"run-*/{n}/dosbox.conf")).read_text()
        self.assertIn("r3_fast_opl = true", conf("640-still"))
        self.assertNotIn("r3_linecache", conf("640-still"))
        self.assertIn("r3_linecache = true", conf("640-still-cache"))
        self.assertIn("vga_render_per_scanline = false", conf("640-still-4parts"))
        self.assertIn("dos_rate = 35", conf("640-still-35hz"))
        self.assertIn("[mixer]\nnosound = true", conf("640-still-nosound"))
        self.assertTrue(list(out.glob("run-*/IOCHECK-timed-8000.TXT")))
        self.assertIn("INFO iocheck: Mixing in software 505 voices at 22 kHz", text)
        self.assertNotIn("noise", text)
        self.assertIn("INFO real time: FELL BEHIND: clock 53 to 100%, 37 to 70 frames a second over 2 sound loads", text)
        self.assertIn("INFO sound underruns logged: 1", text)
        self.assertEqual(text.splitlines()[-1], "end")

    def test_falls_back_when_gles_gives_no_window(self):
        done, text, _ = self.run_spike(fail_gles=True, R3I6NOS_DOSSPIKE_PASSES="timed-8000,second")
        self.assertEqual(done.returncode, 0, done.stderr + text)
        self.assertIn("INFO video gles2: ", text)
        self.assertIn("INFO video: software-nomouse", text)
        self.assertEqual(text.count("video gles2-nomouse"), 1)

    def test_a_hang_is_ended_and_said(self):
        done, text, _ = self.run_spike(hang=True, R3I6NOS_DOSSPIKE_TIMEOUT="2", R3I6NOS_DOSSPIKE_PASSES="timed-8000")
        self.assertEqual(done.returncode, 1)
        self.assertIn("FAIL finished: exit none: killed after the time limit", text)
        self.assertEqual(text.splitlines()[-1], "end")

    def test_only_audio_threads_ask_for_real_time_and_a_refusal_is_kept(self):
        spike = importlib.machinery.SourceFileLoader("spike", str(SPIKE)).load_module()
        asked, done = [], {}

        def setter(tid, *_):
            asked.append(tid)
            if tid == 3:
                raise PermissionError(1, "Operation not permitted")

        seen = {1: ("dosbox", 0), 2: ("SDLAudioP2", 0), 3: ("SDLAudioP3", 0)}
        spike.audio_rt(seen, done, setter)
        spike.audio_rt(seen, done, setter)                      # once each
        self.assertEqual(asked, [2, 3])
        self.assertIn("granted", done[2][1])
        self.assertEqual(done[3], (False, "refused: Operation not permitted"))


    def test_probe_programs(self):
        sys.path.insert(0, str(SPIKE.parent))
        import probe
        quiet, loud = probe.probe(mode="text", changing=False), probe.probe(gus=True, fm=True, busy=True)
        self.assertLess(len(quiet), 200)
        self.assertGreater(len(loud), 3000)
        self.assertIn(b"BEGIN.TMP\0", quiet)
        self.assertIn(b"\xf4", quiet)                            # halts
        self.assertIn(b"\x03\x05\x31\xc2\x47", loud)             # works
        self.assertAlmostEqual(probe.RATE, 70.0, places=1)


if __name__ == "__main__":
    unittest.main()
