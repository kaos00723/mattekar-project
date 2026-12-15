"""Build M_TerrainHighlight, the material the terrain highlights draw with (#8413).

Settings > Accessibility's slope and water highlights tint the ground see-through, and the ground,
trees and buildings in front of a tinted face must hide it. The master is unlit and translucent in the
ordinary translucency pass, which the scene's depth occludes (M_RynthShape's after-motion-blur pass
draws over it). The emissive is the vertex colour divided by View.PreExposure, so the tint reads the
same at any exposure; the tone curve and fog apply as to the rest of the scene. Opacity is the vertex
alpha multiplied by the same distance fade as Original View.

Run inside the editor: py ue/Tools/build_terrain_highlight_material.py (or through the editor's Python).
"""

import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from material_graph_edit import batch, quiet, clear_expressions


MATERIAL_DIR = "/Game/Mattekar/RuntimeContent"
NAME = "M_TerrainHighlight"


def build():
    path = f"{MATERIAL_DIR}/{NAME}.{NAME}"
    material = unreal.load_asset(path)
    if material is not None and not isinstance(material, unreal.Material):
        raise RuntimeError(f"{path} exists but is not a Material")
    if material is None:
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            NAME, MATERIAL_DIR, unreal.Material, unreal.MaterialFactoryNew())
    else:
        clear_expressions(material)
    if material is None:
        raise RuntimeError(f"could not create {path}")
    editing = unreal.MaterialEditingLibrary
    prop = unreal.MaterialProperty
    with batch(material):
        color = editing.create_material_expression(material, unreal.MaterialExpressionVertexColor, -600, 0)
        exposure = editing.create_material_expression(material, unreal.MaterialExpressionCustom, -600, 200)
        exposure.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        exposure.set_editor_property("inputs", [])
        exposure.set_editor_property("code", "return View.OneOverPreExposure;")
        emissive = editing.create_material_expression(material, unreal.MaterialExpressionMultiply, -300, 0)
        for source, output, target, target_input in (
                (color, "", emissive, "A"), (exposure, "", emissive, "B")):
            if not editing.connect_material_expressions(source, output, target, target_input):
                raise RuntimeError(f"could not connect to {target_input}")
        if not editing.connect_material_property(emissive, "", prop.MP_EMISSIVE_COLOR):
            raise RuntimeError("could not connect the emissive colour")

        position = editing.create_material_expression(material, unreal.MaterialExpressionWorldPosition, -600, 450)
        highlight_range = editing.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -600, 650)
        highlight_range.set_editor_property("parameter_name", "HighlightRange")
        highlight_range.set_editor_property("default_value", unreal.LinearColor(0.0, 0.0, 0.0, 0.0))
        opacity = editing.create_material_expression(material, unreal.MaterialExpressionCustom, -300, 450)
        opacity.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        opacity.set_editor_property("include_file_paths", ["/Plugin/AcOriginalView/Private/AcTerrainHighlightFade.ush"])
        opacity.set_editor_property("code", "return Alpha * AcTerrainHighlightFade((Position.xy - Range.xy) * Range.z);")
        inputs = []
        for name in ("Alpha", "Position", "Range"):
            pin = unreal.CustomInput()
            pin.set_editor_property("input_name", name)
            inputs.append(pin)
        opacity.set_editor_property("inputs", inputs)
        for source, output, name in ((color, "A", "Alpha"), (position, "", "Position"),
                                     (highlight_range, "", "Range")):
            if not editing.connect_material_expressions(source, output, opacity, name):
                raise RuntimeError(f"could not connect the {name} opacity input")
        if not editing.connect_material_property(opacity, "", prop.MP_OPACITY):
            raise RuntimeError("could not connect the opacity")
        quiet(material, "blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        quiet(material, "shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        quiet(material, "two_sided", False)  # the highlights carry both windings (UAcTerrainHighlightDomain)
        quiet(material, "translucency_pass", unreal.MaterialTranslucencyPass.MTP_BEFORE_DOF)
        quiet(material, "use_translucency_vertex_fog", False)
        quiet(material, "used_with_static_lighting", False)
    if not unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False):
        raise RuntimeError(f"could not save {path}")
    unreal.log(f"[terrain_highlight] built {path}")


if __name__ == "__main__":
    build()
