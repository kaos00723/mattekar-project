"""Import the bare, rigid Olthoi spire outside PIE."""
import hashlib
import json
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from autumn_birch_material import custom
import authored_roof_weather
from material_graph_edit import clear_expressions
import material_weather_intent
from temperate_conifer_authored_lods import install
from tree_mesh_import import import_mesh


ROOT = '/Game/Mattekar/Rendition/WorldArt/OlthoiSpire'
SOURCE = Path(unreal.Paths.project_dir())/'SourceArt'/ROOT.removeprefix('/Game/')
ASSET = 'olthoi-spire'


def check(record, path):
    if hashlib.sha256(path.read_bytes()).hexdigest() != record['sha256']:
        raise ValueError('Spire source mismatch ' + str(path))
    return path


def surface(tools, path):
    task = unreal.AssetImportTask()
    task.filename = str(path)
    task.destination_path = ROOT
    task.automated = True
    task.replace_existing = True
    tools.import_asset_tasks([task])
    library = unreal.EditorAssetLibrary
    texture = unreal.load_asset(ROOT+'/'+path.stem)
    texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
    texture.set_editor_property('srgb', False)
    assert library.save_loaded_asset(texture, only_if_is_dirty=False)
    name = 'M_OlthoiSpire'
    mat = (unreal.load_asset(ROOT+'/'+name) if library.does_asset_exist(ROOT+'/'+name)
           else tools.create_asset(name, ROOT, unreal.Material, unreal.MaterialFactoryNew()))
    clear_expressions(mat)
    mat.set_editor_property('used_with_instanced_static_meshes', True)
    mat.set_editor_property('dithered_lod_transition', True)
    mel = unreal.MaterialEditingLibrary
    prop = unreal.MaterialProperty

    def expr(cls):
        return mel.create_material_expression(mat, cls)

    color = expr(unreal.MaterialExpressionVertexColor)
    samples = []
    coordinates = []
    for i in range(2):
        uv = expr(unreal.MaterialExpressionTextureCoordinate)
        uv.set_editor_property('coordinate_index', i)
        tex = expr(unreal.MaterialExpressionTextureSample)
        tex.set_editor_property('texture', texture)
        tex.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
        assert mel.connect_material_expressions(uv, '', tex, 'UVs')
        samples.append(tex)
        coordinates.append(uv)
    # A third oblique projection keeps fine fracture detail through the
    # rounded joints, where one of the vertical projections foreshortens.
    uv = custom(mat, 'Oblique fracture grain', """
return float2(2.31*U.x+2.14*V.x+.51*U.y, 3.26*U.y+.64*V.x-.83*U.x);
""", [('U', coordinates[0], ''), ('V', coordinates[1], '')],
                unreal.CustomMaterialOutputType.CMOT_FLOAT2)
    detail = expr(unreal.MaterialExpressionTextureSample)
    detail.set_editor_property('texture', texture)
    detail.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    assert mel.connect_material_expressions(uv, '', detail, 'UVs')
    first, second = samples
    bindings = [('SideX', first, ''), ('SideY', second, ''), ('Weight', color, 'A'), ('Fine', detail, '')]
    tint = custom(mat, 'Charcoal and worn mineral edges', """
float Wear = saturate(lerp(SideY.b,SideX.b,Weight)+.42*(Fine.b-.46));
float3 Soot = float3(.030,.028,.035);
float3 Ash = float3(.462,.442,.477);
// Powder catches on the chipped faces of the recessed mineral veins.
// Keep the exposed charcoal shell and narrow tips subdued.
float Deposit = smoothstep(.49,.92,Pigment.r);
float3 Rind = Pigment.rgb * lerp(Soot,Ash,Wear*(.27+.73*Wear));
return Rind * (1+Deposit*(.22+.37*Fine.b));
""", bindings+[('Pigment', color, '')])
    rough = custom(mat, 'Dry split faces', 'return clamp(lerp(Y,X,W)+.74*(Micro-.76),.45,.95);',
                   [('X', first, 'A'), ('Y', second, 'A'), ('W', color, 'A'), ('Micro', detail, 'A')],
                   unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    spec = expr(unreal.MaterialExpressionConstant)
    spec.set_editor_property('r', .17)
    # The two maps share their vertical direction. Take only the components
    # tangent to the real surface, including through the carved crotches.
    slope = custom(mat, 'Rind slopes', """
float2 X = (SideX.rg-.5)*Weight;
float2 Y = (SideY.rg-.5)*(1-Weight);
float2 Chips = Fine.rg-.5;
float3 Micro = float3(.71,-.64,-.14)*Chips.x+float3(-.28,-.2,-.94)*Chips.y;
return float3(X.x,-Y.x,-X.y-Y.y)+.56*Micro;
""", bindings)
    transform = expr(unreal.MaterialExpressionTransform)
    transform.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
    transform.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    assert mel.connect_material_expressions(slope, '', transform, '')
    normal = custom(mat, 'Flaked plates', 'return normalize(float3(Gradient.xy*1.58,1));',
                    [('Gradient', transform, '')])
    for node, channel in ((tint, prop.MP_BASE_COLOR), (normal, prop.MP_NORMAL),
                          (spec, prop.MP_SPECULAR), (rough, prop.MP_ROUGHNESS)):
        assert mel.connect_material_property(node, '', channel)
    material_weather_intent.exterior(mat, authored_roof_weather.STONE)
    assert library.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat


def build():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing')
    record = json.loads((SOURCE/(ASSET+'.provenance.json')).read_bytes())
    glb = check(record['export'], SOURCE/(ASSET+'.glb'))
    check(record['promotion'], SOURCE/(ASSET+'.mesh.json'))
    rind = check(record['surface'], SOURCE/record['surface']['atlas'])
    material = surface(unreal.AssetToolsHelpers.get_asset_tools(), rind)
    mesh = import_mesh(ROOT, ASSET, glb)
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    editor.remove_collisions(mesh)
    mesh.set_editor_property('static_materials', [unreal.StaticMaterial(
        material_interface=material, material_slot_name='Rind')])
    install(mesh)
    for level in range(len(record['lod']['screen_sizes'])):
        name = ASSET+(f'-lod{level}' if level else '')
        spec = json.loads((SOURCE/(name+'.provenance.json')).read_bytes())
        if editor.get_num_uv_channels(mesh, level) != 2 or mesh.get_num_triangles(level) != spec['geometry']['triangles']:
            raise RuntimeError('Lost topology or projection in '+name)
    assert unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False)
    unreal.log('SPIRE_SAVED '+mesh.get_path_name())


build()
