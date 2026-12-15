"""tools/engine_pin.py: warn when engine/ lacks the engine-fork commit main needs (#8431).

Each test builds a throwaway checkout whose engine/ is a two-commit git repository.
"""

import pathlib
import subprocess
import sys
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools"))
import engine_pin  # noqa: E402

GIT = ["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", "-c", "commit.gpgsign=false"]


def _git(cwd, *args):
    return subprocess.run([*GIT, *args], cwd=cwd, check=True, capture_output=True,
                          text=True).stdout.strip()


class EnginePinTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.repo = pathlib.Path(self._tmp.name)
        self.engine = self.repo / "engine"
        self.engine.mkdir()
        _git(self.engine, "init", "-q")
        _git(self.engine, "commit", "-q", "--allow-empty", "-m", "old")
        self.old = _git(self.engine, "rev-parse", "HEAD")
        _git(self.engine, "commit", "-q", "--allow-empty", "-m", "pin")
        self.pin = _git(self.engine, "rev-parse", "HEAD")

    def tearDown(self):
        self._tmp.cleanup()

    def test_engine_at_or_past_the_pin_is_quiet(self):
        self.assertIsNone(engine_pin.engine_behind_message(self.repo, self.pin))
        self.assertIsNone(engine_pin.engine_behind_message(self.repo, self.old))

    def test_engine_behind_the_pin_warns(self):
        _git(self.engine, "checkout", "-q", self.old)
        message = engine_pin.engine_behind_message(self.repo, self.pin)
        self.assertIsNotNone(message)
        self.assertIn(self.pin[:12], message)

    def test_pin_missing_from_local_history_warns(self):
        self.assertIsNotNone(engine_pin.engine_behind_message(self.repo, "1" * 40))

    def test_engine_without_git_is_not_checked(self):
        with tempfile.TemporaryDirectory() as bare:
            (pathlib.Path(bare) / "engine").mkdir()
            self.assertIsNone(engine_pin.engine_behind_message(bare, self.pin))


if __name__ == "__main__":
    unittest.main()
