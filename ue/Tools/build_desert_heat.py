"""Build the texture-free desert refraction material in the editor Python commandlet."""

from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from material_graph_edit import clear_expressions


def build():
    root = "/Game/Mattekar/Weather"
    name = "M_AcDesertHeat"
    library = unreal.MaterialEditingLibrary
    path = root + "/" + name
    material = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if not material:
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, root, unreal.Material, unreal.MaterialFactoryNew())
    clear_expressions(material)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", True)
    material.set_editor_property("refraction_method", unreal.RefractionMode.RM_2D_OFFSET)

    def node(kind, x, y, **properties):
        expression = library.create_material_expression(material, kind, x, y)
        for key, value in properties.items():
            expression.set_editor_property(key, value)
        return expression

    sources = (
        ("UV", node(unreal.MaterialExpressionTextureCoordinate, -800, -300)),
        ("Clock", node(unreal.MaterialExpressionTime, -800, -150)),
        ("Depth", node(unreal.MaterialExpressionPixelDepth, -800, 0)),
        ("ViewRay", node(unreal.MaterialExpressionCameraVectorWS, -800, 150)),
        ("Heat", node(unreal.MaterialExpressionScalarParameter, -800, 300,
                      parameter_name="Heat", default_value=0.0)),
        ("Background", node(unreal.MaterialExpressionSceneDepth, -800, 450)),
        ("Site", node(unreal.MaterialExpressionVertexColor, -800, 600)),
    )
    masks = []
    for index in range(12):
        key = "Sight" + str(index)
        masks.append((key, node(unreal.MaterialExpressionVectorParameter, -1180, 220 * index,
                                parameter_name=key, default_value=unreal.LinearColor(0, 0, 0, 1))))
    sources += tuple(masks)
    code = "float Sight = 0.0;\n"
    for key, _ in masks:
        code += f"Sight = max(Sight, dot(ViewRay, {key}.rgb));\n"
    code += "return AcDesertHeat(UV, Clock, Depth, ViewRay, Heat, Background, Sight, Site.rgb);"
    inputs = []
    for key, _ in sources:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", key)
        inputs.append(item)
    offset = node(unreal.MaterialExpressionCustom, -440, 0,
                  inputs=inputs, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT2,
                  include_file_paths=["/Plugin/AcBridge/Private/AcDesertHeat.ush"],
                  code=code)
    for key, source in sources:
        if not library.connect_material_expressions(source, "", offset, key):
            raise RuntimeError("Could not connect desert heat input " + key)
    opacity = node(unreal.MaterialExpressionConstant, -440, -180, r=0.0)
    if not (library.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY) and
            library.connect_material_property(offset, "", unreal.MaterialProperty.MP_REFRACTION)):
        raise RuntimeError("Could not connect desert heat outputs")
    library.recompile_material(material)
    if not unreal.EditorAssetLibrary.save_loaded_asset(material, only_if_is_dirty=False):
        raise RuntimeError("Failed to save desert heat material")


if __name__ == "__main__":
    build()
