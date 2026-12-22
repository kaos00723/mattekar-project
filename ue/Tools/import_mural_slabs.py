"""Rebuild the framed stone paintings from public SourceArt with PIE stopped."""
import json
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import authored_roof_weather as weather
import material_weather_intent
from material_graph_edit import (batch, clear_expressions, interpolated, mesh_position, quiet,
                                 require_no_play_session, surface_node)
import rigid_world_art
from tools.world_art import temperate_tree_catalog as trees

ROOT = '/Game/Mattekar/Rendition/WorldArt/MuralSlabs'
MASTER = 'M_MuralSlab'
SOURCE = trees.SOURCE.with_name('MuralSlabs')
PICTURES = ('Paint', 'Relief')
# How far each picture's frame is cleaned from dim stone to cream.
CLEAN_FRAMES = {'Hammer': 1.}


def texture(name, *, colour, wrap):
    task = unreal.AssetImportTask()
    task.filename = str(SOURCE/(name+'.png'))
    task.destination_path = ROOT
    task.automated = True
    task.replace_existing = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    result = unreal.load_asset(f'{ROOT}/{name}')
    if not result:
        raise RuntimeError('Cannot import '+name)
    result.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_BC7)
    result.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    result.set_editor_property('srgb', colour)
    address = unreal.TextureAddress.TA_WRAP if wrap else unreal.TextureAddress.TA_CLAMP
    result.set_editor_property('address_x', address)
    result.set_editor_property('address_y', address)
    # Remove this pin when issue #9061 is fixed: after a cold start the streamer can
    # leave a picture at its smallest mips for as long as you stand there.
    result.set_editor_property('never_stream', True)
    if not unreal.EditorAssetLibrary.save_loaded_asset(result, only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+name)
    return result


def create(name, kind, factory):
    path = f'{ROOT}/{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return unreal.load_asset(path)
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT, kind, factory)


def master(textures):
    """`textures` holds the first picture's maps, as the defaults of the two parameters."""
    result = create(MASTER, unreal.Material, unreal.MaterialFactoryNew())
    editing = unreal.MaterialEditingLibrary
    prop = unreal.MaterialProperty
    sampler = unreal.MaterialSamplerType

    def node(cls, **settings):
        expression = editing.create_material_expression(result, cls)
        for key, value in settings.items():
            quiet(expression, key, value)
        return expression

    with batch(result):
        clear_expressions(result)
        quiet(result, 'tangent_space_normal', False)
        quiet(result, 'used_with_instanced_static_meshes', True)
        quiet(result, 'dithered_lod_transition', True)
        pigment = node(unreal.MaterialExpressionVertexColor)
        position = node(unreal.MaterialExpressionWorldPosition)
        bindings = dict(UV=node(unreal.MaterialExpressionTextureCoordinate), Color=pigment, Kind=(pigment, 'A'),
                        P=interpolated(result, position), Model=interpolated(result, mesh_position(result, position)),
                        NormalWS=node(unreal.MaterialExpressionVertexNormalWS),
                        Paint=node(unreal.MaterialExpressionTextureObjectParameter, parameter_name='Paint',
                                   texture=textures['Paint'], sampler_type=sampler.SAMPLERTYPE_COLOR),
                        Relief=node(unreal.MaterialExpressionTextureObjectParameter, parameter_name='Relief',
                                    texture=textures['Relief'], sampler_type=sampler.SAMPLERTYPE_LINEAR_COLOR),
                        Stone=node(unreal.MaterialExpressionTextureObject, texture=textures['Stone'],
                                   sampler_type=sampler.SAMPLERTYPE_COLOR),
                        Clean=node(unreal.MaterialExpressionScalarParameter, parameter_name='Clean', default_value=0.))
        surface = surface_node(result, (SOURCE/'slab.hlsl').read_text(encoding='ascii'), bindings,
                               [('Colour', 3), ('Normal', 3), ('Roughness', 1), ('Specular', 1)])
        for name, channel in (('Colour', prop.MP_BASE_COLOR), ('Normal', prop.MP_NORMAL),
                              ('Roughness', prop.MP_ROUGHNESS), ('Specular', prop.MP_SPECULAR)):
            if not editing.connect_material_property(surface[name], '', channel):
                raise RuntimeError('Cannot connect slab '+name)
        # The panels hang in halls, but the same Setup can be placed on an outside wall.
        weather.compose(result, weather.STONE, walls=True, allow_snow=True)
    material_weather_intent.require(result, f'{ROOT}/{MASTER}')
    errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(result)
    if errors or not unreal.EditorAssetLibrary.save_loaded_asset(result, only_if_is_dirty=False):
        raise RuntimeError(f'Cannot save {MASTER}: {errors}')
    return result


def instance(picture, parent, textures):
    result = create('MI_'+picture, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    editing = unreal.MaterialEditingLibrary
    editing.set_material_instance_parent(result, parent)
    for key in PICTURES:
        editing.set_material_instance_texture_parameter_value(result, key, textures[key])
    editing.set_material_instance_scalar_parameter_value(result, 'Clean', CLEAN_FRAMES.get(picture, 0.))
    editing.update_material_instance(result)
    if not unreal.EditorAssetLibrary.save_loaded_asset(result, only_if_is_dirty=False):
        raise RuntimeError('Cannot save MI_'+picture)
    return result


def build():
    require_no_play_session('Importing MuralSlabs')
    trees.build_specs()
    stone = texture('T_FrameStone', colour=True, wrap=True)
    parent = None
    finishes = {}
    for asset in dict.fromkeys(trees.MURAL_SLABS.values()):
        surface = json.loads((SOURCE/(asset+'.provenance.json')).read_bytes())['surface']
        picture = Path(surface['paint']).stem.removeprefix('T_')
        if picture not in finishes:
            maps = dict(Paint=texture('T_'+picture, colour=True, wrap=False),
                        Relief=texture(f'T_{picture}Relief', colour=False, wrap=False), Stone=stone)
            parent = parent or master(maps)
            finishes[picture] = instance(picture, parent, maps)
        rigid_world_art.install(asset, finishes[picture], ROOT, SOURCE)


if __name__ == '__main__':
    build()
