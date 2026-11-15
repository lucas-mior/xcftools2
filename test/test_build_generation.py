#!/usr/bin/env python3
"""Regression tests for xcftools2's shell-based source generation."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent.parent
GENERATORS = (
    "build.sh", "mkopti.pl", "mkenumsh.pl", "mkenumsc.pl", "mktablec.pl",
    "options.i",
)
OUTPUTS = (
    "src/enums.h", "src/enums.c", "src/table.c", "src/nlsini.c",
    "xcfinfo.oi", "xcfinfo.1i", "xcf2pnm.oi", "xcf2pnm.1i",
    "xcf2pnm.1il", "xcf2png.oi", "xcf2png.1i", "xcf2png.1il",
    "xcfview.oi", "xcfview.1i",
)


class GenerationTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="xcftools2-gen-test-")
        self.addCleanup(self.temporary.cleanup)
        self.project = Path(self.temporary.name)
        for name in GENERATORS:
            shutil.copy2(ROOT / name, self.project / name)
        for name in ("cbase", "gimp"):
            (self.project / name).symlink_to(ROOT / name, target_is_directory=True)

    def run_generate(self, **updates):
        env = os.environ.copy()
        for name in ("CC", "CPP", "CPPFLAGS", "CFLAGS", "LDFLAGS",
                     "ENABLE_NLS", "PRECOMPUTED_SCALETABLE", "LOCALEDIR"):
            env.pop(name, None)
        env.update(updates)
        return subprocess.run(
            ["sh", "build.sh", "generate"], cwd=self.project,
            env=env, capture_output=True, text=True,
        )

    def test_full_generation_and_idempotence(self):
        first = self.run_generate()
        self.assertEqual(first.returncode, 0, first.stderr)
        for name in OUTPUTS:
            self.assertTrue((self.project / name).is_file(), name)
        previous = {name: (self.project / name).stat().st_mtime_ns
                    for name in OUTPUTS}
        second = self.run_generate()
        self.assertEqual(second.returncode, 0, second.stderr)
        self.assertEqual(previous,
                         {name: (self.project / name).stat().st_mtime_ns
                          for name in OUTPUTS})

    def test_precomputed_tables_on_and_off(self):
        enabled = self.run_generate(PRECOMPUTED_SCALETABLE="1")
        self.assertEqual(enabled.returncode, 0, enabled.stderr)
        self.assertIn("const uint8_t scaletable[256][256]",
                      (self.project / "src/table.c").read_text())
        disabled = self.run_generate(PRECOMPUTED_SCALETABLE="0")
        self.assertEqual(disabled.returncode, 0, disabled.stderr)
        self.assertNotIn("const uint8_t scaletable[256][256]",
                         (self.project / "src/table.c").read_text())
        self.assertIn("const rgba graytable[256]",
                      (self.project / "src/table.c").read_text())

    def test_failure_keeps_prior_generated_sources(self):
        good = self.run_generate()
        self.assertEqual(good.returncode, 0, good.stderr)
        previous = {name: (self.project / name).read_bytes()
                    for name in OUTPUTS}
        marker = self.project / "unwanted-shell-execution"
        bad = self.run_generate(CPP=f"false; touch {marker}")
        self.assertNotEqual(bad.returncode, 0)
        self.assertFalse(marker.exists())
        for name, contents in previous.items():
            self.assertEqual((self.project / name).read_bytes(), contents)
        self.assertEqual(list(self.project.glob(".xcftools2-generate.*")), [])

    def test_custom_preprocessor_and_locale_path(self):
        result = self.run_generate(CPP="cc -E -x c", ENABLE_NLS="1",
                                   LOCALEDIR='/custom/"quoted"/locale')
        self.assertEqual(result.returncode, 0, result.stderr)
        source = (self.project / "src/nlsini.c").read_text()
        self.assertIn('/custom/\\"quoted\\"/locale', source)
        compiler = subprocess.run(
            ["cc", "-std=c11", "-D_DEFAULT_SOURCE=1", "-I", str(ROOT / "src"),
             "-fsyntax-only", "src/nlsini.c"],
            cwd=self.project, capture_output=True, text=True,
        )
        self.assertEqual(compiler.returncode, 0, compiler.stderr)


if __name__ == "__main__":
    unittest.main()
