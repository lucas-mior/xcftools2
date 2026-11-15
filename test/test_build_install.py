#!/usr/bin/env python3
"""Regression tests for install/uninstall/clean without Make or Autoconf."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent.parent
COMMANDS = ("xcfinfo", "xcf2pnm", "xcf2png", "xcfview")
FIXTURE = ROOT / "test/source/zlib.xcf.gz"


class InstallTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="xcf-install-test-")
        self.addCleanup(self.temporary.cleanup)
        self.base = Path(self.temporary.name)
        self.project = self.base / "source with spaces"
        self.project.mkdir()
        for file in ROOT.iterdir():
            if file.name.endswith((".pl", ".i", ".in", ".10")) \
                    or file.name == "exit.1i":
                shutil.copy2(file, self.project / file.name)
        shutil.copytree(ROOT / "src", self.project / "src")
        shutil.copy2(ROOT / "build.sh", self.project / "build.sh")
        for name in ("cbase", "gimp"):
            (self.project / name).symlink_to(ROOT / name, target_is_directory=True)
        for name in ("po", "manpo"):
            shutil.copytree(ROOT / name, self.project / name,
                            ignore=shutil.ignore_patterns("*.mo", "*.da.1"))
        self.stage = self.base / "stage with spaces"
        self.stage.mkdir()
        self.prefix = "/opt/example xcftools2"
        self.destination = self.stage / self.prefix.lstrip("/")

    def run_mode(self, mode, **overrides):
        env = os.environ.copy()
        for key in ("CC", "CPP", "CPPFLAGS", "CFLAGS", "LDFLAGS", "LIBS",
                    "ENABLE_NLS", "GENERATE_TRANSLATIONS", "LOCALEDIR",
                    "MSGFMT", "PREFIX", "DESTDIR", "PRECOMPUTED_SCALETABLE"):
            env.pop(key, None)
        env.update(CC="cc", PREFIX=self.prefix, DESTDIR=str(self.stage))
        env.update(overrides)
        return subprocess.run(["sh", "build.sh", mode], cwd=self.project,
                              env=env, capture_output=True, text=True,
                              timeout=120)

    def assert_success(self, result):
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)

    def test_staged_install_and_uninstall_preserve_unowned_files(self):
        self.assert_success(self.run_mode("install"))
        receipt = self.destination / "share/xcftools2/installed-files.sha256"
        self.assertEqual(len(receipt.read_text().splitlines()), 8)
        for command in COMMANDS:
            binary = self.destination / "bin" / command
            manual = self.destination / "share/man/man1" / f"{command}.1"
            self.assertTrue(os.access(binary, os.X_OK))
            self.assertTrue(manual.is_file())
            self.assertEqual(binary.read_bytes(),
                             (self.project / "bin" / command).read_bytes())
        info = subprocess.run([self.destination / "bin/xcfinfo", FIXTURE],
                              capture_output=True, text=True)
        self.assertEqual(info.returncode, 0, info.stderr)
        self.assertIn("Version 8", info.stdout)
        own = self.destination / "bin/unrelated-application"
        own.write_text("keep me")
        self.assert_success(self.run_mode("uninstall"))
        self.assertEqual(own.read_text(), "keep me")
        self.assertFalse(receipt.exists())
        for command in COMMANDS:
            self.assertFalse((self.destination / "bin" / command).exists())
            self.assertFalse((self.destination / "share/man/man1" /
                              f"{command}.1").exists())
        self.assert_success(self.run_mode("uninstall"))

    def test_install_does_not_overwrite_an_unowned_file(self):
        blocker = self.destination / "bin/xcf2png"
        blocker.parent.mkdir(parents=True)
        blocker.write_text("someone else's binary")
        result = self.run_mode("install")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Refusing to overwrite unowned file", result.stderr)
        self.assertEqual(blocker.read_text(), "someone else's binary")
        self.assertFalse((self.destination / "bin/xcfinfo").exists())
        self.assertFalse((self.destination / "share/xcftools2").exists())

    def test_changed_installed_file_blocks_uninstall_and_reinstall(self):
        self.assert_success(self.run_mode("install"))
        viewer = self.destination / "bin/xcfview"
        original = viewer.read_bytes()
        viewer.write_bytes(original + b"\n# changed externally\n")
        for mode in ("uninstall", "install"):
            result = self.run_mode(mode)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Installed file has changed", result.stderr)
            self.assertTrue((self.destination / "bin/xcfinfo").exists())
        viewer.write_bytes(original)
        self.assert_success(self.run_mode("uninstall"))

    def test_translations_and_reinstallation(self):
        msgfmt = self.base / "fake-msgfmt"
        msgfmt.write_text(
            "#!/usr/bin/env python3\n"
            "import pathlib, struct, sys\n"
            "assert sys.argv[1:3] == ['-c', '-o']\n"
            "pathlib.Path(sys.argv[3]).write_bytes(struct.pack('<7I', "
            "0x950412de, 0, 0, 28, 28, 0, 28))\n"
        )
        msgfmt.chmod(0o755)
        locale = f"{self.prefix}/share/custom locale"
        config = {"GENERATE_TRANSLATIONS": "1", "MSGFMT": str(msgfmt),
                  "LOCALEDIR": locale}
        self.assert_success(self.run_mode("install", **config))
        catalog = (self.destination /
                   "share/custom locale/da/LC_MESSAGES/xcftools.mo")
        self.assertTrue(catalog.is_file())
        for command in COMMANDS:
            self.assertTrue((self.destination / "share/man/da/man1" /
                             f"{command}.1").is_file())
        self.assert_success(self.run_mode("install", LOCALEDIR=locale))
        receipt = self.destination / "share/xcftools2/installed-files.sha256"
        self.assertEqual(len(receipt.read_text().splitlines()), 13)
        self.assert_success(self.run_mode("uninstall", LOCALEDIR=locale))
        self.assertFalse(catalog.exists())
        self.assertFalse(receipt.exists())

    def test_symlinked_destination_directory_is_rejected(self):
        outside = self.base / "unrelated directory"
        outside.mkdir()
        destination_bin = self.destination / "bin"
        destination_bin.parent.mkdir(parents=True)
        destination_bin.symlink_to(outside, target_is_directory=True)
        result = self.run_mode("install")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Refusing symlink in installation path", result.stderr)
        self.assertFalse((outside / "xcfinfo").exists())

    def test_clean_rejects_symlinked_bin_directory(self):
        outside = self.base / "another directory"
        outside.mkdir()
        victim = outside / "xcfinfo"
        victim.write_text("leave intact")
        (self.project / "bin").symlink_to(outside, target_is_directory=True)
        result = self.run_mode("clean")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Refusing to clean through symlinked bin", result.stderr)
        self.assertEqual(victim.read_text(), "leave intact")

    def test_clean_removes_only_generated_artifacts(self):
        self.assert_success(self.run_mode("docs"))
        self.assert_success(self.run_mode("build"))
        spare = self.project / "bin/user-file.txt"
        spare.write_text("do not touch")
        original = (self.project / "src/xcf2png.c").read_bytes()
        self.assert_success(self.run_mode("clean"))
        self.assert_success(self.run_mode("clean"))
        self.assertEqual(spare.read_text(), "do not touch")
        self.assertEqual((self.project / "src/xcf2png.c").read_bytes(),
                         original)
        for filename in ("src/config.h", "src/enums.h", "src/enums.c",
                         "src/table.c", "src/nlsini.c", "xcfinfo.oi",
                         "xcf2png.1"):
            self.assertFalse((self.project / filename).exists(), filename)
        for command in COMMANDS:
            self.assertFalse((self.project / "bin" / command).exists())
        self.assert_success(self.run_mode("build"))


if __name__ == "__main__":
    unittest.main()
