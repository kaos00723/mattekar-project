"""Import the original work boots and wooden staff identity replacements."""
import hashlib
import importlib
import json
import math
from pathlib import Path
import sys
import unreal
sys.path.insert(0,str(Path(__file__).resolve().parent))
import import_fishing_props
importlib.reload(import_fishing_props)
from import_fishing_props import material
from import_shared_town_art import save_material
from import_trader_shack import create_mesh

SOURCE=Path(__file__).resolve().parents[1]/'SourceArt/Mattekar/Rendition/Holtburg/ShackGear'
ROOT='/Game/Mattekar/Rendition/Holtburg/Fixtures/Props/'


def validate_source():
    manifest=json.loads((SOURCE/'payload.json').read_text(encoding='ascii'))
    if manifest['schema']!='mattekar.shack-gear.payload.v1' or manifest['spdx_license']!='MIT':
        raise ValueError('Invalid shack gear identity/license')
    if set(manifest['files'])!={'shack-gear.mesh.json','gear.hlsl'}:
        raise ValueError('Incomplete shack gear payload')
    for name,digest in manifest['files'].items():
        if hashlib.sha256((SOURCE/name).read_bytes()).hexdigest()!=digest:
            raise ValueError('Shack gear payload mismatch: '+name)
    data=json.loads((SOURCE/'shack-gear.mesh.json').read_text(encoding='ascii'))
    if data['schema']!='mattekar.shack-gear.v1' or [p['name'] for p in data['meshes']]!=[
            'work_boots_body','wooden_staff_body']:
        raise ValueError('Invalid shack gear geometry')
    for part in data['meshes']:
        if len(part['lods'])!=2:raise ValueError('Three authored LODs required')
        for mesh in (part,*part['lods']):
            count=len(mesh['vertices']);indices=mesh['triangles']
            if not 0<count<20000 or not indices or len(indices)%3 or len(indices)>30000:
                raise ValueError('Shack gear exceeds geometry budget')
            if any(type(i)!=int or not 0<=i<count for i in indices):
                raise ValueError('Invalid shack gear triangle')
            for channel,width in (('vertices',3),('uvs',2),('colors',4)):
                if len(mesh[channel])!=count or any(len(row)!=width or any(not math.isfinite(v) for v in row) for row in mesh[channel]):
                    raise ValueError('Invalid shack gear vertex channel')
    return data


def build():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing saved shack gear')
    data=validate_source()
    finish=save_material(material(SOURCE/'gear.hlsl'),ROOT+'M_ShackGear',two_sided=True)
    editor=unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    for part in data['meshes']:
        path=ROOT+'SM_'+part['name']
        mesh=create_mesh(part,finish,path)
        for level,geometry in enumerate(part['lods'],1):
            scratch_path=ROOT+'SM_GearImportLOD'
            scratch=create_mesh(geometry,finish,scratch_path)
            if editor.set_lod_from_static_mesh(mesh,level,scratch,0,True)!=level:
                raise RuntimeError('Cannot install authored gear LOD')
            unreal.EditorAssetLibrary.delete_asset(scratch_path)
        if mesh.get_num_lods()!=3 or not editor.set_lod_screen_sizes(mesh,[1,.18,.06]):
            raise RuntimeError('Cannot configure shack gear LODs')
        for level in range(3):
            settings=editor.get_lod_build_settings(mesh,level)
            settings.use_full_precision_u_vs=True
            settings.use_mikk_t_space=False
            editor.set_lod_build_settings(mesh,level,settings)
        if not unreal.EditorAssetLibrary.save_loaded_asset(mesh):raise RuntimeError('Cannot save '+path)
        print('SHACK_GEAR_SAVED',part['name'],[mesh.get_num_triangles(i) for i in range(3)])
    print('SHACK_GEAR_IMPORT_COMPLETE')


if __name__=='__main__':build()
