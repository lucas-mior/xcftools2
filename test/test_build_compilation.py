#!/usr/bin/env python3
"""Regression tests for direct build.sh compilation and local viewer use."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent.parent
FIXTURE = ROOT / "test/source/zlib.xcf.gz"
REFERENCE_PNG = ROOT / "test/answer/zlib.png"


class CompilationTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="xcftools2-build-test-")
        self.addCleanup(self.temporary.cleanup)
        self.project = Path(self.temporary.name) / "project with spaces"
        self.project.mkdir()
        shutil.copytree(ROOT / "tools", self.project / "tools")
        shutil.copytree(ROOT / "man", self.project / "man",
                        ignore=shutil.ignore_patterns("*.1", "xcf*.1i",
                                                      "*.1il"))
        shutil.copytree(ROOT / "src", self.project / "src")
        shutil.copy2(ROOT / "build.sh", self.project / "build.sh")
        for directory in ("cbase", "gimp"):
            (self.project / directory).symlink_to(ROOT / directory,
                                                   target_is_directory=True)

    def build(self, mode, **updates):
        environment = os.environ.copy()
        for key in ("CC", "CPP", "CPPFLAGS", "CFLAGS", "LDFLAGS", "LIBS",
                    "ENABLE_NLS", "PRECOMPUTED_SCALETABLE", "PKG_CONFIG"):
            environment.pop(key, None)
        environment.update(updates)
        return subprocess.run(["sh", "build.sh", mode], cwd=self.project,
                              env=environment, capture_output=True, text=True,
                              timeout=120)

    def test_fresh_build_and_local_viewer(self):
        built = self.build("debug", CC="cc")
        self.assertEqual(built.returncode, 0, built.stderr)
        for name in ("xcfinfo", "xcf2pnm", "xcf2png", "xcfview"):
            binary = self.project / "bin" / name
            self.assertTrue(binary.is_file(), name)
            self.assertTrue(os.access(binary, os.X_OK), name)

        info = subprocess.run([self.project / "bin/xcfinfo", FIXTURE],
                              capture_output=True, text=True)
        self.assertEqual(info.returncode, 0, info.stderr)
        self.assertIn("Version 8", info.stdout)

        output = Path(self.temporary.name) / "out.png"
        png = subprocess.run([self.project / "bin/xcf2png", "-o", output,
                              FIXTURE], capture_output=True, text=True)
        self.assertEqual(png.returncode, 0, png.stderr)
        self.assertEqual(output.read_bytes(), REFERENCE_PNG.read_bytes())

        pnm_file = Path(self.temporary.name) / "out.pnm"
        pnm = subprocess.run([self.project / "bin/xcf2pnm", "-o", pnm_file,
                              FIXTURE], capture_output=True, text=True)
        self.assertEqual(pnm.returncode, 0, pnm.stderr)
        self.assertTrue(pnm_file.read_bytes().startswith(b"P6"))

        mailcap = Path(self.temporary.name) / "viewer.mailcap"
        mailcap.write_text("image/png; test -s %s\n")
        viewer_env = os.environ.copy()
        viewer_env["MAILCAPS"] = str(mailcap)
        viewer_env["PATH"] = "/usr/bin:/bin"
        viewer = subprocess.run([self.project / "bin/xcfview", FIXTURE],
                                cwd=self.temporary.name, env=viewer_env,
                                capture_output=True, text=True, timeout=20)
        self.assertEqual(viewer.returncode, 0, viewer.stderr)

    def test_other_modes_and_precomputed_scaling(self):
        for mode in ("fast_feedback", "debug-fast", "build"):
            result = self.build(mode, CC="cc",
                                PRECOMPUTED_SCALETABLE="1")
            self.assertEqual(result.returncode, 0, f"{mode}: {result.stderr}")
        self.assertTrue((self.project / "bin/xcf2png").is_file())
        self.assertIn("const uint8_t scaletable[256][256]",
                      (self.project / "src/table.c").read_text())
        output = Path(self.temporary.name) / "precomputed.png"
        png = subprocess.run([self.project / "bin/xcf2png", "-o", output,
                              FIXTURE], capture_output=True, text=True)
        self.assertEqual(png.returncode, 0, png.stderr)
        self.assertEqual(output.read_bytes(), REFERENCE_PNG.read_bytes())

    def test_failed_compile_keeps_previous_binary(self):
        first = self.build("debug", CC="cc")
        self.assertEqual(first.returncode, 0, first.stderr)
        binary = self.project / "bin/xcfinfo"
        previous = binary.read_bytes()
        wrapper = Path(self.temporary.name) / "compiler"
        wrapper.write_text(
            "#!/bin/sh\n"
            "for argument do\n"
            "    if [ \"$argument\" = src/xcfinfo.c ]; then\n"
            "        echo 'Intentional compiler failure' >&2\n"
            "        exit 7\n"
            "    fi\n"
            "done\n"
            "exec cc \"$@\"\n"
        )
        wrapper.chmod(0o755)
        failed = self.build("debug", CC=str(wrapper))
        self.assertNotEqual(failed.returncode, 0)
        self.assertIn("Intentional compiler failure", failed.stderr)
        self.assertEqual(binary.read_bytes(), previous)
        self.assertFalse(list((self.project / "bin").glob(".xcfinfo.*")))

    def test_missing_dependencies_fail_clearly(self):
        result = self.build("build", CC="cc", PKG_CONFIG="false")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Missing libpng or zlib", result.stderr)
        self.assertFalse((self.project / "bin/xcfinfo").exists())


if __name__ == "__main__":
    unittest.main()
