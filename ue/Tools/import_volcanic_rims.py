"""Import the broken basalt rims, spurs and cones from public SourceArt with PIE stopped."""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rigid_world_art as art


ROOT = '/Game/Mattekar/Rendition/WorldArt/VolcanicRims'


def tile(source, name, filename):
    task = unreal.AssetImportTask()
    for key, value in dict(filename=str(source/filename), destination_path=ROOT, destination_name=name,
                           automated=True, replace_existing=True, save=False,
                           factory=unreal.TextureFactory()).items():
        task.set_editor_property(key, value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = unreal.load_asset(ROOT+'/'+name)
    # Value, two slopes and the glassy mask share one linear mip chain.
    for key, value in dict(srgb=False, compression_settings=unreal.TextureCompressionSettings.TC_BC7,
                           compression_no_alpha=False, mip_gen_settings=unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE,
                           never_stream=False, address_x=unreal.TextureAddress.TA_WRAP,
                           address_y=unreal.TextureAddress.TA_WRAP).items():
        texture.set_editor_property(key, value)
    if not unreal.EditorAssetLibrary.save_loaded_asset(texture, only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+name)
    return texture


def material(source):
    tiles = {binding: tile(source, 'T_Basalt'+name.title(), f'basalt-{name}.png')
             for binding, name in dict(Wall='wall', Top='top', Flake='horn', Mottle='mottle').items()}

    def bind(node, bindings):
        for binding, texture in tiles.items():
            sample = node(unreal.MaterialExpressionTextureObject)
            art.quiet(sample, 'texture', texture)
            art.quiet(sample, 'sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
            bindings[binding] = sample
        # The projection weights follow the placed piece, not the world.
        bindings['ModelNormal'] = art.interpolated(unreal.load_asset(ROOT+'/M_VolcanicRims'),
                                                   node(unreal.MaterialExpressionPreSkinnedNormal))
        bindings['View'] = node(unreal.MaterialExpressionCameraVectorWS)
        return ''

    return art.material(ROOT, source/'basalt.hlsl', finish=bind, specular=True)


def build(assets=None):
    art.require_no_play_session('Importing basalt rims')
    art.trees.build_specs()
    source = art.trees.SOURCE.with_name('VolcanicRims')
    finish = material(source)
    for asset in assets or dict.fromkeys(art.trees.VOLCANIC_RIMS.values()):
        art.install(asset, finish, ROOT, source)


if __name__ == '__main__':
    build()
