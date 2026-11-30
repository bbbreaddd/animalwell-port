"""Run against the focused C++ test linked with game_renderer/handheld_profile.

Usage: python3 tests/test_handheld_profile.py TEST_BINARY PREPARED_CACHE
Requires a GLES display (for example, run the command through xvfb-run -a).
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

BINARY = os.environ.get("AW_PROFILE_TEST_BINARY")
CACHE = os.environ.get("AW_PROFILE_TEST_CACHE")

class ProfileTest(unittest.TestCase):
    def setUp(self):
        if not (BINARY and CACHE):
            self.skipTest("Provide the profile test binary and prepared cache")

    def run_probe(self, profile, *arguments):
        environment = os.environ.copy()
        # Keep unrelated diagnostic switches from changing the production path.
        for name in list(environment):
            if name.startswith("AW_"):
                environment.pop(name)
        if profile is not None:
            environment["AW_HANDHELD_PROFILE"] = profile
        return subprocess.run([str(BINARY), *arguments], env=environment,
                              capture_output=True, text=True)

    def test_parser_and_room_gates(self):
        for profile, expected in [(None, "canonical"), ("", "canonical"),
                                  ("canonical", "canonical"),
                                  ("handheld", "handheld")]:
            with self.subTest(profile=profile):
                result = self.run_probe(profile, "parser")
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(result.stdout.strip(), expected)

    def test_invalid_profile_rejected(self):
        for profile in ["readable", "HANDHELD", "handheld ", "0"]:
            with self.subTest(profile=profile):
                result = self.run_probe(profile, "parser")
                self.assertEqual(result.returncode, 1)
                self.assertIn("AW_HANDHELD_PROFILE must be canonical or handheld", result.stderr)

    def test_persist_graphics_quality(self):
        with tempfile.TemporaryDirectory() as directory:
            result = self.run_probe("handheld", "preferences", directory)
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_target_transitions(self):
        for profile in ["canonical", "handheld"]:
            with self.subTest(profile=profile):
                result = self.run_probe(profile, "renderer", str(CACHE))
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn("PASS target creation", result.stdout)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    BINARY, CACHE = map(lambda path: Path(path).resolve(), sys.argv[1:])
    unittest.main(argv=[sys.argv[0]])
