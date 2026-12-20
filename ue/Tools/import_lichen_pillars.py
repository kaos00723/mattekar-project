"""Import the lichen pillars from the public payload in a stopped editor."""
import json
from pathlib import Path
import sys

import unreal

HERE = Path(__file__).resolve().parent
sys.path.insert(0,str(HERE))
sys.path.insert(0,str(HERE.parents[1]))

from tools.world_art.lichen_pillar_catalog import ASSET_ROOT, SOURCE, mesh_path, validate_source
from import_desert_sandstone import smooth_mesh
from import_shared_town_art import save_material
from material_graph_edit import model_normal, quiet, require_no_play_session
from preview_holtburg_tavern_patch import material
import authored_roof_weather as weather


def import_map(channel):
    name = 'T_Lichen'+channel.title()
    task = unreal.AssetImportTask()
    for key,value in dict(filename=str(SOURCE/('lichen-'+channel+'.png')),destination_path=ASSET_ROOT,
                          destination_name=name,automated=True,replace_existing=True,save=False,
                          factory=unreal.TextureFactory()).items():
        task.set_editor_property(key,value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = unreal.load_asset(ASSET_ROOT+'/'+name)
    if not texture:
        raise RuntimeError('Cannot import '+name)
    # Linear masks, including cavity-darkened value and green inclusions.
    texture.set_editor_property('srgb',False)
    texture.set_editor_property('compression_settings',unreal.TextureCompressionSettings.TC_BC7)
    texture.set_editor_property('never_stream',False)
    if not unreal.EditorAssetLibrary.save_loaded_asset(texture,only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+name)
    return texture


def finish():
    def extend(candidate):
        surface = model_normal(candidate)
        editing = unreal.MaterialEditingLibrary
        seed = editing.create_material_expression(candidate,unreal.MaterialExpressionPerInstanceRandom)
        pin = unreal.CustomInput()
        quiet(pin,'input_name','LichenSeed')
        quiet(surface,'inputs',[*surface.get_editor_property('inputs'),pin])
        if not editing.connect_material_expressions(seed,'',surface,'LichenSeed'):
            raise RuntimeError('Cannot connect lichen variation')
        quiet(candidate,'two_sided',False)
        quiet(candidate,'dithered_lod_transition',True)

    maps = {channel:import_map(channel) for channel in ('pigment','relief')}
    candidate = material({'stone':maps},SOURCE/'lichen.hlsl',0,model_space=True,
                         exterior_weather={'response':weather.STONE,'allow_snow':True},extend=extend)
    return save_material(candidate,ASSET_ROOT+'/M_LichenSchist')


def build_mesh(asset,spec,surface):
    path = mesh_path(asset).split('.')[0]
    levels = json.loads((SOURCE/(asset+'.mesh.json')).read_bytes())
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if len(levels)!=4:
        raise ValueError('Incomplete chain '+asset)
    for level,data in enumerate(levels):
        points = data['vertices']
        bare = data['bare_vertices']
        if (not 0<=bare<=len(points) or len(data['triangles'])!=3*spec['triangles'][level]
                or any(i<0 or i>=len(points) for i in data['triangles'])):
            raise ValueError('Invalid geometry '+asset)
        data['colors'] = [(1,1,1,0)]*bare+[(1,1,1,1)]*(len(points)-bare)
        data['uvs'] = [(x/200,z/200) for x,y,z in points]
        if level==0:
            mesh = smooth_mesh(data,surface,path)
        else:
            scratch = smooth_mesh(data,surface,'')
            if editor.set_lod_from_static_mesh(mesh,level,scratch,0,True)!=level:
                raise RuntimeError('Cannot install LOD '+asset)
    if mesh.get_num_lods()!=4 or not editor.set_lod_screen_sizes(mesh,spec['screen_sizes']):
        raise RuntimeError('Cannot configure LODs '+asset)
    for level in range(4):
        settings = editor.get_lod_build_settings(mesh,level)
        settings.recompute_normals = False
        settings.use_mikk_t_space = False
        settings.generate_lightmap_u_vs = False
        editor.set_lod_build_settings(mesh,level,settings)
    editor.remove_collisions(mesh)
    mesh.set_editor_property('generate_mesh_distance_field',True)
    counts = [mesh.get_num_triangles(level) for level in range(4)]
    if counts!=spec['triangles'] or any(mesh.get_num_sections(level)!=1 for level in range(4)):
        raise RuntimeError('Topology or section count changed '+asset)
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh,only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+path)
    print('LICHEN_SAVED',asset,counts)


def build(*, surface_only=False):
    require_no_play_session('importing lichen pillars')
    payload = validate_source()
    surface = finish()
    if not surface_only:
        for asset,spec in payload['assets'].items():
            build_mesh(asset,spec,surface)
    print('LICHEN_IMPORT_PASS')


if __name__=='__main__':
    build()
