"""Import the teal glass jar of packed herbs (0x02000602 / 0x010017F4) from its self-contained payload.

Run in the editor with PIE stopped. The recipe is art-lab source/assets/teal-jar/v1.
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

SOURCE = Path(__file__).resolve().parents[1]/'SourceArt/Mattekar/Rendition/Holtburg/TealJar'
ROOT = authored_prop_materials.ROOT
FILES = {'teal-jar.mesh.json', 'teal_jar-base.png', 'teal_jar-normal.png', 'teal_jar-mr.png'}
SCREEN_SIZES = {'glass': [1, .18, .06], 'body': [1, .115, .06]}


def validate_source():
    manifest = json.loads((SOURCE/'payload.json').read_text(encoding='ascii'))
    if manifest['schema'] != 'mattekar.teal-jar.payload.v1' or manifest['spdx_license'] != 'MIT':
        raise ValueError('Invalid teal jar identity/license')
    if set(manifest['files']) != FILES:
        raise ValueError('Incomplete teal jar payload')
    for name, digest in manifest['files'].items():
        if hashlib.sha256((SOURCE/name).read_bytes()).hexdigest() != digest:
            raise ValueError('Teal jar payload mismatch: '+name)
    data = json.loads((SOURCE/'teal-jar.mesh.json').read_text(encoding='ascii'))
    if data['schema'] != 'mattekar.teal-jar.v1' or set(data['parts']) != {'glass', 'body'}:
        raise ValueError('Invalid teal jar geometry')
    for part in data['parts'].values():
        if len(part['lods']) != 2:
            raise ValueError('Three authored LODs required')
        for mesh in (part, *part['lods']):
            count, indices = len(mesh['vertices']), mesh['triangles']
            if not 0 < count < 20000 or not indices or len(indices) % 3 or len(indices) > 30000:
                raise ValueError('Teal jar exceeds its geometry budget')
            if any(type(i) != int or not 0 <= i < count for i in indices):
                raise ValueError('Invalid teal jar triangle')
            for channel, width in (('vertices', 3), ('normals', 3), ('uvs', 2), ('colors', 4)):
                if len(mesh[channel]) != count or any(len(row) != width or not all(map(math.isfinite, row)) for row in mesh[channel]):
                    raise ValueError('Invalid teal jar vertex channel')
    return data


def glass_material(tint=(.012, .30, .20), transmittance=(.24, .74, .72), veil=.25, foot=None):
    """One layer of blown glass: only the wall facing the camera draws. A two-sided shell blends its far wall and foot in
    index order, which showed as a dark saw-toothed patch (#9194). It is thin
    translucent, so whatever stands behind it is filtered teal. Vertex alpha adds density at the thick foot and lip;
    with a foot colour the dense glass only filters toward that colour and stays clear, instead of also gaining a lit film,
    and the film thickens with vertex red from about a quarter of the veil to all of it."""
    mat = unreal.new_object(unreal.Material)
    mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_THIN_TRANSLUCENT)
    mat.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    mat.set_editor_property('used_with_instanced_static_meshes', True)
    mat.set_editor_property('tangent_space_normal', False)
    mel = unreal.MaterialEditingLibrary

    def node(cls, **properties):
        made = mel.create_material_expression(mat, cls)
        for name, value in properties.items():
            made.set_editor_property(name, value)
        return made

    def output(source, pin, target):
        if not mel.connect_material_property(source, pin, target):
            raise RuntimeError('Cannot connect teal glass '+str(target))

    output(node(unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(*tint, 1)), '', unreal.MaterialProperty.MP_BASE_COLOR)
    for value, target in ((.11, unreal.MaterialProperty.MP_ROUGHNESS), (.32, unreal.MaterialProperty.MP_SPECULAR)):
        output(node(unreal.MaterialExpressionConstant, r=value), '', target)
    shared = dict(UV=node(unreal.MaterialExpressionTextureCoordinate), P=node(unreal.MaterialExpressionWorldPosition),
                  N=node(unreal.MaterialExpressionVertexNormalWS), Camera=node(unreal.MaterialExpressionCameraVectorWS),
                  Density=node(unreal.MaterialExpressionVertexColor))
    shared['Rise'] = shared['Density']

    def custom(kind, code, names):
        made = node(unreal.MaterialExpressionCustom, output_type=kind, code=code)
        inputs = []
        for name in names:
            entry = unreal.CustomInput()
            entry.set_editor_property('input_name', name)
            inputs.append(entry)
        made.set_editor_property('inputs', inputs)
        for name in names:
            if not mel.connect_material_expressions(shared[name], {'Density': 'A', 'Rise': 'R'}.get(name, ''), made, name):
                raise RuntimeError('Cannot connect teal glass '+name)
        return made

    veil_code = '{} * lerp(.26, 1, Rise) * (1 - .8 * Density)'.format(veil) if foot else str(veil)
    # The wall thickens toward its silhouette.
    output(custom(unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                  'float Edge = 1 - saturate(dot(normalize(N), Camera)); return saturate({} + {} * Density + .30 * Edge * Edge * Edge);'.format(veil_code, 0 if foot else .6),
                  ('N', 'Camera', 'Density') + (('Rise',) if foot else ())), '', unreal.MaterialProperty.MP_OPACITY)
    # The engine lengthens the path through the wall toward its silhouette.
    film = node(unreal.MaterialExpressionThinTranslucentMaterialOutput)
    if not mel.connect_material_expressions(custom(unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                                                   'return lerp(float3({}, {}, {}), float3({}, {}, {}), Density);'.format(*transmittance, *foot) if foot else
                                                   'return pow(float3({}, {}, {}), 1 + 2 * Density);'.format(*transmittance), ('Density',)),
                                            '', film, 'TransmittanceColor'):
        raise RuntimeError('Cannot connect teal glass transmittance')
    # Very shallow waviness in the blown glass, from stable local UVs.
    output(custom(unreal.CustomMaterialOutputType.CMOT_FLOAT3, '''
float H = .030 * sin(UV.x * 38 + sin(UV.y * 19)) + .010 * sin(UV.x * 88 + UV.y * 33);
''' + ('H *= saturate(UV.y * 8 - .8); // calm where the rings close at the crown' if foot else '') + '''
float3 Normal = normalize(N);
float3 Dx = ddx(P), Dy = ddy(P), Across = cross(Dy, Normal), Along = cross(Normal, Dx);
float D = dot(Dx, Across);
return normalize(Normal - sign(D) * (ddx(H) * Across + ddy(H) * Along) / max(abs(D), .00001));
''', ('UV', 'P', 'N')), '', unreal.MaterialProperty.MP_NORMAL)
    mel.recompile_material(mat)
    return mat


def create_mesh(data, finish, path):
    mesh = unreal.AcHoltburgPreviewLibrary.create_prop_mesh(
        [unreal.Vector(*v) for v in data['vertices']], data['triangles'], [unreal.LinearColor(*v) for v in data['colors']],
        [unreal.Vector2D(*v) for v in data['uvs']], [unreal.Vector(*v) for v in data['normals']], finish, path,
        vertex_color_encoding=unreal.AcPreviewVertexColorEncoding.AUTHORED)
    if not mesh:
        raise RuntimeError('Cannot create '+path)
    return mesh


def build():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing the saved teal jar')
    data = validate_source()
    finishes = {'glass': save_material(glass_material(), ROOT+'M_TealJarGlass'),
                'body': authored_prop_materials.material('baked', 'teal_jar', SOURCE, {})}
    if not unreal.EditorAssetLibrary.save_loaded_asset(finishes['body']):
        raise RuntimeError('Cannot save the teal jar finish')
    authored_surface_tiers.refresh_saved([ROOT+'M_TealJarGlass', ROOT+'M_baked_teal_jar'])
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    for name, part in data['parts'].items():
        path = ROOT+'SM_teal_jar_'+name
        mesh = create_mesh(part, finishes[name], path)
        for level, geometry in enumerate(part['lods'], 1):
            scratch_path = ROOT+'SM_TealJarImportLOD'
            scratch = create_mesh(geometry, finishes[name], scratch_path)
            if editor.set_lod_from_static_mesh(mesh, level, scratch, 0, True) != level:
                raise RuntimeError('Cannot install authored jar LOD')
            unreal.EditorAssetLibrary.delete_asset(scratch_path)
        if mesh.get_num_lods() != 3 or not editor.set_lod_screen_sizes(mesh, SCREEN_SIZES[name]):
            raise RuntimeError('Cannot configure teal jar LODs')
        if not unreal.EditorAssetLibrary.save_loaded_asset(mesh):
            raise RuntimeError('Cannot save '+path)
        print('TEAL_JAR_SAVED', name, [mesh.get_num_triangles(i) for i in range(3)])
    print('TEAL_JAR_IMPORT_COMPLETE')


if __name__ == '__main__':
    build()
