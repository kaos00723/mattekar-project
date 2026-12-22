"""Rebuild the pale cliffs from public SourceArt with PIE stopped."""
import json
from pathlib import Path
import sys

import unreal

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[1]))
import material_weather_intent
import authored_roof_weather as weather
import temperate_conifer_authored_lods
import tree_mesh_import
from material_graph_edit import (batch, clear_expressions, interpolated, mesh_position, quiet,
                                 require_no_play_session, surface_node)
from tools.world_art import temperate_tree_catalog as trees

SOURCE = trees.SOURCE.with_name('PaleCliffs')
ROOT = '/Game/Mattekar/Rendition/WorldArt/PaleCliffs'


def import_detail(name, filename):
    task = unreal.AssetImportTask()
    for key, value in dict(filename=str(SOURCE/filename), destination_path=ROOT,
                           destination_name=name, automated=True, replace_existing=True,
                           save=False, factory=unreal.TextureFactory()).items():
        task.set_editor_property(key, value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = unreal.load_asset(ROOT+'/'+name)
    if not texture:
        raise RuntimeError('Cannot import '+name)
    # Value, tangent normal XY and the fourth mask share linear mip filtering.
    texture.set_editor_property('srgb', False)
    texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_BC7)
    texture.set_editor_property('compression_no_alpha', False)
    texture.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    texture.set_editor_property('never_stream', False)
    if not unreal.EditorAssetLibrary.save_loaded_asset(texture, only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+name)
    return texture


def material():
    detail = import_detail('T_PaleCliffs_Detail', 'stone-detail.png')
    beds = import_detail('T_PaleCliffs_Beds', 'stone-beds.png')
    path = ROOT+'/M_PaleCliffs'
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        result = unreal.load_asset(path)
    else:
        result = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            'M_PaleCliffs', ROOT, unreal.Material, unreal.MaterialFactoryNew())
    editing = unreal.MaterialEditingLibrary

    def node(cls):
        return editing.create_material_expression(result, cls)

    with batch(result):
        clear_expressions(result)
        quiet(result, 'tangent_space_normal', False)
        quiet(result, 'used_with_instanced_static_meshes', True)
        quiet(result, 'dithered_lod_transition', True)
        pigment = node(unreal.MaterialExpressionVertexColor)
        position = node(unreal.MaterialExpressionWorldPosition)

        def texture_object(texture):
            obj = node(unreal.MaterialExpressionTextureObject)
            quiet(obj, 'texture', texture)
            quiet(obj, 'sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
            return obj

        bindings = dict(Color=pigment, Stone=texture_object(detail), Beds=texture_object(beds),
                        P=interpolated(result, position),
                        Model=interpolated(result, mesh_position(result, position)),
                        ModelNormal=interpolated(result, node(unreal.MaterialExpressionPreSkinnedNormal)),
                        NormalWS=node(unreal.MaterialExpressionVertexNormalWS))
        surface = surface_node(result, (SOURCE/'cliff.hlsl').read_text(encoding='ascii'), bindings,
                               (('Colour', 3), ('Normal', 3), ('Roughness', 1)))
        for name, prop in (('Colour', unreal.MaterialProperty.MP_BASE_COLOR),
                           ('Normal', unreal.MaterialProperty.MP_NORMAL),
                           ('Roughness', unreal.MaterialProperty.MP_ROUGHNESS)):
            if not editing.connect_material_property(surface[name], '', prop):
                raise RuntimeError('Cannot connect cliff surface '+name)
        specular = node(unreal.MaterialExpressionConstant)
        quiet(specular, 'r', .15)
        editing.connect_material_property(specular, '', unreal.MaterialProperty.MP_SPECULAR)
        # The cliff fragments are rigid. Only the exterior weather layer can deposit snow.
        weather.compose(result, weather.STONE, walls=True, allow_snow=True)
    material_weather_intent.require(result, path)
    errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(result)
    if errors or not unreal.EditorAssetLibrary.save_loaded_asset(result, only_if_is_dirty=False):
        raise RuntimeError(f'Cannot save {path}: {errors}')
    return result


def install(asset, finish):
    mesh = tree_mesh_import.import_mesh(ROOT, asset, SOURCE/(asset+'.glb'))
    # Preserve Interchange's slot identity so a reimport maps LOD0 to the same slot.
    mesh.set_material(0, finish)
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    editor.set_lod_material_slot(mesh, 0, 0, 0)
    mesh.set_editor_property('static_materials', mesh.get_editor_property('static_materials')[:1])
    temperate_conifer_authored_lods.install(mesh)
    editor.remove_collisions(mesh)
    mesh.set_editor_property('lod_for_collision', mesh.get_num_lods()-1)
    mesh.set_editor_property('generate_mesh_distance_field', True)
    screens = json.loads((SOURCE/(asset+'.provenance.json')).read_bytes())['lod']['screen_sizes']
    names = [asset] + [asset+'-lod'+str(i) for i in range(1, len(screens))]
    expected = [json.loads((SOURCE/(n+'.provenance.json')).read_bytes())['geometry']['triangles'] for n in names]
    counts = [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())]
    if counts != expected or any(mesh.get_num_sections(i) != 1 for i in range(len(names))):
        raise RuntimeError(f'{asset} changed topology or sections: {counts}')
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+asset)
    print('CLIFF_IMPORT', asset, counts)


def build():
    require_no_play_session('Importing pale cliffs')
    trees.build_specs()
    finish = material()
    for asset in trees.PALE_CLIFFS.values():
        install(asset, finish)


if __name__ == '__main__':
    build()
