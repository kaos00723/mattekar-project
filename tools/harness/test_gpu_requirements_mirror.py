"""Mirror check (#8128): Setup and the game hold the same graphics floor.

Setup warns before install (wizard/SystemCheck.cs, GpuRequirements) and the game checks again before
the engine picks its RHI (MattekarGpuPreflight.h, MattekarGpuRequirements). Each side keeps its own
copy of the numbers; this parses both and compares them, so one cannot change without the other.
"""
from pathlib import Path
import re
import unittest

REPO = Path(__file__).resolve().parents[2]
SETUP = REPO / "wizard" / "SystemCheck.cs"
GAME = (REPO / "ue" / "Plugins" / "AcBridge" / "Source" / "MattekarSettingsBootstrap" / "Private"
        / "MattekarGpuPreflight.h")
SHARED = ("MinFeatureLevel", "MinShaderModel", "MinResourceBindingTier")


def _values(path: Path, declaration: str) -> dict[str, int]:
    pattern = re.compile(declaration + r"\s+(\w+)\s*=\s*(0[xX][0-9A-Fa-f]+|\d+)\s*;")
    return {name: int(value, 0) for name, value in pattern.findall(path.read_text(encoding="utf-8"))}


class GpuRequirementsMirrorTests(unittest.TestCase):
    def test_setup_and_game_share_the_graphics_floor(self):
        setup = _values(SETUP, r"public const uint")
        game = _values(GAME, r"inline constexpr uint32")
        for name in SHARED:
            with self.subTest(requirement=name):
                self.assertIn(name, setup)
                self.assertIn(name, game)
                self.assertEqual(setup[name], game[name])


if __name__ == "__main__":
    unittest.main()
