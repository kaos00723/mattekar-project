"""Import the seven sea ice chains outside PIE. Share the F11 rime tile."""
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
import precision_field
from snow_glint_graph import SNOW_SHADING_INCLUDE
from terrain_splat_season import WORLD_MPC, SEASON_THAW_INCLUDE
from temperate_conifer_authored_lods import install
from tree_mesh_import import import_mesh


ROOT = '/Game/Mattekar/Rendition/WorldArt/SeaIce'
SOURCE = Path(unreal.Paths.project_dir())/'SourceArt'/ROOT.removeprefix('/Game/')
ASSETS = ('berg-tower', 'berg-divide', 'berg-saddle', 'berg-rifts', 'floe-pan', 'floe-raft', 'floe-ridge')


def check(record, path):
    if hashlib.sha256(path.read_bytes()).hexdigest() != record['sha256']:
        raise ValueError('Ice source mismatch ' + str(path))
    return path


def surface(tools):
    texture = unreal.load_asset('/Game/Mattekar/Rendition/WorldArt/IceTrees/T_Rime')
    library = unreal.EditorAssetLibrary
    name = 'M_SeaIce'
    mat = (unreal.load_asset(ROOT+'/'+name) if library.does_asset_exist(ROOT+'/'+name)
           else tools.create_asset(name, ROOT, unreal.Material, unreal.MaterialFactoryNew()))
    clear_expressions(mat)
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_SUBSURFACE)
    mat.set_editor_property('used_with_instanced_static_meshes', True)
    mat.set_editor_property('dithered_lod_transition', True)
    mel = unreal.MaterialEditingLibrary
    prop = unreal.MaterialProperty

    def expr(cls, x=0, y=0):
        return mel.create_material_expression(mat, cls, x, y)

    color = expr(unreal.MaterialExpressionVertexColor)
    xy = expr(unreal.MaterialExpressionTextureCoordinate)
    height = expr(unreal.MaterialExpressionTextureCoordinate)
    height.set_editor_property('coordinate_index', 1)

    eye = expr(unreal.MaterialExpressionCameraVectorWS)
    view = expr(unreal.MaterialExpressionTransform)
    view.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
    view.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_INSTANCE)
    assert mel.connect_material_expressions(eye, '', view, '')
    grazing = expr(unreal.MaterialExpressionFresnel)
    grazing.set_editor_property('exponent', 2.25)
    grazing.set_editor_property('base_reflect_fraction', .02)

    def sample(label, code, extra=()):
        coords = custom(mat, label, code, [('XY', xy, ''), ('Z', height, ''), *extra],
                        unreal.CustomMaterialOutputType.CMOT_FLOAT2)
        node = expr(unreal.MaterialExpressionTextureSample)
        node.set_editor_property('texture', texture)
        node.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        assert mel.connect_material_expressions(coords, '', node, 'UVs')
        return node

    # The warped projection is independent of the height channel. Blend three faces even
    # across the cap. No horizontal-only detail on the steep skirt.
    x = sample('Side rime', 'return float2(XY.y,-Z.y)*.344;')
    y = sample('Front rime', 'return float2(XY.x,-Z.y)*.344+.33;')
    z = sample('Top rime', 'return XY*.344;')
    inner = sample('Air beneath the skin', """
float3 P = float3(XY,Z.y)-normalize(Eye)*(.31-.23*Mask.b);
return float2(.61*P.x-.54*P.y+.16*P.z, .18*P.y-.73*P.z);
""", [('Eye', view, ''), ('Mask', color, '')])
    # Site-scaled winter cover deepens the permanent snow above the wet lip.
    winter = expr(unreal.MaterialExpressionCollectionParameter)
    winter.set_editor_property('collection', unreal.load_asset(WORLD_MPC))
    winter.set_editor_property('parameter_name', 'SeasonWinter')
    absolute = precision_field.add_world_position_cm(expr, WORLD_MPC, -900, 0)
    bank = custom(mat, 'Winter accumulation', """
[branch] if (Winter <= 0) return 0;
float Site = AcSeasonSiteScale(-Position.y*.01, Position.z*.01-Height.x);
return saturate(Winter*Site)*AcSeasonThawRetention(WSSwizzle(LWCPosition,0,1),Site,Depth);
""", [('Position', absolute, ''), ('Winter', winter, ''), ('Height', height, ''),
      ('Depth', expr(unreal.MaterialExpressionPixelDepth), '')], unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    bank.set_editor_property('include_file_paths', [SEASON_THAW_INCLUDE])
    up = expr(unreal.MaterialExpressionConstant3Vector)
    up.set_editor_property('constant', unreal.LinearColor(0, 0, 1, 1))
    world = expr(unreal.MaterialExpressionTransform)
    world.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_TANGENT)
    world.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    assert mel.connect_material_expressions(up, '', world, '')
    # Cross the broad shell with a smaller, oblique second grain. The
    # three projections keep a constant scale even on the downhill face.
    sx = sample('Side grain', 'return float2(XY.y+.37*Z.y,Z.y-.37*XY.y)*1.47;')
    sy = sample('Front grain', 'return float2(XY.x-.37*Z.y,Z.y+.37*XY.x)*1.47;')
    sz = sample('Top grain', 'return float2(XY.x+.37*XY.y,XY.y-.37*XY.x)*1.47;')
    bed = sample('Faults in compressed snow', """
return float2(.105*XY.x-.136*XY.y, .083*Z.y+.027*XY.x+.017*XY.y);
""")
    wall = sample('Far wall of an internal split', """
float3 P = float3(XY,Z.y)-normalize(Eye)*(.028+.077*(1-Mask.b));
return float2(.105*P.x-.136*P.y, .083*P.z+.027*P.x+.017*P.y)+float2(.002,-.002);
""", [('Eye', view, ''), ('Mask', color, '')])
    inputs = [('Floe', color, 'A'), ('Wall', wall, ''), ('Bed', bed, ''), ('Layers', bed, 'A'), ('Sx', sx, ''), ('Sy', sy, ''), ('Sz', sz, ''),
              ('Gx', sx, 'A'), ('Gy', sy, 'A'), ('Gz', sz, 'A'),
              ('X', x, ''), ('Y', y, ''), ('Z', z, ''), ('Internal', inner, ''),
              ('Fx', x, 'A'), ('Fy', y, 'A'), ('Fz', z, 'A'), ('Mask', color, ''),
              ('Height', height, ''), ('Bank', bank, ''), ('Face', world, '')]
    layers = """
float3 W = float3(Mask.rg,saturate(1-Mask.r-Mask.g));
float Cloud = .44*dot(W,float3(Fx,Fy,Fz))+.56*Layers;
float Crust = dot(W,float3(Gx,Gy,Gz));
float Shell = dot(W,float3(X.b,Y.b,Z.b));
float Fault = max(0,Bed.b-.09)*smoothstep(.28,.62,Layers);
float Pocket = smoothstep(.42,.71,Crust+.31*(Layers-.5));
float InnerWall = max(0,Wall.b-.11)*smoothstep(.36,.59,Crust);
float Fracture = saturate((Shell-.093)*.21*Pocket+(Internal.b-.09)*.2+.93*Fault+.54*InnerWall);
float Air = saturate((Internal.b-.07)*1.94)*Pocket;
float Thin = saturate(Mask.b*1.25);
// Use the same metre coordinates at every LOD. Both static and generated
// origins sit at the water surface, including differently scaled copies.
float High = Height.x+.21*(Cloud-.5)+.125*(Crust-.5);
float Wet = (1-smoothstep(.02,.18,High))*smoothstep(-.12,.01,High);
float Spray = (1-smoothstep(.014,.076,abs(High-.047)))*smoothstep(.22,.61,Crust);
float Drift = Face.z+.89*(Cloud-.48)+.71*(Crust-.5)+.28*Bank;
// Wind clears the steep walls. Winter adds depth on ledges without
// bringing noisy dust all the way down a steep flank.
float Bench = smoothstep(.46,.83,Face.z+.16*Bank+.34*(Cloud-.49)+.11*(Crust-.5));
float Powder = lerp(Bench,smoothstep(.51,1.03,Drift),Floe)
    *smoothstep(.10,max(.14,.33+.53*(Crust-.5)),High);
"""
    tint = custom(mat, 'Fractures under the snow and spray', layers+"""
float Milk = smoothstep(.29,.72,Cloud+.14*Air)*(1-Thin);
float3 Ice = lerp(float3(.033,.153,.33),float3(.22,.51,.73),Thin);
Ice = lerp(Ice,float3(.49,.74,.81),Milk*.74);
Ice *= (.77+.44*Cloud)*(1-.25*Wet);
float Horizon = smoothstep(.025,.17,Edge)*(1-smoothstep(.17,.49,Edge));
Ice *= 1-Horizon*(.24+.23*Thin);
float Rim = smoothstep(.14,.52,Edge)*(.62+.22*Thin);
float Rime = saturate(.21*smoothstep(.46,.74,Cloud)+Fracture+.28*Air+Rim);
Ice = lerp(Ice,float3(.8,.94,1),saturate(Rime*(1-.54*Wet)+.92*Spray));
Ice = lerp(Ice,float3(.15,.69,.77),.72*(1-smoothstep(-.17,-.01,Height.x)));
float3 Snow = lerp(float3(.84,.94,1.),float3(1,1,1),Floe)*AcSnowAlbedo*(.94+.58*(Cloud-.5)+.89*(Crust-.5));
Snow = AcSnowShadeAlbedo(max(.04,Snow),Face,Powder,Parameters.CameraVector);
return lerp(Ice,Snow,Powder);
""", inputs+[('Edge', grazing, '')])
    tint.set_editor_property('include_file_paths', [SNOW_SHADING_INCLUDE])
    scatter = custom(mat, 'Scattered skylight', layers+"""
float3 Light = lerp(float3(.025,.18,.32),float3(.14,.35,.50),Thin);
Light = lerp(Light,float3(.52,.75,.84),saturate(.52*Fracture+.38*Air));
return lerp(Light*(1-.38*Wet),lerp(float3(.29,.38,.46),float3(.39,.38,.34),Floe)*(.72+.56*Crust),Powder);
""", inputs)
    density = custom(mat, 'Optical depth', layers+"""
return lerp(.63-.42*Thin,.86,Powder);
""", inputs, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    rough = custom(mat, 'Wet lip and powder', layers+"""
return lerp(lerp(.105+.24*Cloud+.13*Fracture+.21*smoothstep(.39,.72,Crust),.086+.19*Spray,Wet),.74+.13*Crust,Powder);
""", inputs, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    spec = expr(unreal.MaterialExpressionConstant)
    spec.set_editor_property('r', .5)
    slope = custom(mat, 'Rime relief', layers+"""
float2 A = (X.rg-.5)*W.x;
float2 B = (Y.rg-.5)*W.y;
float2 C = (Z.rg-.5)*W.z;
float2 U = (Sx.rg-.5)*W.x;
float2 V = (Sy.rg-.5)*W.y;
float2 T = (Sz.rg-.5)*W.z;
float3 GrainSlope = float3(V.x+.37*V.y+T.x-.37*T.y,U.x-.37*U.y+.37*T.x+T.y,
                           U.y+.37*U.x+V.y-.37*V.x);
return .85*float3(B.x+C.x,A.x+C.y,-A.y-B.y)+(.88+1.97*Powder)*GrainSlope;
""", inputs)
    transform = expr(unreal.MaterialExpressionTransform)
    transform.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
    transform.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    assert mel.connect_material_expressions(slope, '', transform, '')
    normal = custom(mat, 'Flaked rime', 'return normalize(float3(Gradient.xy,1));',
                    [('Gradient', transform, '')])
    for node, channel in ((tint, prop.MP_BASE_COLOR), (normal, prop.MP_NORMAL),
                          (scatter, prop.MP_SUBSURFACE_COLOR), (density, prop.MP_OPACITY),
                          (spec, prop.MP_SPECULAR), (rough, prop.MP_ROUGHNESS)):
        assert mel.connect_material_property(node, '', channel)
    material_weather_intent.clear(mat)
    response = dict(authored_roof_weather.STONE, SurfacePorosity=.1,
                    SurfaceWetDarkeningTarget=.91, SurfaceWetRoughnessTarget=.19)
    authored_roof_weather.compose_exterior(mat, dict(response=response, allow_snow=True))
    mel.recompile_material(mat)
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
        if not material:
            material = surface(unreal.AssetToolsHelpers.get_asset_tools())
        mesh = import_mesh(ROOT, asset, glb)
        editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
        # Discard only the importer's simple hulls, which bridge the clefts.
        # AcUtil::EnableCameraCollision uses complex triangles for queries.
        # AcCore resolves gameplay collision from native setup and BSP data.
        editor.remove_collisions(mesh)
        mesh.set_editor_property('static_materials', [unreal.StaticMaterial(
            material_interface=material, material_slot_name='Ice')])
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
        unreal.log('SEA_ICE_SAVED '+mesh.get_path_name())


build()
