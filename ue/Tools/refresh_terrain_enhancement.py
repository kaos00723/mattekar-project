"""Apply or refresh the #8996 terrain enhancement on every saved terrain master, outside PIE.

Mirrors refresh_settled_snow.py: patches M_AcTerrainSplat and every regional copy of it
(the materials hard-referencing T_AcTerrainArrayDefault), verifies shader maps on each master
and its material instance variants, and saves so AcSurfaceTierSaveHook updates tier sets.
"""
import importlib
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from material_graph_edit import require_no_play_session
from refresh_settled_snow import terrain_masters


def variant_instances(master_package):
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    options = unreal.AssetRegistryDependencyOptions(
        include_soft_package_references=False,
        include_hard_package_references=True,
    )
    instances = []
    for package in sorted(set(registry.get_referencers(master_package, options) or [])):
        for asset in registry.get_assets_by_package_name(package):
            if str(asset.asset_class_path.asset_name) == "MaterialInstanceConstant":
                loaded = unreal.load_asset(str(asset.package_name))
                if loaded is not None:
                    instances.append(loaded)
    return instances


def refresh():
    require_no_play_session("Refreshing terrain enhancement")
    for mod in ("terrain_splat_inputs", "terrain_splat_enhancement"):
        if mod in sys.modules:
            importlib.reload(sys.modules[mod])
    import terrain_splat_enhancement

    for path in terrain_masters():
        mat = unreal.load_asset(path)
        if mat is None:
            raise RuntimeError("Cannot load terrain master: " + path)
        patched = terrain_splat_enhancement.patch_existing_master(mat)
        errors = list(unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(mat) or [])
        if errors:
            raise RuntimeError("Terrain enhancement shader failed on " + path + ": " + str(errors))
        variants = variant_instances(path)
        for variant in variants:
            v_errors = list(unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(variant) or [])
            if v_errors:
                raise RuntimeError(
                    f"Terrain enhancement variant failed on {variant.get_path_name()}: {v_errors}")
        if not unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False):
            raise RuntimeError("Cannot save " + path)
        print(f"TERRAIN_ENHANCEMENT_SAVED {path} patched={patched} variants_verified={len(variants)}")


if __name__ == "__main__":
    refresh()
