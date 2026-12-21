"""Import six permanently frozen ice formations outside PIE."""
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
from surface_weather_graph import AC_DISSOLVE_DITHER_HLSL
from terrain_splat_season import WORLD_MPC, SEASON_THAW_INCLUDE
from temperate_conifer_authored_lods import install
from tree_mesh_import import import_mesh


ROOT = '/Game/Mattekar/Rendition/WorldArt/IceTrees'
SOURCE = Path(unreal.Paths.project_dir())/'SourceArt'/ROOT.removeprefix('/Game/')
ASSETS = ('ice-cleft', 'ice-sail', 'ice-ledge', 'ice-antler', 'ice-sail-floe', 'ice-antler-floe')


def check(record, path):
    if hashlib.sha256(path.read_bytes()).hexdigest() != record['sha256']:
        raise ValueError('Ice source mismatch ' + str(path))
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
    name = 'M_IceTrees'
    mat = (unreal.load_asset(ROOT+'/'+name) if library.does_asset_exist(ROOT+'/'+name)
           else tools.create_asset(name, ROOT, unreal.Material, unreal.MaterialFactoryNew()))
    clear_expressions(mat)
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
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

    # UV0 and UV1.x reconstruct local metres. Blend three faces even
    # through the drift. No horizontal-only detail on the steep skirt.
    x = sample('Side rime', 'return float2(XY.y,-Z.x)*.344;')
    y = sample('Front rime', 'return float2(XY.x,-Z.x)*.344+.33;')
    z = sample('Top rime', 'return XY*.344;')
    inner = sample('Air beneath the skin', """
float3 P = float3(XY,Z.x)-normalize(Eye)*(.19-.17*Mask.b);
return float2(.61*P.x-.54*P.y+.16*P.z, .18*P.y-.73*P.z);
""", [('Eye', view, ''), ('Mask', color, '')])
    fine = sample('Frozen runnels', """
return float2(3.83*XY.x-2.92*XY.y, .15*XY.y-.51*Z.x);
""")
    # The terrain's winter cover is independent of storm accumulation.
    # Carry thaw through the apron, leaving polished ice on bare ground.
    winter = expr(unreal.MaterialExpressionCollectionParameter)
    winter.set_editor_property('collection', unreal.load_asset(WORLD_MPC))
    winter.set_editor_property('parameter_name', 'SeasonWinter')
    absolute = precision_field.add_world_position_cm(expr, WORLD_MPC, -900, 0)
    # Scenery slots 0 and 1 are the weather history. AppendIceGround
    # supplies the ground point and the slope out to each side. Standalone
    # meshes have no such data and keep a solid foot.
    ground = []
    for index, name in enumerate(('East', 'South', 'Level', 'Right', 'Left', 'Forward', 'Back'), 2):
        value = expr(unreal.MaterialExpressionPerInstanceCustomData)
        value.set_editor_property('data_index', index)
        value.set_editor_property('const_default_value', 0)
        ground.append((name, value, ''))
    clearance = custom(mat, 'Height over the terrain in cm', """
if (East == 0 && South == 0 && Level == 0) return 1000;
float3 P = Position-float3(East,South,Level);
float2 Slope = float2(P.x>0 ? Right : -Left,P.y>0 ? Forward : -Back);
return P.z-dot(P.xy,Slope);
""", [('Position', absolute, ''), *ground], unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    # Ease the winter drift onto the local slope without moving the
    # buried underside or the stem. Both endpoints have zero offset.
    settle = custom(mat, 'Low drift above the slope', """
float H = clamp(Distance,0.,85.);
float Weight = 1.-smoothstep(0.,85.,H);
return float3(0,0,-.68*H*Weight*Winter);
""", [('Distance', clearance, ''), ('Winter', winter, '')])
    assert mel.connect_material_property(settle, '', prop.MP_WORLD_POSITION_OFFSET)
    slope_world = custom(mat, 'Terrain normal under the drift', """
float2 D = Position.xy-float2(East,South);
float2 Slope = lerp(-float2(Left,Back),float2(Right,Forward),smoothstep(-22.,22.,D));
return normalize(float3(-Slope,1));
""", [('Position', absolute, ''), *ground])
    # Only the intersection fades. The shoulders and upper faces retain
    # full coverage in every frame, including when temporal AA is disabled.
    coverage = custom(mat, 'Snow and bare ice contact', """
[branch] if (Distance >= 26.) return 1;
float Breakup = AcWorldValueNoise2(WSSwizzle(LWCPosition,0,1),14.,81.);
return smoothstep(-1.,lerp(12.+14.*Breakup,7.+14.*Breakup,Winter),Distance);
""", [('Distance', clearance, ''), ('Position', absolute, ''), ('Winter', winter, '')], unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    coverage.set_editor_property('include_file_paths', [precision_field.INCLUDE])
    mask = custom(mat, 'Feather only at grade', AC_DISSOLVE_DITHER_HLSL, [('Coverage', coverage, '')],
                  unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    # Keep the hidden underside from casting a solid outline through the
    # thinning edge. The upper sculpture still casts its normal shadow.
    shadow = custom(mat, 'Lift shadow off the feathered edge', 'return step(lerp(29.,65.,Winter), Distance);',
                    [('Distance', clearance, ''), ('Winter', winter, '')], unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    cut = expr(unreal.MaterialExpressionShadowReplace)
    assert mel.connect_material_expressions(mask, '', cut, 'Default')
    assert mel.connect_material_expressions(shadow, '', cut, 'Shadow')
    assert mel.connect_material_property(cut, '', prop.MP_OPACITY_MASK)
    bank = custom(mat, 'Settled snow at the ice foot', """
[branch] if (Winter <= 0 || Height.y <= 0) return 0;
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
    # Use the terrain's world field for wind-packed snow, with
    # axis weights from the smooth world normal for steep cuts.
    grain = custom(mat, 'Wind crust at the contact', """
[branch] if (Cover <= 0) return float2(.5,.5);
FWSVector2 XY = WSSwizzle(LWCPosition,0,1);
float Broad = .5+AcSeasonFineGrain(XY);
float3 W = Face*Face;
float3 Speck = float3(AcWorldValueNoise2(WSSwizzle(LWCPosition,1,2),1.35,59.),
                      AcWorldValueNoise2(WSSwizzle(LWCPosition,0,2),1.35,57.),
                      AcWorldValueNoise2(XY,1.35,65.));
float Fade = 1-smoothstep(1300.,4200.,Depth);
return float2(Broad,.5+dot(normalize(W),Speck-.5)*Fade);
""", [('Position', absolute, ''), ('Cover', bank, ''), ('Face', world, ''),
      ('Depth', expr(unreal.MaterialExpressionPixelDepth), '')], unreal.CustomMaterialOutputType.CMOT_FLOAT2)
    grain.set_editor_property('include_file_paths', [SEASON_THAW_INCLUDE])
    crust = custom(mat, 'Broken crust on the apron', """
[branch] if (Cover <= 0 || Distance >= 115.) return .5;
FWSVector2 XY = WSSwizzle(LWCPosition,0,1);
FWSVector2 XZ = WSSwizzle(LWCPosition,0,2);
FWSVector2 YZ = WSSwizzle(LWCPosition,1,2);
float3 W = normalize(Face*Face);
float Sheets = .5+dot(W,float3(AcWorldValueNoise2(YZ,12.,25.),
    AcWorldValueNoise2(XZ,12.,24.),AcWorldValueNoise2(XY,12.,23.))-.5);
float Shards = .5+dot(W,float3(AcWorldValueNoise2(YZ,4.,33.),
    AcWorldValueNoise2(XZ,4.,32.),AcWorldValueNoise2(XY,4.,31.))-.5);
float Terrain = .9*(AcWorldValueNoise2(XY,640.,59.)-.5);
return .5+.21*Terrain+.35*(Sheets-.5)+.63*(Shards-.5);
""", [('Position', absolute, ''), ('Cover', bank, ''), ('Distance', clearance, ''), ('Face', world, '')],
                   unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    crust.set_editor_property('include_file_paths', [precision_field.INCLUDE])
    # Cross the broad shell with a smaller, oblique second grain. The
    # three projections keep a constant scale even on the downhill face.
    sx = sample('Side grain', 'return float2(XY.y+.37*Z.x,Z.x-.37*XY.y)*1.47;')
    sy = sample('Front grain', 'return float2(XY.x-.37*Z.x,Z.x+.37*XY.x)*1.47;')
    sz = sample('Top grain', 'return float2(XY.x+.37*XY.y,XY.y-.37*XY.x)*1.47;')
    inputs = [('Clearance', clearance, ''), ('Sheets', crust, ''), ('Wind', grain, ''), ('Sx', sx, ''), ('Sy', sy, ''), ('Sz', sz, ''),
              ('Gx', sx, 'A'), ('Gy', sy, 'A'), ('Gz', sz, 'A'),
              ('Fine', fine, ''), ('Grain', fine, 'A'), ('X', x, ''), ('Y', y, ''), ('Z', z, ''), ('Internal', inner, ''),
              ('Fx', x, 'A'), ('Fy', y, 'A'), ('Fz', z, 'A'), ('Mask', color, ''),
              ('Pendant', color, 'A'), ('Height', height, ''), ('Bank', bank, ''), ('Face', world, '')]
    layers = """
float3 W = float3(Mask.rg,saturate(1-Mask.r-Mask.g));
float Cloud = dot(W,float3(Fx,Fy,Fz));
float Crust = dot(W,float3(Gx,Gy,Gz));
float Shell = dot(W,float3(X.b,Y.b,Z.b));
float Fracture = saturate((Shell-.093)*1.75+(Internal.b-.09)*1.34);
float Air = saturate((Internal.b-.07)*2.6);
float Tip = smoothstep(.01,.85,Pendant);
float FineFlow = saturate(.5+1.65*(Grain-.5)+.5*(Fine.b-.08));
float Frost = smoothstep(.31,.88,Face.z+.64*(Cloud-.46));
float Veil = smoothstep(.47,.78,Cloud);
float Powder = Bank*smoothstep(.02,.96,Height.y+.65*(Cloud-.48)+.52*(Wind.x-.5)+.22*(Wind.y-.5));
float Apron = 1-smoothstep(52.,115.,Clearance);
float Foot = 1-smoothstep(6.,48.+28.*Wind.x,Clearance);
float Thin = saturate(Mask.b*1.12+.19*Tip);
"""
    tint = custom(mat, 'Glacial core and polished lip', layers+"""
// A dark band inside the glint suggests the reflected horizon through
// clear edges. The milky heart breaks up behind the outer fissures.
float Milk = smoothstep(.28,.7,Cloud+.14*Air)*(1-Thin);
float3 Body = lerp(float3(.014,.095,.23),float3(.13,.40,.56),Thin);
Body = lerp(Body,float3(.49,.74,.81),Milk*.64);
Body *= .75+.52*Cloud;
float3 Run = lerp(float3(.012,.047,.11),float3(.52,.75,.88),smoothstep(.27,.91,FineFlow));
float3 Ice = lerp(Body,Run,Tip*.94);
float Spine = 1-smoothstep(.001,.047,Edge);
Ice *= 1-.76*Spine*Tip;
float Horizon = smoothstep(.025,.17,Edge)*(1-smoothstep(.17,.49,Edge));
Ice *= 1-Horizon*(.44+.41*Thin);
float Rim = smoothstep(.13,.45,Edge)*(.8+.2*Thin);
// A narrow return from the far wall inside the glassy lower edge.
float Highlight = saturate(1-abs(Edge-.057)*39)*Thin;
Rim += Highlight*(.36+.64*Tip)*(.57+.74*FineFlow);
float Cuts = (.9*Fracture+.32*Air)*(1-.96*Tip);
float Rime = saturate(.68*Frost+.1*Veil+Cuts+Rim);
Ice = lerp(Ice,float3(.82,.95,1),Rime);
float3 Snow = AcSnowAlbedo*(1.0+.21*(Wind.x-.5)+(.67-.27*Foot)*(Wind.y-.5)
    +.24*(Crust-.5)+Apron*(Sheets-.5));
float3 Bed = normalize(lerp(Face,GroundFace,Foot));
Snow = AcSnowShadeAlbedo(max(.04,Snow),Bed,Powder,Parameters.CameraVector);
Snow *= lerp(float3(1.09,1.025,.96),float3(.66,.69,.73),Foot);
return lerp(Ice,Snow,Powder);
""", inputs+[('Edge', grazing, ''), ('GroundFace', slope_world, '')])
    tint.set_editor_property('include_file_paths', [SNOW_SHADING_INCLUDE])
    scatter = custom(mat, 'Scattered skylight', layers+"""
float3 Light = lerp(float3(.025,.18,.32),float3(.14,.35,.50),Thin)*(1-.53*Tip);
Light = lerp(Light,float3(.52,.75,.84),saturate(.62*Frost+(.52*Fracture+.38*Air)*(1-.94*Tip)));
return lerp(Light,float3(.39,.38,.34)*max(.1,.71+.65*Wind.y+.52*Apron*(Sheets-.5)),Powder);
""", inputs)
    density = custom(mat, 'Optical depth', layers+"""
return lerp(.56-.42*Thin+.13*Frost,.83,Powder);
""", inputs, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    rough = custom(mat, 'Polished channels and frost', layers+"""
float SmoothIce = .092+.12*Veil+.36*Frost+.065*Fracture+.066*Tip*FineFlow;
return lerp(SmoothIce,lerp(.75+.13*Cloud,.70,Foot),Powder);
""", inputs, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    spec = expr(unreal.MaterialExpressionConstant)
    spec.set_editor_property('r', .5)
    slope = custom(mat, 'Rime relief', layers+"""
float2 A = (X.rg-.5)*W.x;
float2 B = (Y.rg-.5)*W.y;
float2 C = (Z.rg-.5)*W.z;
float2 D = Fine.rg-.5;
float3 Ripple = float3(D.x,-.76*D.x+.04*D.y,-.13*D.y);
float2 U = (Sx.rg-.5)*W.x;
float2 V = (Sy.rg-.5)*W.y;
float2 T = (Sz.rg-.5)*W.z;
float3 GrainSlope = float3(V.x+.37*V.y+T.x-.37*T.y,U.x-.37*U.y+.37*T.x+T.y,
                           U.y+.37*U.x+V.y-.37*V.x);
return (.71+.45*Frost)*float3(B.x+C.x,A.x+C.y,-A.y-B.y)
       + .81*Tip*Ripple+2.05*Powder*GrainSlope;
""", inputs)
    transform = expr(unreal.MaterialExpressionTransform)
    transform.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
    transform.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    assert mel.connect_material_expressions(slope, '', transform, '')
    terrain = expr(unreal.MaterialExpressionTransform)
    terrain.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
    terrain.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    assert mel.connect_material_expressions(slope_world, '', terrain, '')
    normal = custom(mat, 'Chipped ice and shallow snow', """
float Weight = Cover*(1.-smoothstep(6.,48.+28.*Wind.x,Distance));
return normalize(lerp(float3(0,0,1),Ground,Weight)+float3(Gradient.xy*(1.42-.92*Weight),0));
""", [('Gradient', transform, ''), ('Ground', terrain, ''), ('Wind', grain, ''), ('Cover', bank, ''), ('Distance', clearance, '')])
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
        unreal.log('ICE_FORM_SAVED '+mesh.get_path_name())


build()
