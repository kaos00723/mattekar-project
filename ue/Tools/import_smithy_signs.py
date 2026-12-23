"""Rebuild the two smithy signs from public SourceArt with PIE stopped."""
from hashlib import sha256
import json
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import authored_roof_weather as weather
import material_weather_intent
import rigid_world_art
from material_graph_edit import batch, clear_expressions, interpolated, quiet, require_no_play_session, surface_node
from surface_weather_graph import AC_DISSOLVE_DITHER_HLSL
from tools.world_art import temperate_tree_catalog as trees

ROOT = '/Game/Mattekar/Rendition/WorldArt/SmithySigns'
# The grain close up is the stone the mural slabs already ship.
STONE = '/Game/Mattekar/Rendition/WorldArt/MuralSlabs/T_FrameStone'
SOURCE = trees.SOURCE.with_name('SmithySigns')
# Sheet size in metres. The door's plaster wears away over the wall, the front slab has a hard edge.
SIGNS = {'smithy-front-sign': ((3.72, 4.058), False), 'smithy-door-hammer': ((4.5, 3.4667), True)}


def texture(name, *, colour):
    task = unreal.AssetImportTask()
    task.filename = str(SOURCE/name)
    task.destination_path = ROOT
    task.automated = True
    task.replace_existing = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    result = unreal.load_asset(f'{ROOT}/{Path(name).stem}')
    if not result:
        raise RuntimeError('Cannot import '+name)
    result.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_BC7)
    result.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    result.set_editor_property('srgb', colour)
    result.set_editor_property('address_x', unreal.TextureAddress.TA_CLAMP)
    result.set_editor_property('address_y', unreal.TextureAddress.TA_CLAMP)
    # Remove this pin when issue #9061 is fixed: after a cold start the streamer can
    # leave a picture at its smallest mips for as long as you stand there.
    result.set_editor_property('never_stream', True)
    if not unreal.EditorAssetLibrary.save_loaded_asset(result, only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+name)
    return result


def material(name, shader, paint, relief, metres, worn):
    path = f'{ROOT}/{name}'
    result = (unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else
              unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT, unreal.Material,
                                                                      unreal.MaterialFactoryNew()))
    editing = unreal.MaterialEditingLibrary
    prop = unreal.MaterialProperty
    sampler = unreal.MaterialSamplerType

    def node(cls, **settings):
        expression = editing.create_material_expression(result, cls)
        for key, value in settings.items():
            quiet(expression, key, value)
        return expression

    def picture(asset, kind):
        return node(unreal.MaterialExpressionTextureObject, texture=asset, sampler_type=kind)

    with batch(result):
        clear_expressions(result)
        quiet(result, 'tangent_space_normal', False)
        quiet(result, 'dithered_lod_transition', True)
        quiet(result, 'blend_mode', unreal.BlendMode.BLEND_MASKED if worn else unreal.BlendMode.BLEND_OPAQUE)
        bindings = dict(UV=node(unreal.MaterialExpressionTextureCoordinate),
                        P=interpolated(result, node(unreal.MaterialExpressionWorldPosition)),
                        NormalWS=node(unreal.MaterialExpressionVertexNormalWS),
                        Metres=node(unreal.MaterialExpressionConstant2Vector, r=metres[0], g=metres[1]),
                        Paint=picture(paint, sampler.SAMPLERTYPE_COLOR),
                        Relief=picture(relief, sampler.SAMPLERTYPE_LINEAR_COLOR),
                        Stone=picture(unreal.load_asset(STONE), sampler.SAMPLERTYPE_COLOR))
        channels = [('Colour', 3, prop.MP_BASE_COLOR), ('Normal', 3, prop.MP_NORMAL),
                    ('Roughness', 1, prop.MP_ROUGHNESS), ('Specular', 1, prop.MP_SPECULAR)]
        if worn:
            shader += 'float Coverage = Sheet.a;\n'  # what is left of the plaster over the wall
        surface = surface_node(result, shader, bindings,
                               [(key, width) for key, width, _ in channels]+[('Coverage', 1)]*worn)
        for key, _, channel in channels:
            if not editing.connect_material_property(surface[key], '', channel):
                raise RuntimeError('Cannot connect sign '+key)
        if worn:
            left = unreal.CustomInput()
            left.set_editor_property('input_name', 'Coverage')
            mask = node(unreal.MaterialExpressionCustom, inputs=[left], code=AC_DISSOLVE_DITHER_HLSL,
                        output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1)
            if not (editing.connect_material_expressions(surface['Coverage'], '', mask, 'Coverage')
                    and editing.connect_material_property(mask, '', prop.MP_OPACITY_MASK)):
                raise RuntimeError('Cannot connect the worn edge')
        weather.compose(result, weather.STONE, walls=True)  # the signs stay bare in snow
    material_weather_intent.require(result, path)
    errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(result)
    if errors or not unreal.EditorAssetLibrary.save_loaded_asset(result, only_if_is_dirty=False):
        raise RuntimeError(f'Cannot save {name}: {errors}')
    return result


def build():
    require_no_play_session('Importing SmithySigns')
    for asset, (metres, worn) in SIGNS.items():
        surface = json.loads((SOURCE/(asset+'.provenance.json')).read_bytes())['surface']
        for part in ('shader', 'paint', 'relief'):
            if sha256((SOURCE/surface[part]).read_bytes()).hexdigest() != surface[part+'_sha256']:
                raise ValueError(f'{asset} {part} does not match provenance')
        finish = material('M_'+asset.replace('-', '_'), (SOURCE/surface['shader']).read_text(encoding='ascii'),
                          texture(surface['paint'], colour=True), texture(surface['relief'], colour=False), metres, worn)
        rigid_world_art.install(asset, finish, ROOT, SOURCE)


if __name__ == '__main__':
    build()
