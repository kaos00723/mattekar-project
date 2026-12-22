"""Import the stationary depth projections. Run in the editor with PIE stopped."""
import hashlib
import json
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from autumn_birch_material import custom
import authored_roof_weather
import authored_surface_tiers
from material_graph_edit import clear_expressions
import material_weather_intent
from seasonal_vegetation_material import instance_position
from tree_mesh_import import import_mesh


ROOT = '/Game/Mattekar/Rendition/WorldArt/WallMurals'
SOURCE = Path(unreal.Paths.project_dir())/'SourceArt'/ROOT.removeprefix('/Game/')

# The shells opt out of decals. Bound the paint to the first opaque receiver.
# The card can face either way. A positive gap is behind the card as seen
# from the room. Allow a few cm in front for raised masonry on dressed walls.
CONTACT = """
float3 P = Local + (Local-Eye)*((Background-Front)/max(.01,Front));
float2 St = .5 + float2(P.x,-P.z)*.01/Dimensions;
float Gap = (Mount.x*100.-P.y)*sign(Eye.y-Mount.x*100.);
float Left = Mount.y > .5 ? .5 : 0.;
float Inside = min(min(St.x-Left,St.y),min(1.-St.x,1.-St.y));
float DepthMask = min(39.-Gap,Gap+7.);
// Derivatives must be taken before discarding the neighbours of a wall hit.
float3 Plane = cross(ddx(P),ddy(P));
// An explicit gradient skips the mip bias that upscaled frames give every other texture.
float2 Dx = clamp(ddx(St)*View.MaterialTextureDerivativeMultiply,-.04,.04);
float2 Dy = clamp(ddy(St)*View.MaterialTextureDerivativeMultiply,-.04,.04);
clip(min(Inside,DepthMask));
float Parallel = Plane.y*Plane.y / max(1.e-12,dot(Plane,Plane));
clip(Parallel-.46);
float4 Pigment = Texture2DSampleGrad(Paint,PaintSampler,St,Dx,Dy);
// Base colour keeps the joint shading registered at every viewing angle.
// The paintings carry their own stone ground, so little of the wall's colour comes through.
float Value = saturate(dot(Stone.rgb,float3(.86,2.45,.27)));
Pigment.rgb *= 1.02 + .3*Value;
Pigment.a *= (.93+.05*Value)*saturate(.25*DepthMask)*saturate(2.4*(Parallel-.46));
return Pigment;
"""


