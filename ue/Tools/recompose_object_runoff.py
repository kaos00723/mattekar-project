"""Re-compose every saved object runoff stage from surface_weather_graph.RUNOFF_CODE.

Run in the editor (not during PIE) after changing the runoff shader:

    py "<repo>/ue/Tools/recompose_object_runoff.py"

It finds the masters that hold the runoff node by scanning Content for the node's description
(scratch auditions under _LocalArtAuditions are skipped), replaces the node's code with
RUNOFF_CODE, and recompiles and saves the masters whose code changed. Fortification masters rename
their node and carry their own wall runoff, so they are not matched. Review the result with git.
"""

import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import surface_weather_graph  # noqa: E402

MARKER = surface_weather_graph.RUNOFF_DESCRIPTION.encode("ascii")


def runoff_nodes(material):
    return [node for node in unreal.MaterialEditingLibrary.get_material_expressions(material)
            if isinstance(node, unreal.MaterialExpressionCustom)
            and node.get_editor_property("description") == surface_weather_graph.RUNOFF_DESCRIPTION]


def candidate_paths(content_dir):
    for root, dirs, files in os.walk(content_dir):
        dirs[:] = [d for d in dirs if d != "_LocalArtAuditions"]
        for name in files:
            if not name.endswith(".uasset"):
                continue
            path = os.path.join(root, name)
            with open(path, "rb") as handle:
                if MARKER not in handle.read():
                    continue
            relative = os.path.relpath(path, content_dir).replace("\\", "/")[:-len(".uasset")]
            yield "/Game/%s.%s" % (relative, os.path.basename(relative))


def main():
    content_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir())
    changed, unchanged, failed = [], [], []
    for path in sorted(candidate_paths(content_dir)):
        material = unreal.load_asset(path)
        nodes = runoff_nodes(material) if isinstance(material, unreal.Material) else []
        if len(nodes) != 1:
            failed.append("%s (%d runoff nodes)" % (path, len(nodes)))
            continue
        if nodes[0].get_editor_property("code") == surface_weather_graph.RUNOFF_CODE:
            unchanged.append(path)
            continue
        nodes[0].set_editor_property("code", surface_weather_graph.RUNOFF_CODE)
        unreal.MaterialEditingLibrary.recompile_material(material)
        if not unreal.EditorAssetLibrary.save_loaded_asset(material, False):
            failed.append("%s (save failed)" % path)
            continue
        changed.append(path)
    for line in failed:
        unreal.log_error("recompose_object_runoff: FAILED %s" % line)
    unreal.log_warning("recompose_object_runoff: %d changed, %d unchanged, %d failed" % (
        len(changed), len(unchanged), len(failed)))


main()
