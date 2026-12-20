"""Import the bare, rigid hooked volcanic tree outside PIE."""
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


ROOT = '/Game/Mattekar/Rendition/WorldArt/HookedVolcanic'
SOURCE = Path(unreal.Paths.project_dir())/'SourceArt'/ROOT.removeprefix('/Game/')
ASSET = 'hooked-volcanic'


def check(record, path):
    if hashlib.sha256(path.read_bytes()).hexdigest() != record['sha256']:
        raise ValueError('Hooked tree source mismatch ' + str(path))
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
    texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_BC7)
    texture.set_editor_property('srgb', False)
    assert library.save_loaded_asset(texture, only_if_is_dirty=False)
    name = 'M_HookedVolcanic'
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
    xy = expr(unreal.MaterialExpressionTextureCoordinate)
    height = expr(unreal.MaterialExpressionTextureCoordinate)
    height.set_editor_property('coordinate_index', 1)

    def sample(label, code):
        coords = custom(mat, label, code, [('XY', xy, ''), ('Z', height, '')],
                        unreal.CustomMaterialOutputType.CMOT_FLOAT2)
        node = expr(unreal.MaterialExpressionTextureSample)
        node.set_editor_property('texture', texture)
        node.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        assert mel.connect_material_expressions(coords, '', node, 'UVs')
        return node

    # Blender encodes local X, Y and height in metres. glTF reverses
    # the V coordinate, giving the same Y direction as the UE instance.
    x = sample('Y and height', 'return float2(XY.y*.91,-Z.x*.625);')
    y = sample('X and height', 'return float2(XY.x*.84,-Z.x*.62+.26);')
    z = sample('Cross grain', 'return XY*.83;')
    # Pair the two vertical projections with finer relief in the same
    # planes. Fade each set out together as the arch turns away.
    fine = sample('Frayed edges', """
return float2(2.38*XY.y-.16*Z.x+.26, -.29*XY.y-1.48*Z.x);
""")
    fibre = sample('Inner fibres', """
return float2(2.07*XY.x+.095*Z.x, .17*XY.x-1.35*Z.x+.19);
""")
    inputs = [('X', x, ''), ('Y', y, ''), ('Z', z, ''), ('Fine', fine, ''), ('Fibre', fibre, ''),
              ('Mask', color, ''), ('Under', color, 'A'), ('Height', height, '')]
    layers = """
float3 W = float3(Mask.rg,saturate(1-Mask.r-Mask.g));
float Plate = dot(W,float3(X.b,Y.b,Z.b));
float Thread = dot(W,float3(Fine.b,Fibre.b,.5));
float Grain = saturate(.5+1.18*(Plate-.5)+.68*(Thread-.5));
float Distance = abs(Height.y+.21*(Plate-.5)+.16*(Thread-.5));
float Rim = smoothstep(.28,.76,Under);
float Heart = smoothstep(.49,.75,Under)*(1-smoothstep(.17,.44,Distance));
float Edge = Heart*(1-Heart)*4;
"""
    tint = custom(mat, 'Fractured cambium between dark lips', layers+"""
float3 Scale = Mask.b*float3(1,.615,.088);
float3 Bark = Scale*(.075+Grain*(.32+1.18*Grain))*(1-.70*Rim);
float Warmth = smoothstep(.09,.83,.58*Thread+.42*Plate);
float3 Red = lerp(float3(.39,.069,.042),float3(1.15,.195,.071),Warmth);
Red = lerp(Red,float3(1,.39,.115),smoothstep(.61,.94,Grain));
float Exposed = Heart*(.76+.24*smoothstep(.02,.35,Grain));
return lerp(Bark,Red,Exposed)*(1-.32*Edge*(1-Grain));
""", inputs)
    rough = custom(mat, 'Peeling strips', """
float3 W = float3(Mask.rg,saturate(1-Mask.r-Mask.g));
return clamp(dot(W,float3(X,Y,Z))+.71*dot(W.xy,float2(Fine,Fibre)-.71)-.055*Under,.39,.98);
""", [('X', x, 'A'), ('Y', y, 'A'), ('Z', z, 'A'), ('Fine', fine, 'A'), ('Fibre', fibre, 'A'),
      ('Mask', color, ''), ('Under', color, 'A')], unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    spec = expr(unreal.MaterialExpressionConstant)
    spec.set_editor_property('r', .18)
    slope = custom(mat, 'Torn edges and exposed fibres', layers+"""
float2 A = (X.rg-.5)*W.x;
float2 B = (Y.rg-.5)*W.y;
float2 C = (Z.rg-.5)*W.z;
float2 F = Fine.rg-.5;
float2 G = Fibre.rg-.5;
float3 Splinters = W.x*float3(0,.998*F.x-.19*F.y,-.067*F.x-.98*F.y)
                 + W.y*float3(.999*G.x+.125*G.y,0,.046*G.x-.99*G.y);
return (.92+.36*Edge)*float3(B.x+C.x,A.x+C.y,-A.y-B.y)
    + (.58+.44*Edge+.22*Heart)*Splinters;
""", inputs)
    transform = expr(unreal.MaterialExpressionTransform)
    transform.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
    transform.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    assert mel.connect_material_expressions(slope, '', transform, '')
    normal = custom(mat, 'Flaked plates', 'return normalize(float3(Gradient.xy*1.42,1));',
                    [('Gradient', transform, '')])
    for node, channel in ((tint, prop.MP_BASE_COLOR), (normal, prop.MP_NORMAL),
                          (spec, prop.MP_SPECULAR), (rough, prop.MP_ROUGHNESS)):
        assert mel.connect_material_property(node, '', channel)
    material_weather_intent.exterior(mat, authored_roof_weather.OAK)
    assert library.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat


def build():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing')
    record = json.loads((SOURCE/(ASSET+'.provenance.json')).read_bytes())
    glb = check(record['export'], SOURCE/(ASSET+'.glb'))
    check(record['promotion'], SOURCE/(ASSET+'.mesh.json'))
    bark = check(record['surface'], SOURCE/record['surface']['atlas'])
    material = surface(unreal.AssetToolsHelpers.get_asset_tools(), bark)
    mesh = import_mesh(ROOT, ASSET, glb)
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    editor.remove_collisions(mesh)
    mesh.set_editor_property('static_materials', [unreal.StaticMaterial(
        material_interface=material, material_slot_name='Bark')])
    install(mesh)
    for level in range(len(record['lod']['screen_sizes'])):
        # Projection in metres, without the wind pivots that need full precision.
        settings = editor.get_lod_build_settings(mesh, level)
        settings.use_full_precision_u_vs = False
        editor.set_lod_build_settings(mesh, level, settings)
        name = ASSET+(f'-lod{level}' if level else '')
        spec = json.loads((SOURCE/(name+'.provenance.json')).read_bytes())
        if editor.get_num_uv_channels(mesh, level) != 2 or mesh.get_num_triangles(level) != spec['geometry']['triangles']:
            raise RuntimeError('Lost topology or projection in '+name)
    assert unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False)
    unreal.log('HOOKED_TREE_SAVED '+mesh.get_path_name())


build()
