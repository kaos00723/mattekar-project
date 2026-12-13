"""Add or refresh the winter vegetation response on the saved tree and bush masters (ADR 0062, #7915).

Run in a running editor outside PIE (the save hook then refreshes each master's surface tier set):
    py <repo>/ue/Tools/apply_winter_vegetation.py
It patches the saved graphs in place, so everything else in them is unchanged; a full re-import through each
master's importer adds the same response.
"""
import importlib
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import seasonal_vegetation_material as winter
import temperate_broadleaf_material

# The editor keeps imported modules: pick up an edited response on a re-run.
winter = importlib.reload(winter)
temperate_broadleaf_material = importlib.reload(temperate_broadleaf_material)

ROOT = '/Game/Mattekar/Rendition/WorldArt/'
MASTERS = (
    ('TemperateCorner/M_PerkyTieredFir', 'temperate-perky-tiered-fir'),
    ('TemperateCorner/M_PerkyGreenFir', 'temperate-perky-green-fir'),
    ('TemperateCorner/M_PerkySapling', 'temperate-perky-sapling'),
    ('TemperateCorner/M_PerkyLargeSapling', 'temperate-perky-large-sapling'),
    ('TemperateCorner/M_PerkyBlueFir', 'temperate-perky-blue-fir'),
    ('TemperateCorner/M_WeatheredOchreFir', 'temperate-weathered-ochre-fir'),
    ('TemperateCorner/M_HangingGreatFir', 'temperate-hanging-great-fir'),
    ('TemperateCorner/M_PerkyTallFir', 'temperate-perky-tall-fir'),
    ('TemperateCorner/M_PerkyGiantFir', 'temperate-perky-giant-fir'),
    ('TemperateCorner/M_BentEvergreenLeaves', 'temperate-bent-evergreen-leaves'),
    ('TemperateBroadleaf/M_TemperateBroadleaf', 'temperate-wind-broadleaf'),
    ('TemperateCorner/M_WoodlandBroadleafTree', 'temperate-woodland-broadleaf-tree'),
    ('TemperateCorner/M_OpenBroadleafTree', 'temperate-open-broadleaf-tree'),
    ('TemperateCorner/M_WideBroadleafTree', 'temperate-wide-broadleaf-tree'),
    ('TemperateCorner/M_RoundBroadleafTree', 'temperate-round-broadleaf-tree'),
    ('TemperateCorner/M_ColumnarBroadleafTree', 'temperate-columnar-broadleaf-tree'),
    ('TemperateCorner/M_AcademyUprightBroadleafTree', 'academy-upright-broadleaf-tree'),
    ('TemperateCorner/M_temperate_twin_trunk_broadleaf', 'temperate-twin-trunk-broadleaf'),
    ('TemperateCorner/M_temperate_small_twin_broadleaf', 'temperate-small-twin-broadleaf'),
    ('TemperateCorner/M_temperate_forked_weeping_tree', 'temperate-forked-weeping-tree'),
    ('TemperateCorner/M_temperate_green_birch', 'temperate-green-birch'),
    ('TemperateCorner/M_temperate_autumn_birch', 'temperate-autumn-birch'),
    ('TemperateCorner/M_SwampYellowLeaves', 'temperate-wetland-leaves'),
    ('TemperateCorner/M_temperate_low_bush', 'temperate-low-bush'),
    ('TemperateCorner/M_temperate_violet_bush', 'temperate-violet-bush'),
    ('TemperateCorner/M_temperate_gold_bush', 'temperate-gold-bush'),
    ('TemperateCorner/M_YaraqAppleTree', 'yaraq-apple-tree'),
    ('ForestTallFern/M_ForestTallFern', 'forest-tall-fern'),
)


def main():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world() is not None:
        raise RuntimeError('Stop PIE before editing tree masters')
    mel = unreal.MaterialEditingLibrary
    for path, asset in MASTERS:
        material = unreal.load_asset(ROOT + path)
        if not isinstance(material, unreal.Material):
            raise RuntimeError('Missing tree master ' + path)
        if asset == 'temperate-wind-broadleaf':
            temperate_broadleaf_material.apply(material)
        winter.apply(material, asset)
        mel.recompile_material(material)
        if not unreal.EditorAssetLibrary.save_loaded_asset(material, only_if_is_dirty=False):
            raise RuntimeError('Save failed: ' + path)
        unreal.log('WINTER_VEGETATION PASS ' + material.get_path_name())


main()
