"""r3i6nos-tidy (docs/STORAGE.md, "Housekeeping at boot"): only real platform litter goes, on fake cards in a temporary folder."""
import importlib.machinery
import importlib.util
import io
import os
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest import mock

SRC = Path(__file__).resolve().parent.parent / "overlay/usr/local/bin/r3i6nos-tidy"

APPLEDOUBLE = b"\x00\x05\x16\x07\x00\x02\x00\x00Mac OS X        " + b"\x00" * 64
DS_STORE = b"\x00\x00\x00\x01Bud1" + b"\x00" * 64
OLE = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1" + b"\x00" * 64


def load(env):
    with mock.patch.dict(os.environ, env):
        loader = importlib.machinery.SourceFileLoader("r3i6nos_tidy", str(SRC))
        spec = importlib.util.spec_from_loader("r3i6nos_tidy", loader)
        mod = importlib.util.module_from_spec(spec)
        sys.dont_write_bytecode = True
        loader.exec_module(mod)
    return mod


def put(path, data=b"x"):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


class Tidy(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        t = self.t = Path(self.tmp.name)
        for d in ("boot", "roms", "roms2", "run/r3i6nos", "proc"):
            (t / d).mkdir(parents=True)
        self.env = {
            "R3I6NOS_BOOT": str(t / "boot"), "R3I6NOS_CARDS_STATE": str(t / "run/r3i6nos/cards"),
            "R3I6NOS_SETUP_SOURCE": str(t / "run/r3i6nos/setup-source"), "R3I6NOS_TIDY_STATE": str(t / "run/r3i6nos/tidy"),
            "R3I6NOS_PROC": str(t / "proc"),
        }
        self.mounts(["boot", "roms", "roms2"])
        (t / "run/r3i6nos/cards").write_text(f"SYSTEM_AT={t / 'roms'}\nDATA_AT={t / 'roms2'}\n")

    def tearDown(self):
        self.tmp.cleanup()

    def mounts(self, names):
        lines = ["/dev/mmcblk0p2 / ext4 rw 0 0"] + [f"/dev/x {self.t / n} vfat rw 0 0" for n in names]
        (self.t / "proc/mounts").write_text("\n".join(lines) + "\n")

    def run_boot(self):
        mod = load(self.env)
        with redirect_stderr(io.StringIO()):
            self.assertEqual(mod.main(["r3i6nos-tidy", "boot"]), 0)
        return (self.t / "run/r3i6nos/tidy").read_text()

    def test_litter_goes_from_every_card(self):
        t = self.t
        for card in ("boot", "roms", "roms2"):
            put(t / card / "._Image", APPLEDOUBLE)
            put(t / card / "Love 11.5" / "._Game.love", APPLEDOUBLE)
            put(t / card / "Love 11.5" / "Game.love", b"PK\x03\x04game")
            put(t / card / "native_deb" / "._App.deb", APPLEDOUBLE)
            put(t / card / "native_deb" / "App.deb", b"!<arch>\n")
            put(t / card / "Pictures" / ".DS_Store", DS_STORE)
            put(t / card / "Pictures" / "Thumbs.db", OLE)
            put(t / card / ".fseventsd" / "fseventsd-uuid", b"u")
            put(t / card / ".Spotlight-V100" / "Store-V2" / "db", b"d" * 100)
        state = self.run_boot()
        for card in ("boot", "roms", "roms2"):
            left = sorted(str(p.relative_to(t / card)) for p in (t / card).rglob("*") if p.is_file())
            self.assertEqual(left, ["Love 11.5/Game.love", "native_deb/App.deb"], card)
            self.assertFalse((t / card / ".fseventsd").exists())
        self.assertIn(f"BOOT={t / 'boot'} files=5 dirs=2", state)
        self.assertIn(f"SYSTEM={t / 'roms'} files=5 dirs=2", state)
        self.assertIn(f"DATA={t / 'roms2'} files=5 dirs=2", state)
        self.assertIn("SECONDS=", state)

    def test_a_file_that_only_has_the_name_stays(self):
        t = self.t
        put(t / "roms" / "._notes.txt", b"my own notes")
        put(t / "roms" / ".DS_Store", b"not finder's")
        put(t / "roms" / "thumbs.db", b"SQLite format 3\x00")
        put(t / "roms" / "._empty", b"")
        put(t / "roms" / "sub" / ".fseventsd" / "x", b"x")       # not at the root: kept
        self.run_boot()
        for p in ("._notes.txt", ".DS_Store", "thumbs.db", "._empty", "sub/.fseventsd/x"):
            self.assertTrue((t / "roms" / p).exists(), p)

    def test_waste_bins_and_links_are_not_walked(self):
        t = self.t
        outside = t / "outside"
        put(outside / "._kept", APPLEDOUBLE)
        for bin_ in (".Trashes/501", "$RECYCLE.BIN/S-1", ".Trash-1000/files", "System Volume Information"):
            put(t / "roms" / bin_ / "._deleted", APPLEDOUBLE)
        (t / "roms" / "link").symlink_to(outside)
        (t / "roms" / "._link").symlink_to(outside / "._kept")
        self.run_boot()
        self.assertTrue((outside / "._kept").exists())
        self.assertTrue((t / "roms" / "._link").is_symlink())
        for bin_ in (".Trashes/501", "$RECYCLE.BIN/S-1", ".Trash-1000/files", "System Volume Information"):
            self.assertTrue((t / "roms" / bin_ / "._deleted").exists(), bin_)

    def test_only_mounted_cards(self):
        t = self.t
        put(t / "roms2" / "._Game.love", APPLEDOUBLE)
        put(t / "boot" / "._Image", APPLEDOUBLE)
        self.mounts(["roms"])                  # the data card and BOOT are not mounted
        state = self.run_boot()
        self.assertTrue((t / "roms2" / "._Game.love").exists())
        self.assertTrue((t / "boot" / "._Image").exists())
        self.assertNotIn("DATA=", state)
        self.assertNotIn("BOOT=", state)
        self.assertIn("SYSTEM=", state)

    def test_no_cards_state(self):
        (self.t / "run/r3i6nos/cards").unlink()
        put(self.t / "roms" / "._x", APPLEDOUBLE)
        state = self.run_boot()
        self.assertTrue((self.t / "roms" / "._x").exists())
        self.assertIn("BOOT=", state)          # BOOT is still tidied: it is found by its mount, not by r3i6nos-cards

    def test_setup_boot_touches_nothing(self):
        t = self.t
        (t / "run/r3i6nos/setup-source").write_text("mmcblk1\n")
        for card in ("boot", "roms", "roms2"):
            put(t / card / "._x", APPLEDOUBLE)
        state = self.run_boot()
        for card in ("boot", "roms", "roms2"):
            self.assertTrue((t / card / "._x").exists(), card)
        self.assertIn("SKIPPED=setup boot", state)

    def test_the_data_card_at_roms_is_tidied_once(self):
        t = self.t
        (t / "run/r3i6nos/cards").write_text(f"SYSTEM_AT=none\nDATA_AT={t / 'roms'}\n")
        put(t / "roms" / "._x", APPLEDOUBLE)
        state = self.run_boot()
        self.assertFalse((t / "roms" / "._x").exists())
        self.assertEqual(state.count(str(t / "roms") + " "), 1)

    def test_dry_run_changes_nothing(self):
        t = self.t
        put(t / "roms" / "._x", APPLEDOUBLE)
        put(t / "roms" / ".fseventsd" / "y", b"y")
        mod = load(self.env)
        out = io.StringIO()
        with redirect_stdout(out), redirect_stderr(io.StringIO()):
            self.assertEqual(mod.main(["r3i6nos-tidy", "--dry-run", str(t / "roms")]), 0)
        self.assertIn(str(t / "roms" / "._x"), out.getvalue())
        self.assertIn(str(t / "roms" / ".fseventsd"), out.getvalue())
        self.assertTrue((t / "roms" / "._x").exists())
        self.assertTrue((t / "roms" / ".fseventsd" / "y").exists())

    def test_never_fails_the_boot(self):
        self.env["R3I6NOS_TIDY_STATE"] = str(self.t / "boot" / "._x" / "cannot")  # a file where the folder must be
        put(self.t / "boot" / "._x", b"plain")
        mod = load(self.env)
        with redirect_stderr(io.StringIO()):
            self.assertEqual(mod.main(["r3i6nos-tidy", "boot"]), 0)

    def test_status(self):
        mod = load(self.env)
        with redirect_stdout(io.StringIO()):
            self.assertEqual(mod.main(["r3i6nos-tidy", "status"]), 1)
        self.run_boot()
        out = io.StringIO()
        with redirect_stdout(out):
            self.assertEqual(mod.main(["r3i6nos-tidy", "status"]), 0)
        self.assertIn("SECONDS=", out.getvalue())


if __name__ == "__main__":
    unittest.main()
