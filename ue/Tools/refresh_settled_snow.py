"""Re-run apply_settled_snow (terrain_splat_season) on every saved terrain master, outside PIE.

The terrain masters are the streamed splat and its regional copies: the materials that hard-reference
T_AcTerrainArrayDefault (the same set Mattekar.Seasons.TerrainCover.MastersCarrySettledSnow checks).
apply_settled_snow is idempotent: it refreshes the settled-snow and tracks HLSL and adds the tracks node
(#7941) where a master predates it, so an HLSL or graph change lands without rebuilding each region.
Saving in the editor re-authors each master's surface tier set (AcSurfaceTierSaveHook).
"""
import importlib
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from material_graph_edit import require_no_play_session

TERRAIN_ARRAY = '/Game/Mattekar/RuntimeContent/T_AcTerrainArrayDefault'


def terrain_masters():
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    options = unreal.AssetRegistryDependencyOptions(include_soft_package_references=False,
                                                    include_hard_package_references=True)
    masters = []
    for package in registry.get_referencers(TERRAIN_ARRAY, options) or []:
        for asset in registry.get_assets_by_package_name(package):
            if str(asset.asset_class_path.asset_name) == 'Material':
                masters.append(str(asset.package_name))
    return sorted(set(masters))


def refresh():
    require_no_play_session('Refreshing settled snow')
    season = importlib.reload(importlib.import_module('terrain_splat_season'))
    for path in terrain_masters():
        mat = unreal.load_asset(path)
        season.apply_settled_snow(mat)
        errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(mat)
        if errors:
            raise RuntimeError('Settled snow shader failed on ' + path + ': ' + str(errors))
        if not unreal.EditorAssetLibrary.save_loaded_asset(mat):
            raise RuntimeError('Cannot save ' + path)
        print('SETTLED_SNOW_SAVED', path)


if __name__ == '__main__':
    refresh()
