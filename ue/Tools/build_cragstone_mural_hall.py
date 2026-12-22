"""Derive the hilltop hall whose end wall carries a mural (#9189).

SM_hall_mural is SM_hall without the raised relief on its end wall between the lowest and highest edge of the
picture: the four-lobed knot, the upper woven band and the ashlar outlines. The stone and its backing stay, so
nothing opens. Every LOD, build setting, material and collision setting comes from SM_hall. Run in the editor
with Play stopped, after any rebuild of SM_hall; the argument "check" only compares the saved pair.
"""
import collections
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from import_cottage_props import require, save
from material_graph_edit import require_no_play_session

ROOT = '/Game/Mattekar/Rendition/WorldArt/CragstoneStructures/Hilltop/'
RELIEF_ROLE = 2
ASSET = unreal.GeometryScript_AssetUtils
QUERY = unreal.GeometryScript_MeshQueries


def is_end_wall_relief(points):
    """Whether a relief triangle (hall-local cm) lies on the end wall at the mural's height, clear of the side walls."""
    return (all(-480 < z < -100 and y < -2255 for _, y, z in points)
            and abs(sum(x for x, _, _ in points)) / 3 < 600)


def read(mesh, level, kind=unreal.GeometryScriptLODType.SOURCE_MODEL):
    dynamic = unreal.DynamicMesh()
    lod = unreal.GeometryScriptMeshReadLOD(lod_type=kind, lod_index=level)
    _, outcome = ASSET.copy_mesh_from_static_mesh(mesh, dynamic, unreal.GeometryScriptCopyMeshFromAssetOptions(), lod)
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError('Cannot read LOD%d of %s' % (level, mesh.get_name()))
    return dynamic


