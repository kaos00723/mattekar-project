"""Save the permanent family from public SourceArt; no art-lab dependency."""
import json
from pathlib import Path
import sys

import unreal

HERE = Path(__file__).resolve().parent
sys.path.insert(0,str(HERE))
sys.path.insert(0,str(HERE.parents[1]))
from tools.world_art.desert_sandstone_catalog import SOURCE, ASSET_ROOT, validate_source, validate_cluster_grounding, stone_finish
from import_trader_shack import create_mesh
from import_shared_town_art import save_material
from material_graph_edit import model_normal, quiet
from preview_holtburg_tavern_patch import material
import authored_roof_weather as weather


def finish(master):
    basalt = master=='M_VolcanicBasalt'
    prefix = 'sandstone' if master=='M_DesertSandstone' else 'gneiss'
    texture_root = ASSET_ROOT+'/T_'+prefix.title()+'_'
    maps = {}
    for channel,filename in (('base',prefix+'-base.png'),('relief',prefix+'-surface.png')):
        if basalt:
            maps[channel] = unreal.load_asset(texture_root+channel)
            if not maps[channel]:
                raise RuntimeError('Import the pale outcrop maps first')
            continue
        task = unreal.AssetImportTask()
        for name,value in dict(filename=str(SOURCE/filename),destination_path=ASSET_ROOT,
            destination_name=texture_root.split('/')[-1]+channel,automated=True,replace_existing=True,
            save=False,factory=unreal.TextureFactory()).items():
            task.set_editor_property(name,value)
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        texture = unreal.load_asset(texture_root+channel)
        if not texture:
            raise RuntimeError('Cannot import sandstone '+channel)
        texture.set_editor_property('srgb',channel=='base')
        texture.set_editor_property('compression_settings',unreal.TextureCompressionSettings.TC_DEFAULT
            if channel=='base' else unreal.TextureCompressionSettings.TC_BC7)
        texture.set_editor_property('address_x',unreal.TextureAddress.TA_WRAP)
        texture.set_editor_property('address_y',unreal.TextureAddress.TA_WRAP)
        texture.set_editor_property('never_stream',False)
        if not unreal.EditorAssetLibrary.save_loaded_asset(texture,only_if_is_dirty=False):
            raise RuntimeError('Cannot save sandstone '+channel)
        maps[channel] = texture
    def extend(candidate):
        editing = unreal.MaterialEditingLibrary
        instance = editing.create_material_expression(candidate,unreal.MaterialExpressionPerInstanceCustomData)
        quiet(instance,'data_index',2)
        quiet(instance,'const_default_value',0)
        primitive = editing.create_material_expression(candidate,unreal.MaterialExpressionScalarParameter)
        quiet(primitive,'parameter_name','SandstonePlacementSeed')
        quiet(primitive,'default_value',0)
        quiet(primitive,'use_custom_primitive_data',True)
        quiet(primitive,'primitive_data_index',7)
        combined = editing.create_material_expression(candidate,unreal.MaterialExpressionAdd)
        interpolated = editing.create_material_expression(candidate,unreal.MaterialExpressionVertexInterpolator)
        surface = model_normal(candidate)
        pin = unreal.CustomInput()
        quiet(pin,'input_name','InstanceSeed')
        quiet(surface,'inputs',[*surface.get_editor_property('inputs'),pin])
        for source,destination,input_name in ((instance,combined,'A'),(primitive,combined,'B'),
            (combined,interpolated,''),(interpolated,surface,'InstanceSeed')):
            if not editing.connect_material_expressions(source,'',destination,input_name):
                raise RuntimeError('Cannot bind sandstone placement seed')
        quiet(candidate,'two_sided',False)
        quiet(candidate,'dithered_lod_transition',True)
    shader = 'basalt.hlsl' if basalt else prefix+'.hlsl'
    candidate = material({'stone':maps},SOURCE/shader,0,model_space=True,
        exterior_weather={'response':weather.STONE,'allow_snow':prefix=='gneiss'},extend=extend)
    return save_material(candidate,ASSET_ROOT+'/'+master)


