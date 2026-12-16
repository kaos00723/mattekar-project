"""MF_AcSpellScour: shared seasonal ground scour mask for terrain, drifts, frost tips and leaf beds (#8503).

UAcSpellGroundDomain writes pooled cast-ring, travel-track and impact-crater stamps into MPC_AcWorld
(AcSpellScour.h); this function reads them there and returns the scoured fraction (0..1) at Position
using AcSpellScour.ush (shared with CPU tests). Terrain snow, Winter drifts, grass frost tips and
Autumn leaf beds / river-bend snags all call this single function.
"""
import hashlib
import inspect
from pathlib import Path
import sys

import unreal

_TOOLS_DIR = str(Path(__file__).resolve().parent)
if _TOOLS_DIR not in sys.path:
    sys.path.insert(0, _TOOLS_DIR)

from material_graph_edit import FunctionInterface  # noqa: E402
import precision_field  # noqa: E402

MF_PATH = "/Game/Mattekar/RuntimeContent"
MF_NAME = "MF_AcSpellScour"
MF_OBJ = f"{MF_PATH}/{MF_NAME}.{MF_NAME}"
WORLD_MPC = "/Game/Mattekar/RuntimeContent/MPC_AcWorld.MPC_AcWorld"
FINGERPRINT_TAG = "MattekarGeneratorFingerprint"
# Matches AC_SPELL_SCOUR_MAX_SLOTS (AcSpellScour.ush) and AcSpellScour::MaxSlots.
SCOUR_SLOTS = 16


def scour_parameters():
    """MPC_AcWorld vector parameters for the pooled scour mask: bounds circle plus A/B per slot."""
    return (["SpellScourBounds"] + [f"SpellScourA{i}" for i in range(SCOUR_SLOTS)] +
            [f"SpellScourB{i}" for i in range(SCOUR_SLOTS)])


def ensure_scour_parameters(mpc):
    """Append any missing scour parameters to MPC_AcWorld (preserving all existing parameter GUIDs)."""
    vectors = list(mpc.get_editor_property("vector_parameters") or [])
    have = {str(p.get_editor_property("parameter_name")) for p in vectors}
    added = []
    for name in scour_parameters():
        if name not in have:
            parameter = unreal.CollectionVectorParameter()
            parameter.set_editor_property("parameter_name", name)
            parameter.set_editor_property("default_value", unreal.LinearColor(0.0, 0.0, 0.0, 0.0))
            added.append(parameter)
    if added:
        mpc.set_editor_property("vector_parameters", vectors + added)
        unreal.EditorAssetLibrary.save_loaded_asset(mpc)
    return bool(added)


def _slot_call(index):
    return (
        f"            AcSpellScourStampEx(Position.x, Position.y, Position.z, "
        f"ScourA{index}.x, ScourA{index}.y, ScourA{index}.z, ScourA{index}.w, "
        f"ScourB{index}.x, ScourB{index}.y, ScourB{index}.z, ScourB{index}.w, S, R);\n"
        "            Scour = max(Scour, S); RawRim = max(RawRim, R);\n"
    )


def _code():
    # Direct constant-buffer reads in 4-slot [branch] chunks avoid dynamic local-array VGPR spills;
    # the outer uniform Bounds.w branch skips the entire block in one instruction when idle.
    chunks = []
    for base in range(0, SCOUR_SLOTS, 4):
        body = "".join(_slot_call(i) for i in range(base, min(base + 4, SCOUR_SLOTS)))
        chunks.append(f"        [branch] if (Count > {base}) {{\n{body}        }}\n")
    return (
        "float Scour = 0.0;\n"
        "Rim = 0.0;\n"
        "[branch] if (Bounds.w > 0.5) {\n"
        "    float2 Rel = Position.xy - Bounds.xy;\n"
        "    [branch] if (dot(Rel, Rel) < Bounds.z * Bounds.z) {\n"
        "        int Count = (int)(Bounds.w + 0.5);\n"
        "        float RawRim = 0.0;\n"
        "        float S = 0.0;\n"
        "        float R = 0.0;\n"
        + "".join(chunks) +
        "        [branch] if (Scour > 0.001 || RawRim > 0.001) {\n"
        "            float2 AbsXY = Position.xy + Origin.xy;\n"
        "            if (Scour > 0.001) {\n"
        "                Scour = AcSpellScourShape(Scour, AbsXY.x, AbsXY.y);\n"
        "            }\n"
        "            if (RawRim > 0.001) {\n"
        "                Rim = AcSpellScourShapeRim(RawRim, Scour, AbsXY.x, AbsXY.y);\n"
        "            }\n"
        "        }\n"
        "    }\n"
        "}\n"
        "return Scour;\n"
    )


def graph_fingerprint(world_mpc_obj):
    source = "\n".join((inspect.getsource(_rebuild_graph), _code(), str(SCOUR_SLOTS), world_mpc_obj))
    return hashlib.sha256(source.encode("utf-8")).hexdigest()