def relief(dynamic):
    """The triangles of the end wall's relief behind the mural."""
    found = []
    for index in range(QUERY.get_num_triangle_i_ds(dynamic)):
        points = [(p.x, p.y, p.z) for p in QUERY.get_triangle_positions(dynamic, index) if isinstance(p, unreal.Vector)]
        if is_end_wall_relief(points):
            uvs = [p for p in QUERY.get_triangle_u_vs(dynamic, 0, index) if isinstance(p, unreal.Vector2D)]
            if all(int((p.x + 8) // 16) == RELIEF_ROLE for p in uvs):
                found.append(index)
    return found


def cut(dynamic):
    """Remove the relief; the triangle count before and after."""
    before, found = dynamic.get_triangle_count(), relief(dynamic)
    unreal.GeometryScript_MeshEdits.delete_triangles_from_mesh(
        dynamic, unreal.GeometryScript_List.convert_array_to_index_list(found, unreal.GeometryScriptIndexType.TRIANGLE))
    if not found or dynamic.get_triangle_count() != before - len(found):
        raise RuntimeError('Relief not removed: found %d, %d of %d left' % (len(found), dynamic.get_triangle_count(), before))
    return before, before - len(found)


def drawn(dynamic):
    """Each drawn triangle's corners, sorted to compare two meshes whatever their order.

    Both meshes come from the same Unreal build, so they must agree to float noise: 0.001 cm in position and 0.0001 in
    normal, tangent, bitangent, UV and vertex colour. UV channel 0 is the one the finish reads; channel 1 is Unreal's
    generated lightmap layout, which packs again for a different mesh.
    """
    rows = []
    for index in range(QUERY.get_num_triangle_i_ds(dynamic)):
        if not QUERY.is_valid_triangle_id(dynamic, index):
            continue
        points = [p for p in QUERY.get_triangle_positions(dynamic, index) if isinstance(p, unreal.Vector)]
        uvs = [p for p in QUERY.get_triangle_u_vs(dynamic, 0, index) if isinstance(p, unreal.Vector2D)]
        colors = [p for p in QUERY.get_triangle_vertex_colors(dynamic, index) if isinstance(p, unreal.LinearColor)]
        _, valid, *frames = QUERY.get_triangle_normal_tangents(dynamic, index)
        if not valid:
            raise RuntimeError('Triangle %d has no normals or tangents' % index)
        frames = [(f.vector0, f.vector1, f.vector2) for f in frames]
        corners = []
        for corner, (point, uv, color) in enumerate(zip(points, uvs, colors, strict=True)):
            fine = [value for frame in frames for value in (frame[corner].x, frame[corner].y, frame[corner].z)]
            fine += [uv.x, uv.y, color.r, color.g, color.b, color.a]
            corners.append(tuple(round(v, 3) + 0. for v in (point.x, point.y, point.z)) + tuple(round(v, 4) + 0. for v in fine))
        rows.append(tuple(sorted(corners)))
    return collections.Counter(rows)


def build():
    require_no_play_session('Deriving the mural hall')
    source = require(ROOT + 'SM_hall')
    path = ROOT + 'SM_hall_mural'
    if unreal.EditorAssetLibrary.does_asset_exist(path) and not unreal.EditorAssetLibrary.delete_asset(path):
        raise RuntimeError('Cannot replace ' + path)
    mesh = unreal.EditorAssetLibrary.duplicate_asset(ROOT + 'SM_hall', path)
    if not mesh:
        raise RuntimeError('Cannot create ' + path)
    write = unreal.GeometryScriptCopyMeshToAssetOptions()
    # As SM_hall builds: Unreal recomputes normals and tangents and drops degenerate triangles.
    write.set_editor_property('enable_recompute_normals', True)
    write.set_editor_property('enable_recompute_tangents', True)
    write.set_editor_property('enable_remove_degenerates', True)
    write.set_editor_property('replace_materials', False)
    write.set_editor_property('emit_transaction', False)
    for level in range(source.get_num_lods()):
        dynamic = read(source, level)
        before, after = cut(dynamic)
        _, outcome = ASSET.copy_mesh_to_static_mesh(dynamic, mesh, write, unreal.GeometryScriptMeshWriteLOD(lod_index=level))
        if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
            raise RuntimeError('Cannot write LOD%d' % level)
        print('MURAL_HALL LOD%d triangles %d -> %d' % (level, before, after))
    check(source, mesh)
    save(mesh)
    return mesh


def check(source, mesh):
    """The copy draws every other triangle as SM_hall does and keeps all its settings."""
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    pairs = dict(lods=lambda m: m.get_num_lods(), screens=lambda m: [round(v, 4) for v in editor.get_lod_screen_sizes(m)],
                 material=lambda m: [s.material_interface.get_path_name() for s in m.static_materials],
                 slots=lambda m: [str(s.material_slot_name) for s in m.static_materials],
                 collision_lod=lambda m: m.get_editor_property('lod_for_collision'),
                 collision=lambda m: str(m.get_editor_property('body_setup').get_editor_property('collision_trace_flag')),
                 build=lambda m: [editor.get_lod_build_settings(m, i).export_text() for i in range(m.get_num_lods())])
    for name, value in pairs.items():
        if value(source) != value(mesh):
            raise RuntimeError('%s differs: %s, SM_hall has %s' % (name, value(mesh), value(source)))
    for level in range(source.get_num_lods()):
        expected = read(source, level, unreal.GeometryScriptLODType.RENDER_DATA)
        cut(expected)
        want, have = drawn(expected), drawn(read(mesh, level, unreal.GeometryScriptLODType.RENDER_DATA))
        if want != have:
            raise RuntimeError('LOD%d draws %d triangles differently, e.g. %s and not %s' % (
                level, (want - have).total(), next(iter(have - want), None), next(iter(want - have), None)))
    print('MURAL_HALL_CHECKED', mesh.get_path_name(), [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())])


if __name__ == '__main__':
    if sys.argv[1:] == ['check']:
        check(require(ROOT + 'SM_hall'), require(ROOT + 'SM_hall_mural'))
    else:
        build()
