"""Mirror check: the runtime's exact-alias donors equal the catalog's alias routes.

The catalog binds each alias to its donor's payload; the runtime keys the alias's season, wind and fern
treatment on the same donor (AcSceneryExactAliases::FindDonor). A drift would draw the donor's mesh
without its seasonal response, or the reverse.
"""
import re
import unittest
from pathlib import Path

from tools.world_art import cloud_scenery_catalog, temperate_tree_catalog, volcanic_pillar_catalog

ROOT = Path(__file__).resolve().parents[2]
HEADER = ROOT / 'ue/Plugins/AcBridge/Source/AcBridge/Private/Util/AcSceneryExactAliases.h'


def _runtime_donors():
    text = HEADER.read_text(encoding='ascii')
    return {int(alias, 16): int(donor, 16)
            for alias, donor in re.findall(r'case (0x[0-9A-Fa-f]{8}): return (0x[0-9A-Fa-f]{8});', text)}


def _catalog_donors():
    primary = temperate_tree_catalog.CORNER_FOLIAGE | temperate_tree_catalog.CORNER_CONIFERS
    by_asset = {}
    for setup, asset in primary.items():
        by_asset.setdefault(asset, []).append(setup)
    donors = {}
    for alias, asset in temperate_tree_catalog.EXACT_ALIASES.items():
        (donor,) = by_asset[asset]
        donors[alias] = donor
    for alias, size in volcanic_pillar_catalog.EXACT_ALIASES.items():
        donors[alias] = volcanic_pillar_catalog.SETUPS[size]
    for alias, setup in cloud_scenery_catalog.ALIASES.items():
        donors[alias] = int(setup, 16)
    return donors


class SceneryExactAliasMirrorTests(unittest.TestCase):
    def test_runtime_donors_mirror_the_catalog_routes(self):
        self.assertEqual(_runtime_donors(), _catalog_donors())


if __name__ == '__main__':
    unittest.main()
