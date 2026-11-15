#!/usr/bin/env python3
"""Integration tests for the Make-free build.sh test mode."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent.parent
NETPBM_TOOLS = ("pngtopnm", "pnmdepth", "pgmtoppm")


class TestModeTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(
            prefix="xcftools2-test-mode-"
        )
        self.addCleanup(self.temporary.cleanup)
        self.project = Path(self.temporary.name) / "project with spaces"
        shutil.copytree(
            ROOT,
            self.project,
            ignore=shutil.ignore_patterns(
                ".cache", "bin", "__pycache__", "*.pyc",
                ".xcftools2-*", "*.tmp.*",
            ),
        )

    def run_test(self, **updates):
        environment = os.environ.copy()
        for name in (
            "CC", "CPP", "CPPFLAGS", "CFLAGS", "LDFLAGS", "LIBS",
            "ENABLE_NLS", "PRECOMPUTED_SCALETABLE", "PYTHON",
            "XCFTOOLS_TEST_BUILD", "XCFTOOLS_LEGACY_TESTS",
        ):
            environment.pop(name, None)
        environment.update(
            CC="cc", XCFTOOLS_TEST_BUILD="0", XCFTOOLS_LEGACY_TESTS="auto"
        )
        environment.update(updates)
        return subprocess.run(
            ["sh", "build.sh", "test"],
            cwd=self.project,
            env=environment,
            capture_output=True,
            text=True,
            timeout=100,
        )

    def test_suite_runs_without_make_and_leaves_fixtures_untouched(self):
        original = (self.project / "test/source/zlib.xcf.gz").read_bytes()
        result = self.run_test()
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn("PASS valid_zlib", result.stdout)
        self.assertIn("PASS valid_group_path", result.stdout)
        self.assertIn("All enabled test suites passed", result.stdout)
        self.assertIn("tests PASSED", result.stdout)
        self.assertNotIn("make: ", result.stderr)
        self.assertEqual(
            (self.project / "test/source/zlib.xcf.gz").read_bytes(), original
        )
        self.assertFalse((self.project / "test/stdout.txt").exists())
        self.assertFalse((self.project / "test/enoent.c").exists())

    def test_invalid_policy_fails_before_compilation(self):
        result = self.run_test(XCFTOOLS_LEGACY_TESTS="invalid")
        self.assertEqual(result.returncode, 2)
        self.assertIn("must be auto, require, or skip", result.stderr)
        self.assertFalse((self.project / "bin").exists())

    def test_missing_netpbm_can_be_required(self):
        missing = [tool for tool in NETPBM_TOOLS if not shutil.which(tool)]
        if not missing:
            self.skipTest("Netpbm is available")
        result = self.run_test(XCFTOOLS_LEGACY_TESTS="require")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Missing Netpbm test prerequisites", result.stderr)
        for name in missing:
            self.assertIn(name, result.stderr)


if __name__ == "__main__":
    unittest.main()
