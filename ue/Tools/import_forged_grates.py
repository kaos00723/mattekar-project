"""Rebuild the forged grates from SourceArt with PIE stopped."""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rigid_world_art as art


def build():
    art.require_no_play_session('Importing forged iron')
    art.trees.build_specs()
    root = '/Game/Mattekar/Rendition/WorldArt/ForgedGrates'
    source = art.trees.SOURCE.with_name('ForgedGrates')
    maps = {}
    for name, binding in (('T_Forge', 'Forge'), ('T_Hammer', 'Hammer')):
        task = unreal.AssetImportTask()
        task.set_editor_property('filename', str(source / (name+'.png')))
        task.set_editor_property('destination_path', root)
        task.set_editor_property('automated', True)
        task.set_editor_property('replace_existing', True)
        task.set_editor_property('save', False)
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        texture = unreal.load_asset(root + '/' + name)
        texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_BC7)
        texture.set_editor_property('srgb', False)
        texture.set_editor_property('never_stream', False)
        texture.set_editor_property('address_x', unreal.TextureAddress.TA_WRAP)
        texture.set_editor_property('address_y', unreal.TextureAddress.TA_WRAP)
        if not unreal.EditorAssetLibrary.save_loaded_asset(texture, only_if_is_dirty=False):
            raise RuntimeError('Cannot save forged finish')
        maps[binding] = texture

    def bind(node, bindings):
        for binding, texture in maps.items():
            sample = node(unreal.MaterialExpressionTextureObject)
            art.quiet(sample, 'texture', texture)
            art.quiet(sample, 'sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
            bindings[binding] = sample
        return ''

    material = art.material(root, source / 'forged.hlsl', finish=bind)
    for asset in dict.fromkeys(art.trees.FORGED_GRATES.values()):
        art.install(asset, material, root, source)


if __name__ == '__main__':
    build()
