#!/usr/bin/env python3
"""Regression coverage for manual pages and optional localizations."""

import gettext
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent.parent
COMMANDS = ("xcfinfo", "xcf2pnm", "xcf2png", "xcfview")


class ManualGenerationTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="xcftools2-docs-test-")
        self.addCleanup(self.temporary.cleanup)
        self.project = Path(self.temporary.name) / "project with spaces"
        self.project.mkdir()
        for filename in (
            "build.sh", "tools/mancombine.pl", "tools/mkopti.pl",
            "tools/mkenumsh.pl", "tools/mkenumsc.pl", "tools/mktablec.pl",
            "src/options.i", "man/exit.1i",
        ):
            (self.project / filename).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / filename, self.project / filename)
        for command in COMMANDS:
            source = Path("man") / f"{command}.10"
            shutil.copy2(ROOT / source, self.project / source)
        for dirname in ("cbase", "gimp"):
            (self.project / dirname).symlink_to(ROOT / dirname,
                                                target_is_directory=True)
        for dirname in ("po", "manpo"):
            shutil.copytree(ROOT / dirname, self.project / dirname,
                            ignore=shutil.ignore_patterns("*.mo", "*.da.1"))

    def run_mode(self, mode, **overrides):
        env = os.environ.copy()
        for name in (
            "CC", "CPP", "CPPFLAGS", "CFLAGS", "LDFLAGS", "PERL",
            "ENABLE_NLS", "GENERATE_TRANSLATIONS", "MSGFMT", "LOCALEDIR",
        ):
            env.pop(name, None)
        env.update(overrides)
        return subprocess.run(["sh", "build.sh", mode], cwd=self.project,
                              env=env, text=True, capture_output=True,
                              timeout=100)

    def test_english_manuals_match_legacy_generator(self):
        result = self.run_mode("docs")
        self.assertEqual(result.returncode, 0, result.stderr)
        for command in COMMANDS:
            manual = self.project / "man" / f"{command}.1"
            self.assertTrue(manual.is_file(), command)
            self.assertIn(f".TH {command} 1", manual.read_text())
            self.assertNotIn("\n.so ", manual.read_text())
            legacy = subprocess.run(
                ["perl", "../tools/mancombine.pl", f"{command}.10"],
                cwd=self.project / "man", capture_output=True, check=True,
            )
            self.assertEqual(manual.read_bytes(), legacy.stdout)
        self.assertFalse((self.project / "po/da.mo").exists())

        previous = {command:
                    (self.project / "man" / f"{command}.1").stat().st_mtime_ns
                    for command in COMMANDS}
        repeated = self.run_mode("docs")
        self.assertEqual(repeated.returncode, 0, repeated.stderr)
        self.assertEqual(previous, {
            command: (self.project / "man" / f"{command}.1").stat().st_mtime_ns
            for command in COMMANDS
        })

    def test_failed_manpage_generation_preserves_prior_output(self):
        original = self.run_mode("docs")
        self.assertEqual(original.returncode, 0, original.stderr)
        before = {command:
                  (self.project / "man" / f"{command}.1").read_bytes()
                  for command in COMMANDS}
        with (self.project / "man/xcf2png.10").open("a") as stream:
            stream.write("\n.so missing-manual-file.1i\n")
        failed = self.run_mode("docs")
        self.assertNotEqual(failed.returncode, 0)
        self.assertIn("missing-manual-file", failed.stderr)
        for command in COMMANDS:
            self.assertEqual((self.project / "man" / f"{command}.1").read_bytes(),
                             before[command])
        self.assertEqual(list(self.project.glob(".xcftools2-docs.*")), [])

    def test_missing_msgfmt_reports_error_without_touching_manuals(self):
        original = self.run_mode("docs")
        self.assertEqual(original.returncode, 0, original.stderr)
        previous = {command:
                    (self.project / "man" / f"{command}.1").read_bytes()
                    for command in COMMANDS}
        result = self.run_mode("translations", MSGFMT="not-installed-msgfmt")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("require msgfmt", result.stderr)
        self.assertFalse((self.project / "po/da.mo").exists())
        for command in COMMANDS:
            self.assertEqual((self.project / "man" / f"{command}.1").read_bytes(),
                             previous[command])

    def test_danish_manpages_and_catalog(self):
        # Use a local compiler stub when GNU gettext isn't installed. It
        # checks the expected invocation and creates a valid empty MO file;
        # the actual Danish manual translations use the existing Perl tool.
        msgfmt = Path(self.temporary.name) / "mock msgfmt"
        msgfmt.write_text(
            "#!/usr/bin/env python3\n"
            "import pathlib, struct, sys\n"
            "assert len(sys.argv) == 5 and sys.argv[1:3] == ['-c', '-o']\n"
            "assert pathlib.Path(sys.argv[4]).name == 'da.po'\n"
            "pathlib.Path(sys.argv[3]).write_bytes(struct.pack('<7I', "
            "0x950412de, 0, 0, 28, 28, 0, 28))\n"
        )
        msgfmt.chmod(0o755)
        result = self.run_mode("translations", MSGFMT=str(msgfmt))
        self.assertEqual(result.returncode, 0, result.stderr)
        with (self.project / "po/da.mo").open("rb") as stream:
            gettext.GNUTranslations(stream)
        translated = 0
        for command in COMMANDS:
            english = (self.project / "man" / f"{command}.1").read_bytes()
            danish = (self.project / "manpo" / f"{command}.da.1").read_bytes()
            self.assertIn(b".TH ", danish)
            self.assertTrue(danish)
            if english != danish:
                translated += 1
        self.assertEqual(translated, len(COMMANDS))
        snapshot = {(self.project / "manpo" / f"{command}.da.1"):
                    (self.project / "manpo" / f"{command}.da.1").stat().st_mtime_ns
                    for command in COMMANDS}
        result = self.run_mode("translations", MSGFMT=str(msgfmt))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(snapshot, {path: path.stat().st_mtime_ns
                                    for path in snapshot})


if __name__ == "__main__":
    unittest.main()
