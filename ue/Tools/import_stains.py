"""Import the stationary depth projections. Run in the editor with PIE stopped."""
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
from seasonal_vegetation_material import instance_position
from tree_mesh_import import import_mesh


ROOT = '/Game/Mattekar/Rendition/WorldArt/Stains'
SOURCE = Path(unreal.Paths.project_dir())/'SourceArt'/ROOT.removeprefix('/Game/')

# The dungeon shells opt out of decals. Project onto the first opaque hit inside
# a shallow closed box. The near faces only bound the pixel work. Scene and
# pixel depth are both along the view axis, so their ratio works at any FOV.
CONTACT = """
float3 P = Local + (Local-Eye)*((Background-Front)/max(.01,Front));
bool Wall = Tile.y < 0.;
float2 Slide = float2(P.x,Wall ? P.z : -P.y)*.01;
float2 St = float2(.5+Slide.x/abs(Tile.y),1.-(Slide.y-Size.y)/Size.x);
// Gap is positive behind the retail plane. Allow for relief on the new
// receiver but keep buried stains below it. Dimensions are in centimetres.
bool Low = !Wall && abs(Size.x-1.95)<.01;
bool Spray = Wall && Tile.y < -1.9;
float Gap = Wall ? -P.y-(Spray ? 34.92 : 10.) : -P.z-(Low ? 10. : 0.);
float Limit = Wall ? (Spray ? 8.2 : 7.6) : (Low ? 11.4 : 4.2);
float FrontLimit = Wall ? (Spray ? 1.9 : 2.8) : (Low ? 1.79 : 2.8);
float Falloff = 1.-smoothstep(.68,1.,max(Gap/Limit,-Gap/FrontLimit));
Falloff *= 1.-smoothstep(14.,20.,length(Eye)*.01/abs(Tile.y));
float3 Plane = cross(ddx(P),ddy(P));
float Facing = abs(Wall ? Plane.y : Plane.z)*rsqrt(max(1.e-12,dot(Plane,Plane)));
float Fade = saturate(min(min(St.x,St.y),min(1.-St.x,1.-St.y))*64.);
// Take derivatives before any lanes exit. Limit mip excursions at depth
// discontinuities so a stone edge cannot pull a neighbouring tile into view.
float2 Dx = clamp(ddx(St),-.04,.04);
float2 Dy = clamp(ddy(St),-.04,.04);
float Coverage = Fade*Falloff*smoothstep(.27,.76,Facing);
clip(Coverage-.004);
float Index = round(Tile.x);
float2 Page = float2(fmod(Index,4.),floor(Index*.25));
float2 Coord = .25*(Page+.03125+.9375*saturate(St));
float4 Film = Texture2DSampleGrad(Atlas,AtlasSampler,Coord,Dx*.234375,Dy*.234375);
Film.r *= Coverage;
// Skip the empty areas before shading the receiver.
clip(Film.r-.011);
return Film;
"""

# Linear atlas channels: coverage, wet core, pigment variation, meniscus.
COLOUR = """
float3 Dry = float3(.091,.009,.004);
float3 Deep = float3(.161,.006,.004);
if (round(Tile.x) == 4. || round(Tile.x) == 9. || round(Tile.x) == 13.) {
    Dry = float3(.066,.007,.059);
    Deep = float3(.193,.009,.216);
}
if (round(Tile.x) == 14.) {
    Dry = float3(.208,.019,.139);
    Deep = float3(.687,.034,.541);
}
if (round(Tile.x) == 12.) {
    Dry = float3(.134,.151,.187);
    Deep = float3(.256,.296,.354);
}
if (round(Tile.x) == 1.) {
    Dry = float3(.182,.007,.004);
    Deep = float3(.318,.008,.005);
}
float3 Dye = lerp(Dry,Deep,saturate(.17+Film.g));
float Grain = saturate(dot(Stone.rgb,float3(.87,1.91,.36)));
float Permeation = lerp(.47+.7*Grain,.86+.15*Grain,Film.g);
// Volume lighting keeps the cost independent of local light count. At
// grazing angles let the wet film scatter some light without adding emission.
float Grazing = 1.-saturate(abs(dot(ViewRay,Ground.xyz)));
float Sheen = Grazing*Grazing*Film.g*Film.g;
return Dye*(.40+1.19*Film.b)*Permeation+float3(.105,.089,.08)*Sheen;
"""

