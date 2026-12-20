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

    # The first three projections follow the shell in metres. Inclusions
    # sit behind it, with a small view-dependent offset in instance space.
    x = sample('Side rime', 'return float2(XY.y,-Z.x*.79)*.52;')
    y = sample('Front rime', 'return float2(XY.x,-Z.x*.79)*.52+.33;')
    z = sample('Top rime', 'return XY*.52;')
    inner = sample('Air beneath the skin', """
float3 P = float3(XY,Z.x)-normalize(Eye)*(.127-.108*Mask.b);
return float2(.81*P.x-.72*P.y+.22*P.z, .18*P.y-.87*P.z);
""", [('Eye', view, ''), ('Mask', color, '')])
    # An extra projection of the same BC7 tile. Keep the slow vertical
    # axis on the icicles and use finer, granular detail down in the snow.
    fine = sample('Frozen runnels and wind crust', """
float2 Drift = float2(XY.x+.58*XY.y,XY.y-.58*XY.x)*2.45;
float2 Run = float2(4.83*XY.x-3.92*XY.y, .15*XY.y-.33*Z.x);
return lerp(Drift,Run,smoothstep(0,.02,DropMask));
""", [('DropMask', color, 'A')])
    inputs = [('Fine', fine, ''), ('Grain', fine, 'A'), ('X', x, ''), ('Y', y, ''), ('Z', z, ''), ('Internal', inner, ''),
              ('Fx', x, 'A'), ('Fy', y, 'A'), ('Fz', z, 'A'), ('Mask', color, ''),
              ('Pendant', color, 'A'), ('Height', height, '')]
    layers = """
float3 W = float3(Mask.rg,saturate(1-Mask.r-Mask.g));
float Cloud = dot(W,float3(Fx,Fy,Fz));
float Shell = dot(W,float3(X.b,Y.b,Z.b));
float Fracture = saturate(1.83*(Shell-.185)+.9*(Internal.b-.21));
float Flow = saturate(.5+1.52*(Grain-.5)+.56*(Fine.b-.24));
float Air = saturate((Internal.b-.26)*2.18+1.12*(Shell-.26));
float Tip = smoothstep(.02,.98,Pendant);
float Crust = saturate(.5+1.26*(Grain-.5)+.85*(Fine.b-.21));
float Powder = smoothstep(-.09,1.03,Height.y+.43*(Cloud-.52)+.19*(Crust-.5)+.15*Fracture);
float Contact = Powder*(1-smoothstep(.0,1.48,Height.x));
float Veil = smoothstep(.36,.86,Cloud+.12*(Internal.b-.25));
"""
    tint = custom(mat, 'Blue heart and trapped air', layers+"""
float Thin = saturate(Mask.b*.9+.42*Edge+.21*Veil);
float3 Core = lerp(float3(.014,.126,.385),float3(.096,.46,.79),Thin);
Core *= .67+.58*Cloud+.34*Internal.b;
float3 Run = lerp(float3(.095,.246,.50),float3(.49,.72,.89),Flow);
float3 Clear = lerp(Core,Run,Tip*.88);
float Rime = saturate(.17*Veil+.53*Fracture+.31*Edge);
float3 Ice = lerp(Clear,float3(.65,.89,1),saturate(Rime+Air*Tip*.29));
float3 Snow = lerp(float3(.62,.73,.85),float3(.676,.647,.604),Contact);
Snow *= .62+.17*Cloud+.49*Crust;
return lerp(Ice,Snow,Powder*.96);
""", inputs+[('Edge', grazing, '')])
    # Opaque subsurface scattering carries blue skylight through the
    # thinner sheets. Snow and the thick base absorb more light.
    scatter = custom(mat, 'Blue internal scattering', layers+"""
float Clarity = saturate(.76*Mask.b+.28*Fracture+.21*Veil);
float3 Deep = lerp(float3(.009,.137,.49),float3(.047,.39,.74),Clarity);
float3 Drop = lerp(float3(.098,.205,.45),float3(.232,.368,.63),Flow);
float3 Snow = lerp(float3(.24,.37,.56),float3(.39,.408,.42),Contact);
return lerp(lerp(Deep,Drop,Tip),Snow*(.71+.5*Crust),Powder);
""", inputs)
    density = custom(mat, 'Optical depth', layers+"""
return lerp(.36-.24*Mask.b+Tip*(.115+.145*(1-Flow)),.69,Powder);
""", inputs, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    rough = custom(mat, 'Polished channels and frost', layers+"""
float SmoothIce = lerp(.139+.31*Veil+.085*Fracture,.155+.27*Flow+.105*Air,Tip);
return lerp(SmoothIce,.64+.29*Crust,Powder);
""", inputs, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    spec = expr(unreal.MaterialExpressionConstant)
    spec.set_editor_property('r', .34)
    slope = custom(mat, 'Rime relief', layers+"""
float2 A = (X.rg-.5)*W.x;
float2 B = (Y.rg-.5)*W.y;
float2 C = (Z.rg-.5)*W.z;
float2 D = Fine.rg-.5;
float3 Ripple = float3(D.x,-.81*D.x+.06*D.y,-.075*D.y);
float3 GrainSlope = float3(D.x-.58*D.y,.58*D.x+D.y,0);
return (.75+.41*Veil)*float3(B.x+C.x,A.x+C.y,-.79*(A.y+B.y))
       + .92*Tip*Ripple+1.64*Powder*GrainSlope;
""", inputs)
    transform = expr(unreal.MaterialExpressionTransform)
    transform.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
    transform.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    assert mel.connect_material_expressions(slope, '', transform, '')
    normal = custom(mat, 'Chipped ice', 'return normalize(float3(Gradient.xy*1.42,1));',
                    [('Gradient', transform, '')])
    for node, channel in ((tint, prop.MP_BASE_COLOR), (normal, prop.MP_NORMAL),
                          (scatter, prop.MP_SUBSURFACE_COLOR), (density, prop.MP_OPACITY),
                          (spec, prop.MP_SPECULAR), (rough, prop.MP_ROUGHNESS)):
        assert mel.connect_material_property(node, '', channel)
    material_weather_intent.exterior(mat, dict(authored_roof_weather.STONE, SurfacePorosity=.1,
                                               SurfaceWetDarkeningTarget=.91, SurfaceWetRoughnessTarget=.19))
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
