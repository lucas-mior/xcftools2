#!/usr/bin/env python3
"""Regression checks for the completed shell-build migration."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parent.parent
REMOVED_BUILD_FILES = (
    "Makefile.in",
    "config.guess",
    "config.hin",
    "config.rpath",
    "config.sub",
    "configure",
    "configure.ac",
    "dist-generated",
    "install-sh",
    "test/Makefile",
    "po/.cvsignore",
    "manpo/.cvsignore",
)


class FinalMigrationTests(unittest.TestCase):
    def test_legacy_build_files_are_gone(self):
        for name in REMOVED_BUILD_FILES:
            with self.subTest(path=name):
                self.assertFalse((ROOT / name).exists())

    def test_rpm_uses_shell_build_and_owns_its_files(self):
        spec = (ROOT / "xcftools.spec").read_text()
        self.assertIn("./build.sh build", spec)
        self.assertIn("./build.sh install", spec)
        self.assertNotIn("%patch0", spec)
        self.assertNotIn("./configure", spec)
        self.assertNotIn("make install", spec)
        self.assertIn("installed-files.sha256", spec)
        self.assertIn("%{_bindir}/xcfview", spec)
        self.assertIn("%{_datadir}/locale/da/LC_MESSAGES/xcftools.mo", spec)

    def test_user_documentation_uses_new_build_interface(self):
        readme = (ROOT / "README.md").read_text()
        translations = (ROOT / "TRANSLATION").read_text()
        for mode in ("build", "test", "install", "uninstall", "clean"):
            self.assertIn(f"./build.sh {mode}", readme)
        self.assertIn("./build.sh translations", translations)
        self.assertNotIn("./configure", readme)
        self.assertNotIn("make install", readme)


if __name__ == "__main__":
    unittest.main()