def spell_scour_mf_state(world_mpc_obj=WORLD_MPC):
    library = unreal.EditorAssetLibrary
    mf = unreal.load_asset(MF_OBJ) if library.does_asset_exist(MF_OBJ) else None
    if mf is None:
        return "missing"
    return "current" if library.get_metadata_tag(mf, FINGERPRINT_TAG) == graph_fingerprint(world_mpc_obj) else "stale"


def build_spell_scour_mf(tools=None, world_mpc_obj=WORLD_MPC, force=False):
    """Ensure MPC_AcWorld carries the scour parameters and MF_AcSpellScour reads them; return its path."""
    if tools is None:
        tools = unreal.AssetToolsHelpers.get_asset_tools()
    mpc = unreal.load_asset(world_mpc_obj)
    if mpc is None:
        raise RuntimeError("spell scour requires MPC_AcWorld")
    ensure_scour_parameters(mpc)
    if not force and spell_scour_mf_state(world_mpc_obj) == "current":
        return MF_OBJ
    mf = unreal.load_asset(MF_OBJ) if unreal.EditorAssetLibrary.does_asset_exist(MF_OBJ) else None
    if mf is None:
        mf = tools.create_asset(MF_NAME, MF_PATH, unreal.MaterialFunction, unreal.MaterialFunctionFactoryNew())
    if mf is None:
        unreal.log_warning("[import_assets] MF_AcSpellScour creation failed")
        return None
    _rebuild_graph(mf, world_mpc_obj)
    unreal.EditorAssetLibrary.set_metadata_tag(mf, FINGERPRINT_TAG, graph_fingerprint(world_mpc_obj))
    unreal.MaterialEditingLibrary.update_material_function(mf, None)
    unreal.EditorAssetLibrary.save_asset(MF_OBJ)
    unreal.log(f"[import_assets] built spell-scour MF -> {MF_OBJ}")
    return MF_OBJ


def _rebuild_graph(mf, world_mpc_obj):
    mel = unreal.MaterialEditingLibrary
    interface = FunctionInterface(mf)
    mpc = unreal.load_asset(world_mpc_obj)

    def fx(cls, x, y):
        return mel.create_material_expression_in_function(mf, cls, x, y)

    # Rebased world position (excluding WPO offsets so vertex shaders like M_WinterDrift can call this safely).
    position = interface.input("Position", unreal.FunctionInputType.FUNCTION_INPUT_VECTOR3, -900, -200)
    position.set_editor_property("use_preview_value_as_default", True)
    world = fx(unreal.MaterialExpressionWorldPosition, -1160, -200)
    world.set_editor_property("world_position_shader_offset",
                              unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    mel.connect_material_expressions(world, "", position, "Preview")

    def collection(name, x, y):
        node = fx(unreal.MaterialExpressionCollectionParameter, x, y)
        node.set_editor_property("collection", mpc)
        node.set_editor_property("parameter_name", name)
        return node

    origin = precision_field.add_world_origin_cm(fx, world_mpc_obj, -900, -120)
    bounds = collection("SpellScourBounds", -900, -40)
    slots_a = [collection(f"SpellScourA{i}", -900, 40 + i * 70) for i in range(SCOUR_SLOTS)]
    slots_b = [collection(f"SpellScourB{i}", -620, 40 + i * 70) for i in range(SCOUR_SLOTS)]

    node = fx(unreal.MaterialExpressionCustom, -140, 0)
    node.set_editor_property("description", "Shared seasonal spell ground scour mask")
    node.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    node.set_editor_property("include_file_paths", ["/Plugin/AcBridge/Private/AcSpellScour.ush"])
    names = (["Position", "Origin", "Bounds"] + [f"ScourA{i}" for i in range(SCOUR_SLOTS)] +
             [f"ScourB{i}" for i in range(SCOUR_SLOTS)])
    inputs = []
    for name in names:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    node.set_editor_property("inputs", inputs)
    rim_out = unreal.CustomOutput()
    rim_out.set_editor_property("output_name", "Rim")
    rim_out.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    node.set_editor_property("additional_outputs", [rim_out])
    node.set_editor_property("code", _code())
    for source, name in zip([position, origin, bounds] + slots_a + slots_b, names):
        mel.connect_material_expressions(source, "", node, name)
    output = interface.output("Scour", 140, 0)
    output.set_editor_property("sort_priority", 0)
    mel.connect_material_expressions(node, "", output, "")
    rim_output = interface.output("Rim", 140, 120)
    rim_output.set_editor_property("sort_priority", 1)
    mel.connect_material_expressions(node, "Rim", rim_output, "")
    interface.finish()


if __name__ == "__main__":
    print("SPELL_SCOUR_MF_SAVED", build_spell_scour_mf(force=True))
