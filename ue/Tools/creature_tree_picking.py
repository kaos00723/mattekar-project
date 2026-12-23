"""Keep CPU triangles on the trees a server also spawns as creatures (#9344).

The cursor picks an object by its own triangles where the mesh keeps them. Without them a tree creature
answers by its collision, which is only the trunk, or, when the server makes it ethereal (a pet), by the
box around its whole crown. Run in the editor outside PIE to set the saved meshes.
"""
import unreal

# The Setups are those of the Deru, noir and secret-lair tree creatures (0x020002D9, 0x020002DA,
# 0x020003A1 and 0x02000F06).
CREATURE_TREES = frozenset((
    'temperate-weathered-ochre-fir', 'temperate-hanging-great-fir', 'temperate-perky-giant-fir',
    'temperate-perky-green-fir'))


def apply(mesh, asset):
    if asset in CREATURE_TREES:
        mesh.set_editor_property('allow_cpu_access', True)


if __name__ == '__main__':
    for name in sorted(CREATURE_TREES):
        path = f'/Game/Mattekar/Rendition/WorldArt/TemperateCorner/{name}/StaticMeshes/{name}'
        saved = unreal.load_asset(path)
        if saved is None:
            raise RuntimeError('Missing ' + path)
        apply(saved, name)
        if not unreal.EditorAssetLibrary.save_loaded_asset(saved, only_if_is_dirty=False):
            raise RuntimeError('Save failed: ' + path)
        unreal.log('CREATURE_TREE_PICKING PASS ' + path)
