"""Import the glass bottles (teal bottle 0x020000AB, cobalt flask 0x02000309, alembic 0x020005FB) from their self-contained payload.

Run in the editor with PIE stopped. The recipes are art-lab source/assets/glass-bottles/v1.
"""
import hashlib
import json
import math
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import authored_prop_materials
import authored_surface_tiers
from import_shared_town_art import save_material
from import_teal_jar import create_mesh, glass_material

SOURCE = Path(__file__).resolve().parents[1]/'SourceArt/Mattekar/Rendition/Holtburg/GlassBottles'
ROOT = authored_prop_materials.ROOT
# The prop asset key, then each part's LOD screen sizes and, for a see-through part, its glass: name, tint,
# transmittance, veil and foot colour. The sizes keep every swap under two pixels.
BOTTLES = {
    'bottle': ('bottle', {'bottle': ([1, .12, .05], None)}),
    'cobalt-flask': ('potion_bottle', {'body': ([1, .12, .05], None)}),
    'alembic': ('pavilion_flask', {'glass': ([1, .12, .04], ('M_AlembicGlass', (.0, .56, .80), (.46, .82, .96), .72, (.05, .18, .23))),
                                   'metal': ([1, .088, .03], None)}),
}


def validate_source():
    manifest = json.loads((SOURCE/'payload.json').read_text(encoding='ascii'))
    if manifest['schema'] != 'mattekar.glass-bottles.payload.v1' or manifest['spdx_license'] != 'MIT':
        raise ValueError('Invalid glass bottles identity/license')
    if set(manifest['files']) != {name for stem in BOTTLES for name in (
            stem+'.mesh.json', *(stem.replace('-', '_')+'-'+kind+'.png' for kind in ('base', 'normal', 'mr')))}:
        raise ValueError('Incomplete glass bottles payload')
    for name, digest in manifest['files'].items():
        if hashlib.sha256((SOURCE/name).read_bytes()).hexdigest() != digest:
            raise ValueError('Glass bottles payload mismatch: '+name)
    bottles = {}
    for stem, (_, parts) in BOTTLES.items():
        data = json.loads((SOURCE/(stem+'.mesh.json')).read_text(encoding='ascii'))
        if data['schema'] != 'mattekar.'+stem+'.v1' or set(data['parts']) != set(parts):
            raise ValueError('Invalid geometry: '+stem)
        for part in data['parts'].values():
            if len(part['lods']) != 2:
                raise ValueError('Three authored LODs required: '+stem)
            for mesh in (part, *part['lods']):
                count, indices = len(mesh['vertices']), mesh['triangles']
                if not 0 < count < 20000 or not indices or len(indices) % 3 or len(indices) > 30000:
                    raise ValueError('Outside the geometry budget: '+stem)
                if any(type(i) != int or not 0 <= i < count for i in indices):
                    raise ValueError('Invalid triangle: '+stem)
                for channel, width in (('vertices', 3), ('normals', 3), ('uvs', 2), ('colors', 4)):
                    if len(mesh[channel]) != count or any(len(row) != width or not all(map(math.isfinite, row)) for row in mesh[channel]):
                        raise ValueError('Invalid vertex channel: '+stem)
        bottles[stem] = data['parts']
    return bottles


def build():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing the saved glass bottles')
    bottles = validate_source()
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    masters = []
    for stem, (key, parts) in BOTTLES.items():
        finish = stem.replace('-', '_')
        body = authored_prop_materials.material('baked', finish, SOURCE, {})
        if not unreal.EditorAssetLibrary.save_loaded_asset(body):
            raise RuntimeError('Cannot save finish '+finish)
        masters.append(ROOT+'M_baked_'+finish)
        for part, (screen_sizes, glass) in parts.items():
            material = body
            if glass:
                material = save_material(glass_material(*glass[1:]), ROOT+glass[0])
                masters.append(ROOT+glass[0])
            geometry = bottles[stem][part]
            path = ROOT+'SM_'+key+'_'+part
            mesh = create_mesh(geometry, material, path)
            for level, lod in enumerate(geometry['lods'], 1):
                scratch_path = ROOT+'SM_GlassBottleImportLOD'
                scratch = create_mesh(lod, material, scratch_path)
                if editor.set_lod_from_static_mesh(mesh, level, scratch, 0, True) != level:
                    raise RuntimeError('Cannot install authored LOD: '+path)
                unreal.EditorAssetLibrary.delete_asset(scratch_path)
            if mesh.get_num_lods() != 3 or not editor.set_lod_screen_sizes(mesh, screen_sizes):
                raise RuntimeError('Cannot configure LODs: '+path)
            if not unreal.EditorAssetLibrary.save_loaded_asset(mesh):
                raise RuntimeError('Cannot save '+path)
            print('GLASS_BOTTLE_SAVED', path, [mesh.get_num_triangles(i) for i in range(3)])
    authored_surface_tiers.refresh_saved(masters)
    print('GLASS_BOTTLES_IMPORT_COMPLETE')


if __name__ == '__main__':
    build()
