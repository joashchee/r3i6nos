"""scripts/r36s-image.sh: the shared build image's tag follows its definition (no Docker needed: --tag)."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SCRIPT = REPO / "scripts" / "r36s-image.sh"
KINDS = ("build", "clean", "buildroot")


def tag(kind, repo=REPO):
    return subprocess.run(["bash", str(repo / "scripts" / "r36s-image.sh"), "--tag", kind], capture_output=True, text=True)


class ImageTags(unittest.TestCase):
    def test_every_kind_has_a_definition_and_a_stable_tag(self):
        for k in KINDS:
            self.assertTrue((REPO / "tools" / "build-image" / f"{k}.Dockerfile").is_file(), k)
            r = tag(k)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertRegex(r.stdout.strip(), rf"^r36s-{k}:[0-9a-f]{{12}}$")
            self.assertEqual(r.stdout, tag(k).stdout)

    def test_the_tags_differ_between_kinds(self):
        self.assertEqual(len({tag(k).stdout for k in KINDS}), len(KINDS))

    def test_a_changed_definition_is_a_new_tag(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            (root / "scripts").mkdir()
            shutil.copy(SCRIPT, root / "scripts" / "r36s-image.sh")
            shutil.copytree(REPO / "tools" / "build-image", root / "tools" / "build-image")
            before = tag("clean", root).stdout
            with open(root / "tools" / "build-image" / "clean.Dockerfile", "a") as f:
                f.write("RUN true\n")
            self.assertNotEqual(before, tag("clean", root).stdout)

    def test_an_unknown_kind_is_refused(self):
        r = tag("nope")
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("no image kind", r.stderr)

    def test_the_images_hold_what_the_ports_install(self):
        build = (REPO / "tools" / "build-image" / "build.Dockerfile").read_text()
        for pkg in ("pkg-config", "dpkg-dev", "file", "python3", "libsdl2-dev", "binutils", "ca-certificates", "xz-utils", "nodejs", "git"):
            self.assertIn(pkg, build, pkg)
        clean = (REPO / "tools" / "build-image" / "clean.Dockerfile").read_text()
        self.assertIn("libsdl2-2.0-0 python3", clean)
        self.assertNotIn("gcc", clean)


if __name__ == "__main__":
    unittest.main()
