"""Generate Winter wood LODs from authored trees, in the editor outside PIE.

Run py <repo>/ue/Tools/build_winter_trees.py after changing tree geometry.
Pass one or more exact asset names to rebuild just those trees. Keep the
source slots and pivots so surface response and wind follow the same branches.
"""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import seasonal_vegetation_material as seasonal

WETLAND = (
    'forked-water-tree', 'temperate-compact-yellow-wetland', 'temperate-low-green-wetland',
    'temperate-short-green-wetland', 'temperate-swamp-large-green-tree', 'temperate-swamp-yellow-tree')


def build(name):
    family = 'TemperateBroadleaf' if name == 'temperate-wind-broadleaf' else 'TemperateCorner'
    source = unreal.load_asset(f'/Game/Mattekar/Rendition/WorldArt/{family}/{name}/StaticMeshes/{name}')
    if not isinstance(source, unreal.StaticMesh):
        raise RuntimeError('Missing source tree ' + name)
    # Start before the leaf-card LODs. The marsh crowns have enough wood
    # for a full scaffold at level two, the twins need their first forks.
    level = 0
    if name in WETLAND and name != 'forked-water-tree':
        level = 2
    elif name in seasonal.UV_LEAF_BROADLEAF or name in ('temperate-wind-broadleaf', 'forked-water-tree'):
        level = 1
    radius_cm = 2.5 if '-twin-' in name else 0.85
    bare = unreal.AcHoltburgPreviewLibrary.build_bare_tree(
        source, level, name in seasonal.UV_LEAF_BROADLEAF, name in WETLAND, radius_cm)
    if not bare:
        raise RuntimeError('No wood for ' + name)
    counts = [bare.get_num_triangles(i) for i in range(bare.get_num_lods())]
    if not counts or min(counts) <= 0 or max(counts) >= source.get_num_triangles(0):
        raise RuntimeError(f'Check Winter LODs for {name}: {counts}')
    if not unreal.EditorAssetLibrary.save_loaded_asset(bare, only_if_is_dirty=False):
        raise RuntimeError('Save failed for ' + name)
    unreal.log(f'WINTER_TREE {name} {source.get_num_triangles(0)} -> {counts}')


def main():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world() is not None:
        raise RuntimeError('Stop PIE before rebuilding trees')
    names = seasonal.VERTEX_LEAF_BROADLEAF + seasonal.UV_LEAF_BROADLEAF + WETLAND
    for name in sys.argv[1:] or names:
        if name not in names:
            raise ValueError('Unknown tree ' + name)
        build(name)


if __name__ == '__main__':
    main()
