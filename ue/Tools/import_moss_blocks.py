"""Rebuild the mossy stone kit from public SourceArt with PIE stopped."""
import hashlib
import json
from pathlib import Path
import sys

import unreal

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[1]))
import material_weather_intent
import authored_roof_weather as weather
from import_desert_sandstone import smooth_mesh
from material_graph_edit import (batch, clear_expressions, interpolated, mesh_position, quiet,
                                 require_no_play_session, surface_node)
from tools.world_art import temperate_tree_catalog as trees

SOURCE = trees.SOURCE.with_name('MossBlocks')
ROOT = '/Game/Mattekar/Rendition/WorldArt/MossBlocks'


def material():
    path = ROOT+'/M_MossBlocks'
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        result = unreal.load_asset(path)
    else:
        result = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            'M_MossBlocks', ROOT, unreal.Material, unreal.MaterialFactoryNew())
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
        bindings = dict(Color=pigment,
                        P=position, Model=interpolated(result, mesh_position(result, position)),
                        NormalWS=node(unreal.MaterialExpressionVertexNormalWS))
        surface = surface_node(result, (SOURCE/'moss.hlsl').read_text(encoding='ascii'), bindings,
                               (('Colour', 3), ('Normal', 3), ('Roughness', 1)))
        for name, prop in (('Colour', unreal.MaterialProperty.MP_BASE_COLOR),
                           ('Normal', unreal.MaterialProperty.MP_NORMAL),
                           ('Roughness', unreal.MaterialProperty.MP_ROUGHNESS)):
            if not editing.connect_material_property(surface[name], '', prop):
                raise RuntimeError('Cannot connect moss surface '+name)
        specular = node(unreal.MaterialExpressionConstant)
        quiet(specular, 'r', .24)
        editing.connect_material_property(specular, '', unreal.MaterialProperty.MP_SPECULAR)
        # The stones are rigid. Only the exterior weather layer can deposit snow.
        weather.compose(result, weather.STONE, walls=True, allow_snow=True)
    material_weather_intent.require(result, path)
    errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(result)
    if errors or not unreal.EditorAssetLibrary.save_loaded_asset(result, only_if_is_dirty=False):
        raise RuntimeError(f'Cannot save {path}: {errors}')
    return result


def read_profile(asset):
    screens = json.loads((SOURCE/(asset+'.provenance.json')).read_bytes())['lod']['screen_sizes']
    levels = []
    for index in range(len(screens)):
        name = asset + (f'-lod{index}' if index else '')
        record = json.loads((SOURCE/(name+'.provenance.json')).read_bytes())
        data = (SOURCE/(name+'.mesh.json')).read_bytes()
        if (hashlib.sha256(data).hexdigest() != record['promotion']['sha256']
                or hashlib.sha256((SOURCE/(name+'.glb')).read_bytes()).hexdigest() != record['export']['sha256']
                or record['provenance'] != 'ProjectAuthored' or record['spdx_license'] != 'MIT'):
            raise ValueError('Bad source for '+name)
        levels.append(json.loads(data))
    return screens, levels


def install_size(name, scale, finish, screens, levels):
    # Skip fine sculpts on loose stones, retaining the projected switch sizes
    # of all remaining pairs. Bake the Setup scale into vertices and bounds.
    first = 2 if scale < .2 else 1 if scale < .4 else 0
    path = f'{ROOT}/{name}/StaticMeshes/{name}'
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    expected = []
    for index, source in enumerate(levels[first:]):
        vertices = [[v*scale for v in point] for point in source['vertices']]
        # Blue carries scale for the size of veins and cushions.
        colors = [[r, g, scale, a] for r, g, _, a in source['colors']]
        part = smooth_mesh(dict(source, vertices=vertices, colors=colors), finish, '' if index else path)
        if index == 0:
            mesh = part
            target = unreal.Vector(*[(max(axis)-min(axis))*.5 for axis in zip(*vertices)])
        elif editor.set_lod_from_static_mesh(mesh, index, part, 0, True) != index:
            raise RuntimeError(f'Cannot copy {name} level {index}')
        expected.append(len(source['triangles'])//3)
        build = editor.get_lod_build_settings(mesh, index)
        build.recompute_normals = False
        build.use_mikk_t_space = False
        build.generate_lightmap_u_vs = False
        editor.set_lod_build_settings(mesh, index, build)
    if not editor.set_lod_screen_sizes(mesh, [1.] + screens[first+1:]):
        raise RuntimeError('Cannot apply screen sizes to '+name)
    editor.remove_collisions(mesh)
    mesh.set_editor_property('lod_for_collision', mesh.get_num_lods()-1)
    mesh.set_editor_property('generate_mesh_distance_field', True)
    counts = [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())]
    if counts != expected or any(mesh.get_num_sections(i) != 1 for i in range(len(counts))):
        raise RuntimeError(f'{name} changed topology or sections: {counts} vs {expected}')
    extent = mesh.get_bounds().box_extent
    if (extent-target).length() > .01*target.length():
        raise RuntimeError(f'{name} incorrect build scale: {extent} vs {target}')
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+name)
    print('MOSS_IMPORT', name, counts, extent)


def build():
    require_no_play_session('Importing mossy stone kit')
    trees.build_specs()
    finish = material()
    profiles = {asset: read_profile(asset) for asset, scale in trees.MOSS_BLOCKS.values() if scale == 1.}
    for setup, (asset, scale) in trees.MOSS_BLOCKS.items():
        install_size(trees.moss_mesh_name(setup), scale, finish, *profiles[asset])


if __name__ == '__main__':
    build()
