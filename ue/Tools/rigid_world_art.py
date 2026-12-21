"""Import rigid WorldArt meshes with strand UVs, vertex pigment and authored LODs."""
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


def material(root, shader):
    master = 'M_' + root.rsplit('/', 1)[1]
    path = root + '/' + master
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        result = unreal.load_asset(path)
    else:
        result = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            master, root, unreal.Material, unreal.MaterialFactoryNew())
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
        bindings = dict(UV=node(unreal.MaterialExpressionTextureCoordinate), Color=pigment, Kind=(pigment, 'A'),
                        P=position, Model=interpolated(result, mesh_position(result, position)),
                        NormalWS=node(unreal.MaterialExpressionVertexNormalWS))
        outputs = [('Colour', 3), ('Normal', 3), ('Roughness', 1)]
        if master == 'M_TornHangings':
            # The broad plane of each hanging has its own instance rotation.
            across = node(unreal.MaterialExpressionConstant3Vector)
            quiet(across, 'constant', unreal.LinearColor(0., 1., 0., 1.))
            axis = node(unreal.MaterialExpressionTransform)
            quiet(axis, 'transform_source_type',
                  unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
            quiet(axis, 'transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
            if not editing.connect_material_expressions(across, '', axis, ''):
                raise RuntimeError('Cannot transform hanging normal')
            bindings['PanelAxis'] = interpolated(result, axis)
            outputs.append(('Specular', 1))
        surface = surface_node(result, shader.read_text(encoding='ascii'), bindings, outputs)
        for name, prop in (('Colour', unreal.MaterialProperty.MP_BASE_COLOR),
                           ('Normal', unreal.MaterialProperty.MP_NORMAL),
                           ('Roughness', unreal.MaterialProperty.MP_ROUGHNESS)):
            if not editing.connect_material_property(surface[name], '', prop):
                raise RuntimeError('Cannot connect rigid surface '+name)
        specular = surface.get('Specular')
        if not specular:
            specular = node(unreal.MaterialExpressionConstant)
            quiet(specular, 'r', .24)
        if not editing.connect_material_property(specular, '', unreal.MaterialProperty.MP_SPECULAR):
            raise RuntimeError('Cannot connect rigid specular')
        # Keep exterior-capable tiers for placed models.
        weather.compose(result, weather.OAK, walls=True, allow_snow=True)
    material_weather_intent.require(result, path)
    errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(result)
    if errors or not unreal.EditorAssetLibrary.save_loaded_asset(result, only_if_is_dirty=False):
        raise RuntimeError(f'Cannot save {path}: {errors}')
    return result


def install(asset, finish, root, source):
    mesh = tree_mesh_import.import_mesh(root, asset, source/(asset+'.glb'))
    # Preserve Interchange's slot identity so a reimport maps LOD0 to the same slot.
    mesh.set_material(0, finish)
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    editor.set_lod_material_slot(mesh, 0, 0, 0)
    mesh.set_editor_property('static_materials', mesh.get_editor_property('static_materials')[:1])
    temperate_conifer_authored_lods.install(mesh)
    editor.remove_collisions(mesh)
    mesh.set_editor_property('lod_for_collision', mesh.get_num_lods()-1)
    mesh.set_editor_property('generate_mesh_distance_field', False)
    for level in range(mesh.get_num_lods()):
        settings = editor.get_lod_build_settings(mesh, level)
        settings.distance_field_resolution_scale = 0.0
        settings.use_full_precision_u_vs = False
        editor.set_lod_build_settings(mesh, level, settings)
    screens = json.loads((source/(asset+'.provenance.json')).read_bytes())['lod']['screen_sizes']
    names = [asset] + [asset+'-lod'+str(i) for i in range(1, len(screens))]
    expected = [json.loads((source/(n+'.provenance.json')).read_bytes())['geometry']['triangles'] for n in names]
    counts = [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())]
    if counts != expected or any(mesh.get_num_sections(i) != 1 for i in range(len(names))):
        raise RuntimeError(f'{asset} changed topology or sections: {counts}')
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+asset)
    print('RIGID_IMPORT', asset, counts)


def build(folder, shader, assets):
    require_no_play_session('Importing ' + folder)
    trees.build_specs()
    root = '/Game/Mattekar/Rendition/WorldArt/' + folder
    source = trees.SOURCE.with_name(folder)
    finish = material(root, source / shader)
    for asset in assets.values():
        install(asset, finish, root, source)
