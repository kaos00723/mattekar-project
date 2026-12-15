"""Import the accepted authored paving; no private checkout or retail art inputs."""
import json
from pathlib import Path
import unreal
from material_graph_edit import clear_expressions, require_no_play_session
import surface_weather_graph as swg
import paving_pools
from winter_road import compose_paving

ROOT = '/Game/Mattekar/RuntimeContent'


def build(*, rebuild_meshes=True):
    require_no_play_session("Rebuilding the road material")
    payload = json.loads((Path(__file__).resolve().parents[1] /
        'SourceArt/Mattekar/Rendition/Holtburg/holtburg-physical-road.json').read_text())
    if payload['schema'] != 'mattekar.authored-holtburg-roads.v1' or len(payload['meshes']) != 64:
        raise ValueError('Invalid Holtburg paving payload')
    mel = unreal.MaterialEditingLibrary
    assets = unreal.AssetToolsHelpers.get_asset_tools()
    mat = unreal.load_asset(ROOT + '/M_AcHoltburgRoadStone')
    if mat:
        clear_expressions(mat)
    else:
        mat = assets.create_asset('M_AcHoltburgRoadStone', ROOT,
                                  unreal.Material, unreal.MaterialFactoryNew())
    def expr(cls):
        return mel.create_material_expression(mat, cls)
    uv = expr(unreal.MaterialExpressionTextureCoordinate)
    tint = expr(unreal.MaterialExpressionVertexColor)
    edge = expr(unreal.MaterialExpressionPerInstanceCustomData)
    edge.set_editor_property('data_index', 0)
    color = expr(unreal.MaterialExpressionCustom)
    color.set_editor_property('description', 'Authored weathered paving stone')
    color.set_editor_property('code', payload['surface_code'])
    color.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = []
    for key in ('UV', 'Tint', 'Edge'):
        entry = unreal.CustomInput()
        entry.set_editor_property('input_name', key)
        inputs.append(entry)
    color.set_editor_property('inputs', inputs)
    mel.connect_material_expressions(uv, '', color, 'UV')
    mel.connect_material_expressions(tint, '', color, 'Tint')
    mel.connect_material_expressions(edge, '', color, 'Edge')
    color, rough, winter, bed = compose_paving(
        mat, color, tint, edge, ROOT + '/MPC_AcWorld', ROOT + '/T_AcCoverageDefault')
    swg.compose_wet_only(mat, color, '', ROOT + '/MF_AcSurfaceWeather',
                        ROOT + '/MPC_AcWorld', ROOT + '/T_AcCoverageDefault',
                        dry_roughness_source=rough, snow_override_weight=winter)
    # Soften the bevel lighting only where the snow lies. Keep the ordinary
    # damp stone normal in worn tracks and let standing water cover both.
    normal = unreal.MaterialProperty.MP_NORMAL
    original = mel.get_material_property_input_node(mat, normal)
    level = expr(unreal.MaterialExpressionTransform)
    level.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
    level.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    mel.connect_material_expressions(bed, '', level, '')
    settled = expr(unreal.MaterialExpressionLinearInterpolate)
    mel.connect_material_expressions(original, '', settled, 'A')
    mel.connect_material_expressions(level, '', settled, 'B')
    mel.connect_material_expressions(color, 'Fill', settled, 'Alpha')
    mel.connect_material_property(settled, '', normal)
    paving_pools.compose(mat, ROOT + '/MPC_AcWorld', ROOT + '/T_AcCoverageDefault')
    mat.set_editor_property('used_with_instanced_static_meshes', True)
    mel.recompile_material(mat)
    errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(mat)
    if errors or not unreal.EditorAssetLibrary.save_loaded_asset(mat):
        raise RuntimeError(f'Could not build paving material: {errors}')
    if not rebuild_meshes:
        unreal.log('Holtburg physical paving material rebuilt; existing meshes retained')
        return
    def vertex_color(values):
        # The mesh builder encodes linear input to sRGB bytes. Undo that transfer
        # so VertexColor sees the exact values accepted in the in-world study.
        def linear(v):
            return v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
        return unreal.LinearColor(*(linear(v) for v in values[:3]), values[3])
    for index, part in enumerate(payload['meshes']):
        name = f'SM_HoltburgRoadStone{index:02d}'
        path = ROOT + '/HoltburgRoads/' + name
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            if not unreal.EditorAssetLibrary.delete_asset(path):
                raise RuntimeError(f'Could not replace {path}')
        mesh = unreal.AcHoltburgPreviewLibrary.create_grass_mesh(
            [unreal.Vector(*v) for v in part['vertices']], part['triangles'],
            [vertex_color(c) for c in part['colors']],
            [unreal.Vector2D(*uv) for uv in part['uvs']], mat, path, vertex_color_encoding=unreal.AcPreviewVertexColorEncoding.LEGACY_SRGB)
        if not mesh or not unreal.EditorAssetLibrary.save_loaded_asset(mesh):
            raise RuntimeError(f'Could not build/save {path}')
    unreal.log('Holtburg physical paving imported: 64 authored stone meshes')


if __name__ == '__main__':
    build()
