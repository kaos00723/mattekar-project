"""Import the honey jar (0x02000609, 0x010017ED) from its self-contained payload.

Run in the editor with PIE stopped. The recipe is art-lab source/assets/honey-jar/v1.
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
from import_teal_jar import create_mesh

SOURCE = Path(__file__).resolve().parents[1]/'SourceArt/Mattekar/Rendition/Holtburg/HoneyJar'
ROOT = authored_prop_materials.ROOT
FILES = {'honey-jar.mesh.json', 'honey_jar-base.png', 'honey_jar-normal.png', 'honey_jar-mr.png'}
SCREEN_SIZES = [1, .12, .05]  # every swap stays under two pixels


def validate_source():
    manifest = json.loads((SOURCE/'payload.json').read_text(encoding='ascii'))
    if manifest['schema'] != 'mattekar.honey-jar.payload.v1' or manifest['spdx_license'] != 'MIT':
        raise ValueError('Invalid honey jar identity/license')
    if set(manifest['files']) != FILES:
        raise ValueError('Incomplete honey jar payload')
    for name, digest in manifest['files'].items():
        if hashlib.sha256((SOURCE/name).read_bytes()).hexdigest() != digest:
            raise ValueError('Honey jar payload mismatch: '+name)
    data = json.loads((SOURCE/'honey-jar.mesh.json').read_text(encoding='ascii'))
    if data['schema'] != 'mattekar.honey-jar.v1' or set(data['parts']) != {'honey_jar'}:
        raise ValueError('Invalid honey jar geometry')
    part = data['parts']['honey_jar']
    if len(part['lods']) != 2:
        raise ValueError('Three authored LODs required')
    for mesh in (part, *part['lods']):
        count, indices = len(mesh['vertices']), mesh['triangles']
        if not 0 < count < 20000 or not indices or len(indices) % 3 or len(indices) > 30000:
            raise ValueError('Outside the geometry budget')
        if any(type(i) != int or not 0 <= i < count for i in indices):
            raise ValueError('Invalid triangle')
        for channel, width in (('vertices', 3), ('normals', 3), ('uvs', 2), ('colors', 4)):
            if len(mesh[channel]) != count or any(len(row) != width or not all(map(math.isfinite, row)) for row in mesh[channel]):
                raise ValueError('Invalid vertex channel')
    return part


def build():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing the saved honey jar')
    geometry = validate_source()
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    material = authored_prop_materials.material('baked', 'honey_jar', SOURCE, {})
    if not unreal.EditorAssetLibrary.save_loaded_asset(material):
        raise RuntimeError('Cannot save the honey jar finish')
    path = ROOT+'SM_honey_jar_honey_jar'
    mesh = create_mesh(geometry, material, path)
    for level, lod in enumerate(geometry['lods'], 1):
        scratch_path = ROOT+'SM_HoneyJarImportLOD'
        scratch = create_mesh(lod, material, scratch_path)
        if editor.set_lod_from_static_mesh(mesh, level, scratch, 0, True) != level:
            raise RuntimeError('Cannot install authored LOD: '+path)
        unreal.EditorAssetLibrary.delete_asset(scratch_path)
    if mesh.get_num_lods() != 3 or not editor.set_lod_screen_sizes(mesh, SCREEN_SIZES):
        raise RuntimeError('Cannot configure LODs: '+path)
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh):
        raise RuntimeError('Cannot save '+path)
    authored_surface_tiers.refresh_saved([ROOT+'M_baked_honey_jar'])
    print('HONEY_JAR_IMPORT_COMPLETE', [mesh.get_num_triangles(i) for i in range(3)])


if __name__ == '__main__':
    build()
