"""Shared settled-snow facets for terrain, roof caps and needle dusting (ADR 0062)."""
import unreal

import precision_field
from material_graph_edit import quiet

SNOW_SHADING_INCLUDE = "/Plugin/AcBridge/Private/AcSnowShading.ush"
# The glints act on the finished pins, after the weather stage: a smooth tilted facet in the normal, roughness and
# specular, weighted by the snow node's Glint output (0 in Default, on far snow and off the cover).
GLINT_DESCRIPTION = "ADR 0062 settled snow glint"
GLINT_HLSL = {
    "MP_NORMAL": "return AcSnowGlintNormal(Value, Glint, 1.0);",
    "MP_ROUGHNESS": "return lerp(Value, AC_SNOW_GLINT_ROUGHNESS, saturate(Glint.x));",
    "MP_SPECULAR": "return lerp(Value, AC_SNOW_GLINT_SPECULAR, saturate(Glint.x));",
}
SAMPLE_DESCRIPTION = "ADR 0062 snow facets on cover"
SAMPLE_HLSL = """
[branch] if (W <= 0.0) return float3(0.0, 0.0, 0.0);
float2 Cell = AcWorldCell2(LWCAbsXY, AC_SNOW_GLINT_CELL_CM);
float Height = AcWorldCell2(LWCAbsXZ, AC_SNOW_GLINT_CELL_CM).y;
float3 Facet = AcSnowGlint(float3(Cell, Height), PixelDepth);
return float3(Facet.x * saturate(W), Facet.yz);
"""


def is_glint_output(node):
    return (isinstance(node, unreal.MaterialExpressionCustom) and
            str(node.get_editor_property("description")).startswith(GLINT_DESCRIPTION + " "))


def apply_glints(material, snow, output_name="Glint"):
    """Wrap the finished normal, roughness and specular in the snow's glint facets; idempotent."""
    edit = unreal.MaterialEditingLibrary
    for channel, code in GLINT_HLSL.items():
        prop = getattr(unreal.MaterialProperty, channel)
        description = f"{GLINT_DESCRIPTION} {channel}"
        current = edit.get_material_property_input_node(material, prop)
        if isinstance(current, unreal.MaterialExpressionCustom) and \
                str(current.get_editor_property("description")) == description:
            quiet(current, "code", code)
            continue
        if current is None:
            if channel == "MP_NORMAL" and not material.get_editor_property("tangent_space_normal"):
                current = edit.create_material_expression(material, unreal.MaterialExpressionVertexNormalWS, 0, 0)
            elif channel == "MP_NORMAL":
                current = edit.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, 0, 0)
                quiet(current, "constant", unreal.LinearColor(0.0, 0.0, 1.0, 1.0))
            else:
                current = edit.create_material_expression(material, unreal.MaterialExpressionConstant, 0, 0)
                quiet(current, "r", 0.5)  # the engine default of an unbound roughness or specular
            output = ""
        else:
            output = str(edit.get_material_property_input_node_output_name(material, prop) or "")
        x = current.get_editor_property("material_expression_editor_x") + 250
        y = current.get_editor_property("material_expression_editor_y")
        node = edit.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
        quiet(node, "description", description)
        quiet(node, "output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3 if channel == "MP_NORMAL"
              else unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        quiet(node, "include_file_paths", [SNOW_SHADING_INCLUDE])
        quiet(node, "code", code)
        entries = []
        for name in ("Value", "Glint"):
            entry = unreal.CustomInput()
            entry.set_editor_property("input_name", name)
            entries.append(entry)
        quiet(node, "inputs", entries)
        if not edit.connect_material_expressions(current, output, node, "Value") or \
                not edit.connect_material_expressions(snow, output_name, node, "Glint") or \
                not edit.connect_material_property(node, "", prop):
            raise RuntimeError(f"{material.get_name()}: cannot wrap {channel} in the snow glint")


def apply_surface_glints(material, get_position, weight_code, bindings):
    """Sample a facet in absolute cm once for all three pins. Height separates overlapping boughs."""
    edit = unreal.MaterialEditingLibrary
    sample = next((node for node in edit.get_material_expressions(material)
                   if isinstance(node, unreal.MaterialExpressionCustom) and
                   str(node.get_editor_property("description")) == SAMPLE_DESCRIPTION), None)
    if sample is None:
        position = get_position()
        bindings = dict(bindings)
        x = position.get_editor_property("material_expression_editor_x")
        y = position.get_editor_property("material_expression_editor_y") + 300
        for name in ("AbsXY", "AbsXZ"):
            mask = edit.create_material_expression(material, unreal.MaterialExpressionComponentMask, x, y)
            for channel, enabled in (("r", True), ("g", name == "AbsXY"), ("b", name == "AbsXZ"), ("a", False)):
                quiet(mask, channel, enabled)
            if not edit.connect_material_expressions(position, "", mask, ""):
                raise RuntimeError(f"{material.get_name()}: cannot mask snow position")
            bindings[name] = mask
            y += 100
        bindings["PixelDepth"] = edit.create_material_expression(material, unreal.MaterialExpressionPixelDepth, x, y)
        sample = edit.create_material_expression(material, unreal.MaterialExpressionCustom, x + 250, y - 200)
        quiet(sample, "description", SAMPLE_DESCRIPTION)
        quiet(sample, "output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        pins = []
        for name in bindings:
            pin = unreal.CustomInput()
            pin.set_editor_property("input_name", name)
            pins.append(pin)
        quiet(sample, "inputs", pins)
        for name, source in bindings.items():
            if not edit.connect_material_expressions(source, "", sample, name):
                raise RuntimeError(f"{material.get_name()}: cannot bind snow facet {name}")
    quiet(sample, "include_file_paths", [precision_field.INCLUDE, SNOW_SHADING_INCLUDE])
    quiet(sample, "code", weight_code + SAMPLE_HLSL)
    apply_glints(material, sample, "")
