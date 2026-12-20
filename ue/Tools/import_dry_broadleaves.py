"""Rebuild the dry broadleaves from public SourceArt with PIE stopped."""
import json
from pathlib import Path
import sys

import unreal

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[1]))
import material_weather_intent
import seasonal_vegetation_material as seasons
import temperate_conifer_authored_lods
import tree_mesh_import
from material_graph_edit import batch, clear_expressions, quiet, require_no_play_session, surface_node
from tools.world_art import temperate_tree_catalog as trees

SOURCE = trees.SOURCE.with_name('TemperateCorner')
ROOT = '/Game/Mattekar/Rendition/WorldArt'


def material():
    path = ROOT+'/TemperateCorner/M_DryBroadleaf'
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        result = unreal.load_asset(path)
    else:
        result = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            'M_DryBroadleaf', ROOT+'/TemperateCorner', unreal.Material, unreal.MaterialFactoryNew())
    editing = unreal.MaterialEditingLibrary

    def node(cls):
        return editing.create_material_expression(result, cls)

    with batch(result):
        clear_expressions(result)
        quiet(result, 'two_sided', True)
        quiet(result, 'tangent_space_normal', False)
        quiet(result, 'used_with_instanced_static_meshes', True)
        quiet(result, 'shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
        quiet(result, 'dithered_lod_transition', True)
        pigment = node(unreal.MaterialExpressionVertexColor)
        stable = node(unreal.MaterialExpressionWorldPosition)
        quiet(stable, 'world_position_shader_offset',
              unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
        bindings = dict(UV=node(unreal.MaterialExpressionTextureCoordinate), Color=pigment,
                        Local=seasons.instance_position(result, stable, False, -750, 300),
                        P=node(unreal.MaterialExpressionWorldPosition),
                        NormalWS=node(unreal.MaterialExpressionVertexNormalWS),
                        Camera=node(unreal.MaterialExpressionCameraVectorWS))
        surface = surface_node(result, (SOURCE/'dry_bark.hlsl').read_text(encoding='ascii'), bindings,
                               (('Colour', 3), ('Normal', 3), ('Roughness', 1), ('Subsurface', 3)))
        for name, prop in (('Colour', unreal.MaterialProperty.MP_BASE_COLOR),
                           ('Normal', unreal.MaterialProperty.MP_NORMAL),
                           ('Roughness', unreal.MaterialProperty.MP_ROUGHNESS),
                           ('Subsurface', unreal.MaterialProperty.MP_SUBSURFACE_COLOR)):
            if not editing.connect_material_property(surface[name], '', prop):
                raise RuntimeError('Cannot connect dry bark surface '+name)
        specular = node(unreal.MaterialExpressionConstant)
        quiet(specular, 'r', .24)
        editing.connect_material_property(specular, '', unreal.MaterialProperty.MP_SPECULAR)
        motion = node(unreal.MaterialExpressionMaterialFunctionCall)
        motion.set_material_function(unreal.load_asset('/Game/Mattekar/RuntimeContent/MF_AcBiomeMotion'))
        for pin, value in dict(Archetype=.25, CalmBreeze=0, Rooted=1, RootHeightCm=1,
                               MaximumOffsetCm=18, SpringHz=.82, MotionStrength=.57,
                               RawPush=1, ContactResponse=1).items():
            scalar = node(unreal.MaterialExpressionConstant)
            quiet(scalar, 'r', value)
            if not editing.connect_material_expressions(scalar, '', motion, pin):
                raise RuntimeError('Cannot connect motion '+pin)
        rooted = node(unreal.MaterialExpressionMultiply)
        if not (editing.connect_material_expressions(motion, 'WorldPositionOffset', rooted, 'A')
                and editing.connect_material_expressions(pigment, 'A', rooted, 'B')
                and editing.connect_material_property(rooted, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)):
            raise RuntimeError('Cannot connect dry twig motion')
        if not unreal.AcSurfaceMaterialGeneratorLibrary.compose_vegetation_weather(result, True):
            raise RuntimeError('Cannot compose exterior weather')
        # Reuse the bare-limb frost line without seasonal colour shifts or leaf loss.
        seasons.wetland_bark_frost(result)
    material_weather_intent.require(result, path)
    errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(result)
    if errors or not unreal.EditorAssetLibrary.save_loaded_asset(result, only_if_is_dirty=False):
        raise RuntimeError(f'Cannot save {path}: {errors}')
    return result


def install(folder, asset, finish):
    source = trees.SOURCE.with_name(folder)
    mesh = tree_mesh_import.import_mesh(ROOT+'/'+folder, asset, source/(asset+'.glb'))
    # Preserve Interchange's slot identity so a reimport maps LOD0 to the same slot.
    mesh.set_material(0, finish)
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    editor.set_lod_material_slot(mesh, 0, 0, 0)
    mesh.set_editor_property('static_materials', mesh.get_editor_property('static_materials')[:1])
    temperate_conifer_authored_lods.install(mesh)
    editor.remove_collisions(mesh)
    mesh.set_editor_property('lod_for_collision', mesh.get_num_lods()-1)
    reach = 20
    for name in ('positive_bounds_extension', 'negative_bounds_extension'):
        mesh.set_editor_property(name, unreal.Vector(reach, reach, reach))
    screens = json.loads((source/(asset+'.provenance.json')).read_bytes())['lod']['screen_sizes']
    names = [asset] + [asset+'-lod'+str(i) for i in range(1, len(screens))]
    expected = [json.loads((source/(n+'.provenance.json')).read_bytes())['geometry']['triangles'] for n in names]
    counts = [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())]
    if counts != expected or any(mesh.get_num_sections(i) != 1 for i in range(len(names))):
        raise RuntimeError(f'{asset} changed topology or sections: {counts}')
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+asset)
    print('DRY_IMPORT', asset, counts)


def build():
    require_no_play_session('Importing dry broadleaves')
    trees.build_specs()
    finish = material()
    for folder, asset in trees.DRY_BROADLEAVES.values():
        install(folder, asset, finish)


if __name__ == '__main__':
    build()