NORMAL = """
// Keep the stone grain but smooth it under the thicker, fresh liquid.
// A screen-space height gradient supplies a thin raised meniscus.
float3 Hit = -ViewRay*(Background/max(.04,dot(-ViewRay,ResolvedView.ViewForward)));
float3 X = ddx(Hit);
float3 Y = ddy(Hit);
float3 N = Ground.xyz;
float3 Face = cross(Y,X);
Face *= rsqrt(max(dot(Face,Face),1.e-10));
if (dot(Face,ViewRay)<0.) Face = -Face;
if (dot(N,N)<.25) N = Face;
float3 Base = normalize(lerp(N,Face,.035+.12*Film.g));
float3 A = cross(Y,Base);
float3 B = cross(Base,X);
float Det = dot(X,A);
float3 Lift = .11*(ddx(Film.a)*A+ddy(Film.a)*B);
float3 Grad = Lift*sign(Det)/max(abs(Det),.0001);
return normalize(Base-Grad*min(1.,.31*rsqrt(max(dot(Grad,Grad),1.e-6))));
"""


def master(tools, texture):
    name = 'M_Stain'
    library = unreal.EditorAssetLibrary
    material = (unreal.load_asset(ROOT+'/'+name) if library.does_asset_exist(ROOT+'/'+name)
                else tools.create_asset(name,ROOT,unreal.Material,unreal.MaterialFactoryNew()))
    clear_expressions(material)
    material.set_editor_property('blend_mode',unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('translucency_lighting_mode',
                                 unreal.TranslucencyLightingMode.TLM_SURFACE)
    material.set_editor_property('translucency_pass',unreal.MaterialTranslucencyPass.MTP_BEFORE_DOF)
    material.set_editor_property('used_with_instanced_static_meshes',True)
    material.set_editor_property('tangent_space_normal',False)
    editing = unreal.MaterialEditingLibrary
    prop = unreal.MaterialProperty
    kind = unreal.CustomMaterialOutputType

    def node(cls, **settings):
        obj = editing.create_material_expression(material,cls)
        for key,value in settings.items():
            obj.set_editor_property(key,value)
        return obj

    def output(channel,label,code,inputs,dims=kind.CMOT_FLOAT1):
        result = custom(material,label,code,inputs,dims)
        if not editing.connect_material_property(result,'',channel):
            raise RuntimeError('Cannot connect '+label)

    atlas = node(unreal.MaterialExpressionTextureObject,texture=texture,
                 sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    local = instance_position(material,node(unreal.MaterialExpressionWorldPosition),False,-500,0)
    eye = instance_position(material,node(unreal.MaterialExpressionCameraPositionWS),False,-500,250)
    tile = node(unreal.MaterialExpressionTextureCoordinate,coordinate_index=1)
    size = node(unreal.MaterialExpressionTextureCoordinate,coordinate_index=2)
    depth = node(unreal.MaterialExpressionSceneDepth)
    film = custom(material,'Project into stone',CONTACT,[
        ('Local',local,''),('Eye',eye,''),('Background',depth,''),
        ('Front',node(unreal.MaterialExpressionPixelDepth),''),('Tile',tile,''),
        ('Size',size,''),('Atlas',atlas,'')],kind.CMOT_FLOAT4)
    ground = node(unreal.MaterialExpressionSceneTexture,scene_texture_id=unreal.SceneTextureId.PPI_WORLD_NORMAL)
    stone = node(unreal.MaterialExpressionSceneTexture,scene_texture_id=unreal.SceneTextureId.PPI_BASE_COLOR)
    ray = node(unreal.MaterialExpressionCameraVectorWS)
    inputs = [('Film',film,''),('Tile',tile,'')]
    colour = inputs+[('Stone',stone,''),('ViewRay',ray,''),('Ground',ground,'')]
    output(prop.MP_BASE_COLOR,'Dried pigment and fresh liquid',COLOUR,colour,kind.CMOT_FLOAT3)
    output(prop.MP_NORMAL,'Stone relief and film edge',NORMAL,[
        ('Film',film,''),('Ground',ground,''),('Background',depth,''),('ViewRay',ray,'')
    ],kind.CMOT_FLOAT3)
    output(prop.MP_OPACITY,'Soak through to stone',"""
float Index = round(Tile.x);
// Densely atomised sprays need their pigment to survive mip filtering.
if (Index==7. || Index==8.) return saturate(2.16*Film.r)*.96;
if (Index==3. || Index==5. || Index==6. || Index==11.) return saturate(1.26*Film.r)*.94;
if (Index==1.) return saturate(1.14*Film.r)*.94;
if (Index==12.) return saturate(1.31*Film.r)*.9;
return Film.r*(.69+.19*Film.g);
""",inputs)
    output(prop.MP_ROUGHNESS,'Dry to wet','return lerp(.81,round(Tile.x)==12. ? .54 : .316,Film.g);',inputs)
    output(prop.MP_SPECULAR,'Wet glints','return .245+.156*Film.g;',inputs)
    material_weather_intent.clear(material)
    authored_roof_weather.compose_exterior(material,dict(response=authored_roof_weather.STONE,allow_snow=True,
                                                        snow_hides_overlay=True))
    editing.recompile_material(material)
    assert library.save_loaded_asset(material,False)
    return material


def build():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing')
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    atlas = SOURCE/'T_StainLayers.png'
    digest = hashlib.sha256(atlas.read_bytes()).hexdigest()
    task = unreal.AssetImportTask()
    task.filename = str(atlas)
    task.destination_path = ROOT
    task.automated = True
    task.replace_existing = True
    tools.import_asset_tasks([task])
    texture = unreal.load_asset(ROOT+'/'+atlas.stem)
    texture.set_editor_property('compression_settings',unreal.TextureCompressionSettings.TC_BC7)
    texture.set_editor_property('mip_gen_settings',unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    texture.set_editor_property('srgb',False)
    assert unreal.EditorAssetLibrary.save_loaded_asset(texture,False)
    material = master(tools,texture)
    for path in sorted(SOURCE.glob('stain-*.provenance.json')):
        record = json.loads(path.read_bytes())
        name = record['asset_id']
        glb = SOURCE/(name+'.glb')
        if (digest != record['surface']['atlas_sha256'] or
                hashlib.sha256(glb.read_bytes()).hexdigest()!=record['export']['sha256']):
            raise ValueError('Stain source mismatch '+name)
        mesh = import_mesh(ROOT,name,glb)
        editor.remove_collisions(mesh)
        mesh.set_editor_property('static_materials',[unreal.StaticMaterial(
            material_interface=material,material_slot_name='Stain')])
        mesh.set_editor_property('support_ray_tracing',False)
        settings = editor.get_lod_build_settings(mesh,0)
        settings.distance_field_resolution_scale = 0.
        settings.use_full_precision_u_vs = False
        editor.enable_section_cast_shadow(mesh,False,0,0)
        editor.set_lod_build_settings(mesh,0,settings)
        if editor.get_num_uv_channels(mesh,0)!=3 or mesh.get_num_triangles(0)!=12:
            raise RuntimeError('Invalid projection '+name)
        assert unreal.EditorAssetLibrary.save_loaded_asset(mesh,False)
        unreal.log('STAIN_SAVED '+name)


if __name__=='__main__':
    build()
