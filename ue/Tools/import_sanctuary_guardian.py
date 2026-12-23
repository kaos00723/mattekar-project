"""Save the three hooded guardians and their shared weathered stone from the authored payload.

Actions: build (default), finish (the shader alone), verify.
"""
from pathlib import Path
import sys
import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
import authored_roof_weather
import collision_lod
import material_weather_intent
from import_cragstone_structures import ROOT as BASE, SOURCE as SOURCES, payload, save_mesh
from material_graph_edit import (batch, clear_expressions, interpolated, mesh_position, model_normal, quiet,
                                 require_no_play_session, surface_node)
from winter_cap_graph import compose_winter_cap

FAMILY = 'Guardian'
SOURCE = SOURCES/FAMILY
ROOT = BASE+FAMILY+'/'
# The mineral map every Sanctuary stone shares.
MINERAL = '/Game/Mattekar/Rendition/Holtburg/Fixtures/Props/T_OpenWell_Stone'
FIGURES = ('large', 'small', 'pillar')
# Shader binding: texture, compression, sampler.
MAPS = {'FormMap': ('T_GuardianForm', 'TC_BC7', 'LINEAR_COLOR'), 'WearMap': ('T_GuardianWear', 'TC_BC7', 'LINEAR_COLOR')}
for kind in ('Broken', 'Moss'):
    MAPS[kind+'Map'] = 'T_Guardian'+kind, 'TC_BC7', 'COLOR'
    MAPS[kind+'Grain'] = 'T_Guardian'+kind+'Normal', 'TC_NORMALMAP', 'NORMAL'


def picture(name, compression, sampler):
    task = u.AssetImportTask()
    for key, value in dict(filename=str(SOURCE/(name+'.png')), destination_path=ROOT[:-1], automated=True,
                           replace_existing=True, save=False).items():
        task.set_editor_property(key, value)
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = u.load_asset(ROOT+name)
    if not texture:
        raise RuntimeError('Cannot import '+name)
    texture.set_editor_property('compression_settings', getattr(u.TextureCompressionSettings, compression))
    texture.set_editor_property('srgb', sampler == 'COLOR')
    # The maps already store slope down the picture, so keep green as written.
    texture.set_editor_property('flip_green_channel', False)
    if not u.EditorAssetLibrary.save_loaded_asset(texture, only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+name)


def finish():
    path = ROOT+'M_Stone'
    mat = (u.load_asset(path) if u.EditorAssetLibrary.does_asset_exist(path)
           else u.AssetToolsHelpers.get_asset_tools().create_asset('M_Stone', ROOT[:-1], u.Material, u.MaterialFactoryNew()))
    editing = u.MaterialEditingLibrary
    prop = u.MaterialProperty

    def node(kind):
        return editing.create_material_expression(mat, kind)

    with batch(mat):
        clear_expressions(mat)
        quiet(mat, 'two_sided', False)
        quiet(mat, 'tangent_space_normal', False)
        quiet(mat, 'used_with_instanced_static_meshes', True)
        quiet(mat, 'dithered_lod_transition', True)
        bindings = dict(UV=node(u.MaterialExpressionTextureCoordinate),
                        Model=interpolated(mat, mesh_position(mat, node(u.MaterialExpressionWorldPosition))))
        maps = {binding: (ROOT+name, sampler) for binding, (name, _, sampler) in MAPS.items()}
        maps['StoneMap'] = MINERAL, 'COLOR'
        for binding, (path_of, sampler) in maps.items():
            texture = u.load_asset(path_of)
            if not texture:
                raise RuntimeError('Missing '+path_of)
            sample = node(u.MaterialExpressionTextureObject)
            quiet(sample, 'texture', texture)
            quiet(sample, 'sampler_type', getattr(u.MaterialSamplerType, 'SAMPLERTYPE_'+sampler))
            bindings[binding] = sample
        surface = surface_node(mat, (SOURCE/'stone.hlsl').read_text('ascii'), bindings,
                               [('Colour', 3), ('Normal', 3), ('Roughness', 1), ('Open', 1)])
        model_normal(mat)
        # The carved normal is baked in the mesh's frame, so every distance level shades alike.
        turned = node(u.MaterialExpressionTransform)
        quiet(turned, 'transform_source_type', u.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
        quiet(turned, 'transform_type', u.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        specular = node(u.MaterialExpressionConstant)
        quiet(specular, 'r', .35)
        if not (editing.connect_material_expressions(surface['Normal'], '', turned, '') and
                editing.connect_material_property(surface['Colour'], '', prop.MP_BASE_COLOR) and
                editing.connect_material_property(turned, '', prop.MP_NORMAL) and
                editing.connect_material_property(surface['Roughness'], '', prop.MP_ROUGHNESS) and
                editing.connect_material_property(specular, '', prop.MP_SPECULAR)):
            raise RuntimeError('Cannot connect the guardian stone')
        # Dry until the owner binds an outdoor placement, so the copies in halls and cellars stay dry.
        authored_roof_weather.compose_exterior(mat, {'response': authored_roof_weather.STONE, 'allow_snow': True})
        compose_winter_cap(mat, 'carving', surface['Open'])
    material_weather_intent.require(mat, path)
    errors = u.AcHoltburgPreviewLibrary.verify_material_shader_maps(mat)
    if errors or not u.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False):
        raise RuntimeError(f'Cannot save {path}: {errors}')
    return mat


def build():
    require_no_play_session('Saving the Sanctuary guardians')
    parts = payload(FAMILY)
    for name, compression, sampler in MAPS.values():
        picture(name, compression, sampler)
    stone = finish()
    u.load_module('StaticMeshEditor')
    for name in FIGURES:
        mesh = save_mesh(FAMILY, name, parts[name], stone)
        u.get_editor_subsystem(u.StaticMeshEditorSubsystem).remove_collisions(mesh)
        mesh.set_editor_property('lod_for_collision', 2)
        collision_lod.apply(mesh)
        mesh.set_editor_property('generate_mesh_distance_field', True)
        if not u.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False):
            raise RuntimeError('Cannot save '+name)
    verify()


def verify():
    editor = u.get_editor_subsystem(u.StaticMeshEditorSubsystem)
    stone = u.load_asset(ROOT+'M_Stone')
    for name, part in payload(FAMILY).items():
        mesh = u.load_asset(ROOT+'SM_'+name)
        expected = [len(level['triangles'])//3 for level in (part['geometry'], *part['lods'])]
        if [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())] != expected:
            raise RuntimeError('Saved guardian geometry differs: '+name)
        if mesh.get_material(0) != stone or any(mesh.get_num_sections(i) != 1 for i in range(len(expected))):
            raise RuntimeError('Saved guardian finish differs: '+name)
        if editor.get_simple_collision_count(mesh) or editor.get_convex_collision_count(mesh):
            raise RuntimeError('The guardian must keep its native gameplay collision: '+name)
        if mesh.get_editor_property('lod_for_collision') != u.AcAuthoredMeshCollisionLibrary.get_wanted_collision_lod(mesh):
            raise RuntimeError('Guardian query body differs from the shared policy: '+name)
        print('GUARDIAN_SAVED', name, expected, [round(s, 4) for s in editor.get_lod_screen_sizes(mesh)])
    stats = u.MaterialEditingLibrary.get_statistics(stone)
    print('GUARDIAN_STONE', stats.num_pixel_shader_instructions, 'instructions', stats.num_samplers, 'samplers')


if __name__ == '__main__':
    {'build': build, 'finish': lambda: (require_no_play_session('Saving the guardian stone'), finish()),
     'verify': verify}[sys.argv[1] if len(sys.argv) > 1 else 'build']()
