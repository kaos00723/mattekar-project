"""Put the forked water tree's two distance crowns on its saved mesh, in the editor outside PIE.

Levels 0-2 of the saved mesh stay as they are: its level 1 was refitted in the asset (#9024), so a rebuild
from SourceArt would bring the heavier authored level back.
"""
import json
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from import_swamp_large_green_tree import checked

ASSET = "forked-water-tree"
ROOT = "/Game/Mattekar/Rendition/WorldArt/TemperateCorner"
SOURCE = Path(unreal.Paths.project_dir()) / "SourceArt/Mattekar/Rendition/WorldArt/TemperateCorner"
TEMPORARY = "/Game/__ForkedWaterCrownImport"
KEPT = 3


def record_of(name):
    record = json.loads((SOURCE / (name + ".provenance.json")).read_bytes())
    if (record["provenance"], record["spdx_license"]) != ("ProjectAuthored", "MIT"):
        raise ValueError("Expected a project-authored tree level")
    checked(SOURCE / (name + ".mesh.json"), record["promotion"]["sha256"])
    return record, checked(SOURCE / (name + ".glb"), record["export"]["sha256"])


def import_level(name, glb):
    assets = "/Interchange/Pipelines/DefaultGLTFAssetsPipeline.DefaultGLTFAssetsPipeline"
    gltf = "/Interchange/Pipelines/DefaultGLTFPipeline.DefaultGLTFPipeline"
    pipeline = unreal.load_object(None, assets)
    pipeline.mesh_pipeline.generate_lightmap_u_vs = False
    pipeline.common_meshes_properties.use_full_precision_u_vs = True
    pipeline.common_meshes_properties.use_high_precision_tangent_basis = False
    params = unreal.ImportAssetParameters()
    params.is_automated = True
    params.replace_existing = True
    params.override_pipelines = [unreal.SoftObjectPath(assets), unreal.SoftObjectPath(gltf)]
    manager = unreal.InterchangeManager.get_interchange_manager_scripted()
    if not manager.import_asset(TEMPORARY, manager.create_source_data(str(glb)), params):
        raise RuntimeError("Import failed for " + name)
    manager.wait_until_all_tasks_done(False)
    return unreal.load_asset(f"{TEMPORARY}/{name}/StaticMeshes/{name}")


def install():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError("Stop PIE before importing tree levels")
    mesh = unreal.load_asset(f"{ROOT}/{ASSET}/StaticMeshes/{ASSET}")
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    screens = record_of(ASSET)[0]["lod"]["screen_sizes"]
    kept = [(mesh.get_num_triangles(i), mesh.get_num_vertices(i)) for i in range(KEPT)]
    for level in range(KEPT, len(screens)):
        name = f"{ASSET}-lod{level}"
        record, glb = record_of(name)
        crown = import_level(name, glb)
        for slot in range(len(mesh.get_editor_property("static_materials"))):
            crown.set_material(slot, mesh.get_material(slot))
        if editor.set_lod_from_static_mesh(mesh, level, crown, 0, True) != level:
            raise RuntimeError("Could not set " + name)
        build = editor.get_lod_build_settings(mesh, level)
        build.use_full_precision_u_vs = True
        build.use_high_precision_tangent_basis = False
        build.generate_lightmap_u_vs = False
        editor.set_lod_build_settings(mesh, level, build)
        slots = {editor.get_lod_material_slot(mesh, level, i) for i in range(mesh.get_num_sections(level))}
        if (mesh.get_num_triangles(level) != record["geometry"]["triangles"]
                or editor.get_num_uv_channels(mesh, level) != 3 or slots != {0, 1}):
            raise RuntimeError("Incorrect topology or material slots for " + name)
    if not editor.set_lod_screen_sizes(mesh, screens):
        raise RuntimeError("Could not set the switch sizes")
    if [(mesh.get_num_triangles(i), mesh.get_num_vertices(i)) for i in range(KEPT)] != kept:
        raise RuntimeError("A near level changed")
    if mesh.get_num_lods() != len(screens):
        raise RuntimeError("Unexpected level count")
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False):
        raise RuntimeError("Could not save " + ASSET)
    if not unreal.EditorAssetLibrary.delete_directory(TEMPORARY):
        raise RuntimeError("Could not remove the temporary import")
    print("FORKED_WATER_CROWNS_SAVED", [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())],
          [round(s, 4) for s in editor.get_lod_screen_sizes(mesh)])


if __name__ == "__main__":
    install()
