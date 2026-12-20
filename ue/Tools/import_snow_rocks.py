"""Import permanently snowcapped schist boulders outside PIE."""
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


ROOT = '/Game/Mattekar/Rendition/WorldArt/SnowRocks'
SOURCE = Path(unreal.Paths.project_dir())/'SourceArt'/ROOT.removeprefix('/Game/')
ASSETS = ('snow-crag-pair', 'snow-crag', 'floe-crag-pair', 'floe-bluff-pair', 'floe-crag')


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
    name = 'M_SnowRocks'
    mat = (unreal.load_asset(ROOT+'/'+name) if library.does_asset_exist(ROOT+'/'+name)
           else tools.create_asset(name, ROOT, unreal.Material, unreal.MaterialFactoryNew()))
    clear_expressions(mat)
    mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_SUBSURFACE)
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
              ('Mask', color, ''), ('Small', color, 'A'), ('Height', height, ''), ('Plan', xy, '')]
    # A projected axis almost tangent to a triangle stretches pits into
    # stripes. Fade it at grazing incidence and keep smooth weights elsewhere.
    # Anchor the crown and the gaps in the drift in local metres at every LOD.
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
float H = Height.x*lerp(1,2.174,Small);
float Phase = H+.115*sin(2.33*Plan.x-1.68*Plan.y)+.113*sin(1.5*Plan.x+1.2*Plan.y+1.7*H);
float Base = saturate((1.03-Phase)*1.32);
float Pocket = sin(1.76*Plan.y+.96*Plan.x)+.63*sin(2.04*Plan.x-1.37*Plan.y+.75);
float Spur = saturate(.25+.83*Pocket-.38*Small);
float Fall = smoothstep(.38,1.05,-Pocket);
float Top = saturate((Phase-2.57+.28*Fall+.12*Spur)*1.94+.22);
float Bank = saturate(.95-abs(Phase-1.91-.14*Pocket)*1.98)*Spur;
float Spill = saturate(.92-abs(Phase-1.85)*1.67)*Fall*(1-.68*Small);
float Hold = max(max(Base,Top),max(Bank,Spill));
float Drift = lerp(Hold,Height.y,.13)+.49*(Face-.5)+.21*(Flake-.5)+.12*(Grain-.5);
float Snow = smoothstep(.25,.64,Drift);
float Lip = 4*Snow*(1-Snow);
float Ground = 1-smoothstep(.075,.72,Height.x*(1+.68*Small));
float Sugar = saturate(.5+1.83*(Grain-.5)+.54*(Flake-.5)+.85*(Crust-.5));
"""
    tint = custom(mat, 'Schist under wind crust', layers+"""
float3 Mica = lerp(float3(.067,.086,.126),float3(.189,.226,.285),smoothstep(.18,.79,Mask.b));
float Plate = smoothstep(.435,.485,Face+.074*(Crust-.5));
float Vein = smoothstep(.59,.625,Flake+.21*(Crust-.5));
float Pits = smoothstep(.27,.405,Grain+.26*(Flake-.5));
float3 Rock = Mica*(.25+.21*Plate+Stone*(.57+1.27*Stone));
Rock = Rock*lerp(.48,1.0,Pits)+float3(.138,.127,.117)*Vein;
float3 Bed = lerp(float3(.74,.806,.905),float3(.637,.613,.587),Ground);
float Furrow = smoothstep(.04,.24,.5-.39*Crust-.61*Flake);
float3 Powder = Bed*(.55+.60*Sugar+.25*Face-(.18+.47*Ground)*Furrow);
float3 Rim = lerp(float3(.045,.24,.39),float3(.13,.52,.73),Flake);
return lerp(lerp(Rock,Powder,Snow),Rim,Lip*(.56-.35*Ground));
""", inputs)
    scatter = custom(mat, 'Shallow ice below cornices', layers+"""
float3 DriftLight = lerp(float3(.245,.335,.465),float3(.384,.386,.383),Ground);
return Snow*DriftLight*(.55+.79*Sugar)*lerp(1,.68,Ground)+Lip*(1-Ground)*float3(.012,.133,.26);
""", inputs)
    density = custom(mat, 'Opaque wall and scattering snow', layers+"""
return 1-.29*Snow-.19*Lip*(1-Ground);
""", inputs, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    rough = custom(mat, 'Weathered cleavage and snow grains', layers+"""
return clamp(lerp(.96-.37*Flake,.655+.28*Sugar,Snow)-.32*Lip*(1-Ground),.28,1);
""", inputs, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    spec = expr(unreal.MaterialExpressionConstant)
    spec.set_editor_property('r', .285)
    slope = custom(mat, 'Splitting planes and frost relief', layers+"""
float2 U = (X.rg-.5)*W.x;
float2 V = (Y.rg-.5)*W.y;
float2 T = (Z.rg-.5)*W.z;
float2 J = (A.rg-.5)*W.x;
float2 K = (B.rg-.5)*W.y;
float2 L = (C.rg-.5)*W.z;
float3 Big = float3(V.x-.32*V.y+T.x,U.x+.35*U.y+T.y,-U.y-V.y);
float3 Fine = float3(K.x-.32*K.y+L.x-.44*L.y,J.x+.24*J.y+L.y+.44*L.x,
                     .24*J.x-J.y-.32*K.x-K.y);
return Big*lerp(1.49,.52+.42*Ground,Snow)+Fine*lerp(1.39,1.08,Snow);
""", inputs)
    transform = expr(unreal.MaterialExpressionTransform)
    transform.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
    transform.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    assert mel.connect_material_expressions(slope, '', transform, '')
    normal = custom(mat, 'Schist and granular drift', 'return normalize(float3(Gradient.xy*1.42,1));',
                    [('Gradient', transform, '')])
    for node, channel in ((tint, prop.MP_BASE_COLOR), (normal, prop.MP_NORMAL),
                          (scatter, prop.MP_SUBSURFACE_COLOR), (density, prop.MP_OPACITY),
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
            material_interface=material, material_slot_name='SnowRock')])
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
        unreal.log('SNOW_ROCK_SAVED '+mesh.get_path_name())


build()
