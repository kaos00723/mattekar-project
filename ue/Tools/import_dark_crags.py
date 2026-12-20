"""Import stone markers and the moss crater outside PIE."""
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


ROOT = '/Game/Mattekar/Rendition/WorldArt/DarkCrags'
SOURCE = Path(unreal.Paths.project_dir())/'SourceArt'/ROOT.removeprefix('/Game/')
ASSETS = ('cleft-menhir', 'violet-spike', 'banded-spike', 'moss-crater')


def check(record, path):
    if hashlib.sha256(path.read_bytes()).hexdigest() != record['sha256']:
        raise ValueError('Stone source mismatch ' + str(path))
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
    name = 'M_DarkCrags'
    mat = (unreal.load_asset(ROOT+'/'+name) if library.does_asset_exist(ROOT+'/'+name)
           else tools.create_asset(name, ROOT, unreal.Material, unreal.MaterialFactoryNew()))
    clear_expressions(mat)
    mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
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

    # The large projection carries oblique cleavage across each crag.
    # Rotate the close grain independently to avoid streaks on the toe.
    x = sample('Side bedding', 'return float2(XY.y,-Z.x+.35*XY.y)*.61;')
    y = sample('Front bedding', 'return float2(XY.x,-Z.x-.32*XY.x)*.61+.18;')
    z = sample('Crown bedding', 'return XY*.61+.22;')
    a = sample('Side grains', 'return float2(XY.y+.24*Z.x,.24*XY.y-Z.x)*2.13;')
    b = sample('Front grains', 'return float2(XY.x-.32*Z.x,-.32*XY.x-Z.x)*2.27;')
    c = sample('Crown grains', 'return float2(XY.x+.44*XY.y,XY.y-.44*XY.x)*2.48;')
    inputs = [('X', x, ''), ('Y', y, ''), ('Z', z, ''), ('A', a, ''), ('B', b, ''), ('C', c, ''),
              ('Rx', x, 'A'), ('Ry', y, 'A'), ('Rz', z, 'A'),
              ('Fx', a, 'A'), ('Fy', b, 'A'), ('Fz', c, 'A'),
              ('Mask', color, ''), ('Kind', color, 'A'), ('Height', height, ''), ('Plan', xy, '')]
    # A projected axis almost tangent to a triangle stretches pits into
    # stripes. Fade it at grazing incidence and keep smooth weights elsewhere.
    # Keep mineral inclusions in local metres at every LOD.
    layers = """
float3 P = float3(Plan,Height.x);
float3 Wall = abs(cross(ddx(P),ddy(P)));
Wall *= rsqrt(max(dot(Wall,Wall),1e-20));
float3 W = float3(Mask.rg,saturate(1-Mask.r-Mask.g));
float3 Square = Wall*Wall;
W = W*smoothstep(.24,.69,Wall)+.36*Square*Square;
W /= max(.001,W.x+W.y+W.z);
float Face = dot(W,float3(X.b,Y.b,Z.b));
float Flake = dot(W,float3(A.b,B.b,C.b));
float Grain = dot(W,float3(Fx,Fy,Fz));
float Crust = dot(W,float3(Rx,Ry,Rz));
float Stone = saturate(.5+1.18*(Face-.5)+.73*(Flake-.5)+.31*(Crust-.5)+.36*(Grain-.5)+.83*(Mask.b-.5));
float Type = round(Kind*3);
float Marker = (Type==1);
float Band = (Type==2);
float Mound = (Type==3);
float Stripe = .5+.5*sin(22*Height.x+15*Plan.x-8*Plan.y+1.23*Face+.34*Flake+.6*sin(17*Plan.x+4*Height.x));
float Moss = Mound*smoothstep(.55,.82,Mask.b+.61*(Face-.5)+.4*(Grain-.5)+.16*(Flake-.5));
// UV0.y is exported as 1 - local Y. Set two broken inclusions in one plane.
float2 Delta = float2(Plan.x+.258,Height.x-.39);
float D = min(length(Delta*float2(1,1.48)),length((Delta+float2(.068,.024))*float2(2.35,1.31)));
float Inclusion = Marker*(1-smoothstep(.85,1,Plan.y))*saturate(1.63-33*D
    +1.4*(Face-.5)+1.15*(Grain-.5));
"""
    tint = custom(mat, 'Fractured mineral and lichen', layers+"""
float3 Base = float3(.087,.062,.044);
Base = lerp(Base,float3(.045,.052,.056),Marker);
Base = lerp(Base,lerp(float3(.062,.039,.018),float3(.205,.131,.071),Stripe),Band);
Base = lerp(Base,lerp(float3(.074,.045,.028),float3(.086,.091,.019),Moss),Mound);
float Plate = smoothstep(.36,.47,Face+.074*(Crust-.5));
float Vein = smoothstep(.63,.685,Flake+.21*(Crust-.5));
float Pits = smoothstep(.27,.405,Grain+.26*(Flake-.5));
// Keep the long beds legible through the grain. Only the crater carries
// large dark clods with strong contrast from the vegetation between them.
float Fracture = 1-smoothstep(.15,.32,Face+.084*(Grain-.5));
float RockValue = .48+.14*Plate+Stone*(.51+.68*Stone);
RockValue = lerp(.98,RockValue,.63-.29*Band+.36*Mound);
float3 Rock = Base*RockValue*(1-.48*Fracture)*lerp(.58,1.0,Pits);
Rock += float3(.053,.054,.051)*Vein;
return lerp(Rock,float3(.228,.006,.516)*(.5+Grain),Inclusion);
""", inputs)
    rough = custom(mat, 'Pitted edges and granules', layers+"""
return clamp(.94-.37*Flake+.19*(Grain-.5)+.14*Moss-.36*Inclusion,.21,1);
""", inputs, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    spec = expr(unreal.MaterialExpressionConstant)
    spec.set_editor_property('r', .285)
    slope = custom(mat, 'Splitting planes and mineral relief', layers+"""
float2 U = (X.rg-.5)*W.x;
float2 V = (Y.rg-.5)*W.y;
float2 T = (Z.rg-.5)*W.z;
float2 J = (A.rg-.5)*W.x;
float2 K = (B.rg-.5)*W.y;
float2 L = (C.rg-.5)*W.z;
float3 Big = float3(V.x-.32*V.y+T.x,U.x+.35*U.y+T.y,-U.y-V.y);
float3 Fine = float3(K.x-.32*K.y+L.x-.44*L.y,J.x+.24*J.y+L.y+.44*L.x,
                     .24*J.x-J.y-.32*K.x-K.y);
return Big*(1.27-.35*Band)+Fine*1.35;
""", inputs)
    transform = expr(unreal.MaterialExpressionTransform)
    transform.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
    transform.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    assert mel.connect_material_expressions(slope, '', transform, '')
    normal = custom(mat, 'Fracture relief', 'return normalize(float3(Gradient.xy*1.42,1));',
                    [('Gradient', transform, '')])
    for node, channel in ((tint, prop.MP_BASE_COLOR), (normal, prop.MP_NORMAL),
                          (spec, prop.MP_SPECULAR), (rough, prop.MP_ROUGHNESS)):
        assert mel.connect_material_property(node, '', channel)
    material_weather_intent.exterior(mat, dict(authored_roof_weather.STONE, SurfacePorosity=.49,
                                               SurfaceWetDarkeningTarget=.72, SurfaceWetRoughnessTarget=.35))
    assert library.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat


def build():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing')
    material = None
    for asset in ASSETS:
        record = json.loads((SOURCE/(asset+'.provenance.json')).read_bytes())
        glb = check(record['export'], SOURCE/(asset+'.glb'))
        check(record['promotion'], SOURCE/(asset+'.mesh.json'))
        tile = check(record['surface'], SOURCE/record['surface']['atlas'])
        if not material:
            material = surface(unreal.AssetToolsHelpers.get_asset_tools(), tile)
        mesh = import_mesh(ROOT, asset, glb)
        editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
        # Discard only the importer's simple hulls, which bridge the gaps.
        # AcUtil::EnableCameraCollision uses complex triangles for queries.
        # AcCore resolves gameplay collision from native setup and BSP data.
        editor.remove_collisions(mesh)
        mesh.set_editor_property('static_materials', [unreal.StaticMaterial(
            material_interface=material, material_slot_name='DarkCrag')])
        install(mesh)
        for level in range(len(record['lod']['screen_sizes'])):
            # Projection in metres, without the wind pivots that need full precision.
            settings = editor.get_lod_build_settings(mesh, level)
            settings.use_full_precision_u_vs = False
            editor.set_lod_build_settings(mesh, level, settings)
            name = asset+(f'-lod{level}' if level else '')
            spec = json.loads((SOURCE/(name+'.provenance.json')).read_bytes())
            if editor.get_num_uv_channels(mesh, level) != 2 or mesh.get_num_triangles(level) != spec['geometry']['triangles']:
                raise RuntimeError('Lost topology or projection in '+name)
        assert unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False)
        unreal.log('DARK_CRAG_SAVED '+mesh.get_path_name())


build()