def build(pale_only=False,volcanic_only=False):
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing permanent sandstone')
    payload = validate_source()
    if pale_only and volcanic_only:
        raise ValueError('Choose one import subset')
    finishes = {}
    # Basalt reuses the gneiss maps, so save them first on a full rebuild.
    if not volcanic_only:
        finishes['M_PaleGneiss'] = finish('M_PaleGneiss')
    for asset,spec in payload['assets'].items():
        identity = spec['canonical_identity']
        if pale_only and identity!='020005D0':
            continue
        if volcanic_only and identity not in ('020003CB','020004BF'):
            continue
        master = stone_finish(identity)
        if master not in finishes:
            if volcanic_only and master=='M_PaleGneiss':
                finishes[master] = unreal.load_asset(ASSET_ROOT+'/'+master)
                if not finishes[master]:
                    raise RuntimeError('Import the pale outcrop first')
            else:
                finishes[master] = finish(master)
        build_mesh(asset,spec,finishes[master])
    print('SANDSTONE_IMPORT_PASS',list(finishes))


def smooth_mesh(data,surface,path):
    """Area-weighted normals across the shared vertices at each LOD."""
    points = [unreal.Vector(*v) for v in data['vertices']]
    indices = data['triangles']
    normals = [unreal.Vector(0,0,0) for _ in points]
    for a,b,c in zip(indices[::3],indices[1::3],indices[2::3]):
        # UE-local triangles are clockwise.
        normal = (points[c]-points[a]).cross(points[b]-points[a])
        for vertex in (a,b,c):
            normals[vertex] += normal
    mesh = unreal.AcHoltburgPreviewLibrary.create_prop_mesh(
        points,indices,[unreal.LinearColor(*v) for v in data['colors']],
        [unreal.Vector2D(*v) for v in data['uvs']],
        [n.normal() for n in normals],surface,path)
    if not mesh:
        raise RuntimeError('Cannot create '+path)
    return mesh


def build_mesh(asset,spec,surface):
    """Rebuild one family member while retaining the saved shared finish."""
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before rebuilding sandstone meshes')
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    data = json.loads((SOURCE/spec['file']).read_bytes())
    if spec['canonical_identity'] in ('0200068B','020004BF'):
        for geometry in data['lods']:
            validate_cluster_grounding(geometry)
    path = f'{ASSET_ROOT}/{asset}/StaticMeshes/{asset}'
    smooth = stone_finish(spec['canonical_identity'])!='M_DesertSandstone'
    make_mesh = smooth_mesh if smooth else create_mesh
    mesh = make_mesh(data['lods'][0],surface,path)
    for level,geometry in enumerate(data['lods'][1:],1):
        scratch = make_mesh(geometry,surface,'')
        if editor.set_lod_from_static_mesh(mesh,level,scratch,0,True)!=level:
            raise RuntimeError('Cannot install sandstone LOD '+asset)
    if mesh.get_num_lods()!=4 or not editor.set_lod_screen_sizes(mesh,spec['screen_sizes']):
        raise RuntimeError('Cannot configure sandstone LODs '+asset)
    for level in range(4):
        settings = editor.get_lod_build_settings(mesh,level)
        settings.use_full_precision_u_vs = not smooth
        if smooth:
            settings.recompute_normals = False
        settings.use_mikk_t_space = False
        settings.generate_lightmap_u_vs = False
        editor.set_lod_build_settings(mesh,level,settings)
    editor.remove_collisions(mesh)
    mesh.set_editor_property('generate_mesh_distance_field',True)
    actual = [mesh.get_num_triangles(level) for level in range(4)]
    if actual!=spec['triangles'] or any(mesh.get_num_sections(level)!=1 for level in range(4)):
        raise RuntimeError('Sandstone import changed topology or sections '+asset)
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh,only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+path)
    print('SANDSTONE_SAVED',asset,actual)


if __name__=='__main__':
    build(pale_only='--pale-only' in sys.argv,volcanic_only='--volcanic-only' in sys.argv)