def master(tools, texture, *, dungeon=False):
    name = 'M_MuralDungeon' if dungeon else 'M_Mural'
    library = unreal.EditorAssetLibrary
    material = (unreal.load_asset(ROOT+'/'+name) if library.does_asset_exist(ROOT+'/'+name)
                else tools.create_asset(name,ROOT,unreal.Material,unreal.MaterialFactoryNew()))
    clear_expressions(material)
    material.set_editor_property('blend_mode',unreal.BlendMode.BLEND_TRANSLUCENT)
    # The coarse light volume lets sunlight through the roof of a building.
    # In sunless dungeons it is right, and cheaper than the forward pass.
    lighting = unreal.TranslucencyLightingMode
    material.set_editor_property('translucency_lighting_mode',
                                 lighting.TLM_VOLUMETRIC_PER_VERTEX_DIRECTIONAL if dungeon
                                 else lighting.TLM_SURFACE_PER_PIXEL_LIGHTING)
    material.set_editor_property('translucency_directional_lighting_intensity',1.)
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
        return result

    atlas = node(unreal.MaterialExpressionTextureObjectParameter,texture=texture,parameter_name="Pigment",
                 sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    local = instance_position(material,node(unreal.MaterialExpressionWorldPosition),False,-500,0)
    eye = instance_position(material,node(unreal.MaterialExpressionCameraPositionWS),False,-500,250)
    tile = node(unreal.MaterialExpressionTextureCoordinate,coordinate_index=1)
    size = node(unreal.MaterialExpressionTextureCoordinate,coordinate_index=2)
    depth = node(unreal.MaterialExpressionSceneDepth)
    stone = node(unreal.MaterialExpressionSceneTexture,scene_texture_id=unreal.SceneTextureId.PPI_BASE_COLOR)
    film = custom(material,'Project into stone',CONTACT,[
        ('Local',local,''),('Eye',eye,''),('Background',depth,''),
        ('Front',node(unreal.MaterialExpressionPixelDepth),''),('Dimensions',tile,''),
        ('Mount',size,''),('Stone',stone,''),('Paint',atlas,'')],kind.CMOT_FLOAT4)
    ground = node(unreal.MaterialExpressionSceneTexture,scene_texture_id=unreal.SceneTextureId.PPI_WORLD_NORMAL)
    output(prop.MP_BASE_COLOR,'Mineral pigment','return Film.rgb;',[('Film',film,'')],kind.CMOT_FLOAT3)
    relief = output(prop.MP_NORMAL,'Wall relief','return Ground.xyz;',[('Ground',ground,'')],kind.CMOT_FLOAT3)
    output(prop.MP_OPACITY,'Flaked pigment','return Film.a;',[('Film',film,'')])
    output(prop.MP_ROUGHNESS,'Mineral dust','return .94-.12*Film.a;',[('Film',film,'')])
    material_weather_intent.clear(material)
    authored_roof_weather.compose_exterior(material,dict(response=authored_roof_weather.STONE,allow_snow=True,
                                                        snow_hides_overlay=True))
    # The weather stage takes the normal through the tangents of the projection box. The box's ends have none, so
    # paint seen through them turned black in specks. The wall's own normal needs no such trip.
    if not editing.connect_material_property(relief,'',prop.MP_NORMAL):
        raise RuntimeError('Cannot restore the wall relief')
    editing.recompile_material(material)
    assert library.save_loaded_asset(material,False)
    return material


def painting(tools, atlas, parents):
    task = unreal.AssetImportTask()
    task.filename = str(atlas)
    task.destination_path = ROOT
    task.automated = True
    task.replace_existing = True
    tools.import_asset_tasks([task])
    texture = unreal.load_asset(ROOT+'/'+atlas.stem)
    texture.set_editor_property('compression_settings',unreal.TextureCompressionSettings.TC_BC7)
    texture.set_editor_property('mip_gen_settings',unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    texture.set_editor_property('srgb',True)
    assert unreal.EditorAssetLibrary.save_loaded_asset(texture,False)
    if not parents:
        parents += [master(tools,texture),master(tools,texture,dungeon=True)]
    editing = unreal.MaterialEditingLibrary
    instances = []
    # AcWorldStreamer picks the Dungeon sibling by name.
    for parent,suffix in zip(parents,('','Dungeon')):
        name = 'MI_'+atlas.stem[2:]+suffix
        instance = (unreal.load_asset(ROOT+'/'+name) if unreal.EditorAssetLibrary.does_asset_exist(ROOT+'/'+name)
                    else tools.create_asset(name,ROOT,unreal.MaterialInstanceConstant,
                                            unreal.MaterialInstanceConstantFactoryNew()))
        editing.set_material_instance_parent(instance,parent)
        editing.set_material_instance_texture_parameter_value(instance,'Pigment',texture)
        editing.update_material_instance(instance)
        assert unreal.EditorAssetLibrary.save_loaded_asset(instance,False)
        instances.append(instance)
    return instances[0]


def build():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing')
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    materials = {}
    parents = []
    for atlas in sorted(SOURCE.glob('T_*.png')):
        instance = painting(tools,atlas,parents)
        materials[atlas.name] = (hashlib.sha256(atlas.read_bytes()).hexdigest(),instance)
    for path in sorted(SOURCE.glob('mural-*.provenance.json')):
        record = json.loads(path.read_bytes())
        digest,material = materials[record['surface']['atlas']]
        name = record['asset_id']
        glb = SOURCE/(name+'.glb')
        if (digest != record['surface']['atlas_sha256'] or
                hashlib.sha256(glb.read_bytes()).hexdigest()!=record['export']['sha256']):
            raise ValueError('Mural source mismatch '+name)
        mesh = import_mesh(ROOT,name,glb)
        editor.remove_collisions(mesh)
        mesh.set_editor_property('static_materials',[unreal.StaticMaterial(
            material_interface=material,material_slot_name='WallMuralProjection')])
        mesh.set_editor_property('support_ray_tracing',False)
        settings = editor.get_lod_build_settings(mesh,0)
        settings.distance_field_resolution_scale = 0.
        settings.use_full_precision_u_vs = False
        editor.enable_section_cast_shadow(mesh,False,0,0)
        editor.set_lod_build_settings(mesh,0,settings)
        if editor.get_num_uv_channels(mesh,0)!=3 or mesh.get_num_triangles(0)!=12:
            raise RuntimeError('Invalid projection '+name)
        assert unreal.EditorAssetLibrary.save_loaded_asset(mesh,False)
        unreal.log('MURAL_SAVED '+name)
    # The save hook skips translucent masters.
    authored_surface_tiers.build([ROOT+'/M_Mural',ROOT+'/M_MuralDungeon'])


if __name__=='__main__':
    build()
