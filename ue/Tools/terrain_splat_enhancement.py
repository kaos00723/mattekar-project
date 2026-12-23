"""Near-terrain anti-tiling, macro breakup, road verge shoulder, and 3D triplanar cliffs (#8996)."""

import unreal

from holtburg_ground_material import DESCRIPTION as TOWN_GROUND_DESCRIPTION
from material_graph_edit import batch, quiet, require_no_play_session, surface_node
from terrain_splat_season import PUDDLE_DESCRIPTION, SNOW_DESCRIPTION, WATER_DESCRIPTION_KEY

EDIT = unreal.MaterialEditingLibrary
ENHANCEMENT_INCLUDE = "/Plugin/AcBridge/Private/AcTerrainEnhancement.ush"
ANTI_TILE_DESCRIPTION = "Stochastic hex terrain anti-tiling (#8996)"
EDGE_WARP_DESCRIPTION = "Organic noise-warped terrain and road blend weights (#8996)"
DESCRIPTION = "Near-terrain macro breakup, road verge, and 3D triplanar cliffs (#8996)"
OUTPUTS = (("Color", 3), ("Normal", 3), ("Roughness", 1), ("Coverage", 1), ("NormalCoverage", 1))

ANTI_TILE_CODE = """
float2 UVdx = ddx(UV);
float2 UVdy = ddy(UV);
float3 BaseOut, OverTmp;
AcTerrainEvaluateAntiTile(
    TerrainArray, View.MaterialTextureBilinearWrapedSampler,
    UV, UVdx, UVdy, LWCAbsXY, PixelDepth,
    BaseType, OverType, WtR, BaseIn, OverIn,
    Enhance, AntiTile, BaseOut, OverTmp);
OverOut = OverTmp;
return BaseOut;
"""

EDGE_WARP_CODE = """
float OutR, OutG;
AcTerrainWarpBlendWeights(LWCAbsXY, PixelDepth, WtR, WtG, BaseType, OverType, Enhance, EdgeWarp, OutR, OutG);
RoadOut = OutG;
return OutR;
"""

ENHANCEMENT_CODE = """
float3 Color = IncomingColor;
float3 Normal = IncomingNormal;
float Roughness = IncomingRoughness;
float Coverage = IncomingCoverage;
float NormalCoverage = IncomingNormalCoverage;
AcTerrainEvaluateEnhancement(
    LWCAbsWorld,
    LWCAbsXY,
    GetTranslatedWorldPosition(Parameters),
    VertexNormalWS,
    Parameters.TangentToWorld,
    IncomingColor,
    IncomingNormal,
    IncomingRoughness,
    IncomingCoverage,
    IncomingNormalCoverage,
    BaseType,
    OverType,
    WtR,
    OverWeight,
    RoadWeight,
    RoadCoverage,
    BedrockSuppress,
    TownWear,
    TerrainArray,
    View.MaterialTextureBilinearWrapedSampler,
    PixelDepth,
    Enhance,
    MacroStrength,
    CliffStrength,
    Color,
    Normal,
    Roughness,
    Coverage,
    NormalCoverage);
"""


def _pins(material, node):
    names = [str(name) for name in EDIT.get_material_expression_input_names(node)]
    return dict(zip(names, EDIT.get_inputs_for_material_expression(material, node)))


def _source(material, node, pin):
    source = _pins(material, node).get(pin)
    if not source:
        raise RuntimeError(f"terrain enhancement anchor {node.get_name()}.{pin} is unconnected")
    found = EDIT.get_input_node_output_name_for_material_expression(node, source)
    if isinstance(found, tuple):
        ok, output = found if isinstance(found[0], bool) else (found[1], found[0])
        output = output if ok else ""
    else:
        output = found or ""
    return source, str(output)


def _one(nodes, what, predicate):
    found = [node for node in nodes if predicate(node)]
    if len(found) != 1:
        raise RuntimeError(f"terrain enhancement: expected one {what}, found {len(found)}")
    return found[0]


def _custom(description_match):
    return lambda node: isinstance(node, unreal.MaterialExpressionCustom) and \
        description_match(str(node.get_editor_property("description") or ""))


def _connect(source, pin, target, name):
    if not EDIT.connect_material_expressions(source, pin, target, name):
        raise RuntimeError(f"terrain enhancement: could not connect {target.get_name()}.{name}")


def _scalar_param(material, name, default, x, y):
    node = EDIT.create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    quiet(node, "parameter_name", name)
    quiet(node, "default_value", default)
    return node


def _custom_inputs(names):
    items = []
    for name in names:
        entry = unreal.CustomInput()
        entry.set_editor_property("input_name", name)
        items.append(entry)
    return items


def compose(material, *, absolute_world, wmask, terrain_arr_obj, enhance_strength, bedrock_mask=None):
    """Compose macro breakup, road verge shoulder, and slope-driven 3D triplanar cliffs after
    obsidian_plains_material and before apply_settled_snow (fresh splat build path)."""
    nodes = list(EDIT.get_material_expressions(material))
    water = _one(nodes, "Classic water node", _custom(lambda d: WATER_DESCRIPTION_KEY in d))
    puddle = _one(nodes, "puddle affinity node", _custom(lambda d: d == PUDDLE_DESCRIPTION))
    town = _one(nodes, "town ground", _custom(lambda d: d == TOWN_GROUND_DESCRIPTION))
    weather = _one(nodes, "MF_AcSurfaceWeather call", lambda n: isinstance(
        n, unreal.MaterialExpressionMaterialFunctionCall) and n.get_editor_property("material_function") and
        n.get_editor_property("material_function").get_name() == "MF_AcSurfaceWeather")
    normal_stack = _one(nodes, "town normal stack", lambda n: isinstance(n, unreal.MaterialExpressionCustom)
                        and {"Town", "Common", "Snow"} <= _pins(material, n).keys())
    wet_rim_roughness = _source(material, weather, "Roughness")[0]
    roughness_lerp = _source(material, wet_rim_roughness, "A")[0]

    volcanic_src = _source(material, town, "VolcanicActive")
    if bedrock_mask is not None:
        suppress = EDIT.create_material_expression(material, unreal.MaterialExpressionMax, 1960, 1280)
        _connect(bedrock_mask, "", suppress, "A")
        _connect(volcanic_src[0], volcanic_src[1], suppress, "B")
        suppress_src = (suppress, "")
    else:
        suppress_src = volcanic_src

    macro_strength = _scalar_param(material, "TerrainMacroStrength", 1.0, 1960, 1400)
    cliff_strength = _scalar_param(material, "TerrainCliffStrength", 1.0, 1960, 1480)
    vertex_normal = EDIT.create_material_expression(material, unreal.MaterialExpressionVertexNormalWS, 1960, 1560)
    pixel_depth = EDIT.create_material_expression(material, unreal.MaterialExpressionPixelDepth, 1960, 1640)

    bindings = {
        "AbsWorld": (absolute_world, ""),
        "AbsXY": (wmask, ""),
        "VertexNormalWS": (vertex_normal, ""),
        "IncomingColor": _source(material, water, "A"),
        "IncomingNormal": _source(material, normal_stack, "Town"),
        "IncomingRoughness": _source(material, roughness_lerp, "B"),
        "IncomingCoverage": _source(material, roughness_lerp, "Alpha"),
        "IncomingNormalCoverage": _source(material, normal_stack, "Common"),
        "BaseType": _source(material, puddle, "BaseType"),
        "OverType": _source(material, puddle, "OverlayType"),
        "WtR": _source(material, water, "WtR"),
        "OverWeight": _source(material, puddle, "OverlayWeight"),
        "RoadWeight": _source(material, puddle, "RoadWeight"),
        "RoadCoverage": _source(material, water, "RoadCov"),
        "BedrockSuppress": suppress_src,
        "TownWear": _source(material, town, "GeneratedWear"),
        "TerrainArray": (terrain_arr_obj, ""),
        "PixelDepth": (pixel_depth, ""),
        "Enhance": (enhance_strength, ""),
        "MacroStrength": (macro_strength, ""),
        "CliffStrength": (cliff_strength, ""),
    }

    surface = surface_node(material, ENHANCEMENT_CODE, bindings, OUTPUTS)
    quiet(surface["Color"], "description", DESCRIPTION)
    quiet(surface["Color"], "include_file_paths", [ENHANCEMENT_INCLUDE])

    _connect(surface["Color"], "", water, "A")
    _connect(surface["Normal"], "", normal_stack, "Town")
    _connect(surface["NormalCoverage"], "", normal_stack, "Common")
    _connect(surface["Roughness"], "", roughness_lerp, "B")
    _connect(surface["Coverage"], "", roughness_lerp, "Alpha")
    return surface


def patch_existing_master(material):
    """Idempotently patch an existing saved terrain master (the streamed splat or any regional copy)
    so all terrain landblocks share identical hex anti-tiling, organic edges, macro breakup, and
    triplanar cliffs with zero landblock-border seams. Preserves Snow -> Tracks -> Water.A and
    yields to each regional shader's own authored paint via IncomingNormalCoverage."""
    require_no_play_session("Patching terrain enhancement")
    nodes = list(EDIT.get_material_expressions(material))
    existing_anti = next((n for n in nodes if _custom(
        lambda d: d in (ANTI_TILE_DESCRIPTION, "Dual-scale rotated terrain anti-tiling (#8996)"))(n)), None)
    existing_warp = next((n for n in nodes if _custom(lambda d: d == EDGE_WARP_DESCRIPTION)(n)), None)
    existing_enh = next((n for n in nodes if _custom(lambda d: d == DESCRIPTION)(n)), None)

    if existing_anti and existing_warp and existing_enh:
        with batch(material) as build:
            quiet(existing_anti, "description", ANTI_TILE_DESCRIPTION)
            quiet(existing_anti, "include_file_paths", [ENHANCEMENT_INCLUDE])
            quiet(existing_anti, "code", ANTI_TILE_CODE)
            quiet(existing_warp, "include_file_paths", [ENHANCEMENT_INCLUDE])
            quiet(existing_warp, "code", EDGE_WARP_CODE)
            quiet(existing_enh, "include_file_paths", [ENHANCEMENT_INCLUDE])
            from material_graph_edit import surface_tail
            quiet(existing_enh, "code", ENHANCEMENT_CODE + "\n" + surface_tail(OUTPUTS))
        if build.errors:
            raise RuntimeError(f"{material.get_name()}: enhancement refresh failed: {build.errors}")
        return False

    water = _one(nodes, "Classic water node", _custom(lambda d: WATER_DESCRIPTION_KEY in d))
    snow = _one(nodes, "settled snow node", _custom(lambda d: d == SNOW_DESCRIPTION))
    puddle = _one(nodes, "puddle affinity node", _custom(lambda d: d == PUDDLE_DESCRIPTION))
    town = _one(nodes, "town ground", _custom(lambda d: d == TOWN_GROUND_DESCRIPTION))
    weather = _one(nodes, "MF_AcSurfaceWeather call", lambda n: isinstance(
        n, unreal.MaterialExpressionMaterialFunctionCall) and n.get_editor_property("material_function") and
        n.get_editor_property("material_function").get_name() == "MF_AcSurfaceWeather")
    normal_stack = _one(nodes, "town normal stack", lambda n: isinstance(n, unreal.MaterialExpressionCustom)
                        and {"Town", "Common", "Snow"} <= _pins(material, n).keys())

    wet_rim_roughness = _source(material, weather, "Roughness")[0]
    snow_rough = _source(material, wet_rim_roughness, "A")[0]
    if isinstance(snow_rough, unreal.MaterialExpressionLinearInterpolate) and _pins(material, snow_rough).get("Alpha") == snow:
        roughness_lerp = _source(material, snow_rough, "A")[0]
    else:
        roughness_lerp = snow_rough

    base_s = _source(material, water, "BaseCol")[0]
    over_s = _source(material, water, "OverCol")[0]
    wt_r_src = _source(material, water, "WtR")
    wt_g_src = _source(material, water, "RoadCov")
    wmask_src = _source(material, water, "AbsXY")
    base_idx_src = _source(material, puddle, "BaseType")
    over_idx_src = _source(material, puddle, "OverlayType")
    base_uvw = _source(material, base_s, "UVs")[0]
    uv_src = _source(material, base_uvw, "A")
    wmask_inputs = [src for src in EDIT.get_inputs_for_material_expression(material, wmask_src[0]) if src]
    if not wmask_inputs:
        raise RuntimeError(f"{material.get_name()}: wmask {wmask_src[0].get_name()} has no upstream AbsWorld")
    abs_world_src = (wmask_inputs[0], "")

    rough_a = _pins(material, roughness_lerp).get("A")
    bedrock_src = (_source(material, rough_a, "Alpha")
                   if isinstance(rough_a, unreal.MaterialExpressionLinearInterpolate) else None)
    volcanic_src = _source(material, town, "VolcanicActive")

    # Capture current consumers of base_s, over_s, wt_r, wt_g before creating new nodes.
    base_consumers = []
    over_consumers = []
    wtr_smoothsteps = []
    wtg_smoothsteps = []
    for node in nodes:
        if node == water:
            continue
        node_pins = _pins(material, node)
        for pin_name, src in node_pins.items():
            if src == base_s:
                base_consumers.append((node, pin_name))
            elif src == over_s:
                over_consumers.append((node, pin_name))
        if isinstance(node, unreal.MaterialExpressionSmoothStep):
            val = node_pins.get("Value")
            if val == wt_r_src[0]:
                wtr_smoothsteps.append(node)
            elif val == wt_g_src[0]:
                wtg_smoothsteps.append(node)

    if not base_consumers or not over_consumers:
        raise RuntimeError(f"{material.get_name()}: missing base_s/over_s splat consumers")
    if not wtr_smoothsteps or not wtg_smoothsteps:
        raise RuntimeError(f"{material.get_name()}: missing wt_r/wt_g contrast smoothsteps")

    with batch(material) as build:
        terrain_arr_obj = EDIT.create_material_expression(
            material, unreal.MaterialExpressionTextureObjectParameter, -560, -460)
        terrain_arr_obj.set_editor_property("parameter_name", "TerrainArray")
        terrain_arr_obj.set_editor_property("texture", base_s.get_editor_property("texture"))
        terrain_arr_obj.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)

        enhance_strength = _scalar_param(material, "TerrainEnhancementStrength", 0.0, -560, -560)
        anti_tile_strength = _scalar_param(material, "TerrainAntiTileStrength", 1.0, -420, -560)
        edge_warp_strength = _scalar_param(material, "TerrainEdgeWarpStrength", 1.0, -280, -560)
        enhance_depth = EDIT.create_material_expression(material, unreal.MaterialExpressionPixelDepth, -560, -380)

        # Stage 1A: Stochastic hex anti-tiling on TerrainArray base/overlay samples.
        anti_tile = EDIT.create_material_expression(material, unreal.MaterialExpressionCustom, -140, -240)
        quiet(anti_tile, "description", ANTI_TILE_DESCRIPTION)
        quiet(anti_tile, "output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        quiet(anti_tile, "include_file_paths", [ENHANCEMENT_INCLUDE])
        quiet(anti_tile, "inputs", _custom_inputs(
            ("TerrainArray", "UV", "AbsXY", "PixelDepth", "BaseType", "OverType",
             "WtR", "BaseIn", "OverIn", "Enhance", "AntiTile")))
        over_out = unreal.CustomOutput()
        over_out.set_editor_property("output_name", "OverOut")
        over_out.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        anti_tile.set_editor_property("additional_outputs", [over_out])
        quiet(anti_tile, "code", ANTI_TILE_CODE)

        for src, pin, dst in (
                (terrain_arr_obj, "", "TerrainArray"),
                (uv_src[0], uv_src[1], "UV"),
                (wmask_src[0], wmask_src[1], "AbsXY"),
                (enhance_depth, "", "PixelDepth"),
                (base_idx_src[0], base_idx_src[1], "BaseType"),
                (over_idx_src[0], over_idx_src[1], "OverType"),
                (wt_r_src[0], wt_r_src[1], "WtR"),
                (base_s, "RGB", "BaseIn"),
                (over_s, "RGB", "OverIn"),
                (enhance_strength, "", "Enhance"),
                (anti_tile_strength, "", "AntiTile")):
            _connect(src, pin, anti_tile, dst)

        for target, pin_name in base_consumers:
            _connect(anti_tile, "", target, pin_name)
        for target, pin_name in over_consumers:
            _connect(anti_tile, "OverOut", target, pin_name)

        # Stage 1B: Organic multi-scale noise warp on biome & road contrast smoothsteps.
        edge_warp = EDIT.create_material_expression(material, unreal.MaterialExpressionCustom, 120, 420)
        quiet(edge_warp, "description", EDGE_WARP_DESCRIPTION)
        quiet(edge_warp, "output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        quiet(edge_warp, "include_file_paths", [ENHANCEMENT_INCLUDE])
        quiet(edge_warp, "inputs", _custom_inputs(
            ("AbsXY", "PixelDepth", "WtR", "WtG", "BaseType", "OverType", "Enhance", "EdgeWarp")))
        road_out = unreal.CustomOutput()
        road_out.set_editor_property("output_name", "RoadOut")
        road_out.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        edge_warp.set_editor_property("additional_outputs", [road_out])
        quiet(edge_warp, "code", EDGE_WARP_CODE)

        for src, pin, dst in (
                (wmask_src[0], wmask_src[1], "AbsXY"),
                (enhance_depth, "", "PixelDepth"),
                (wt_r_src[0], wt_r_src[1], "WtR"),
                (wt_g_src[0], wt_g_src[1], "WtG"),
                (base_idx_src[0], base_idx_src[1], "BaseType"),
                (over_idx_src[0], over_idx_src[1], "OverType"),
                (enhance_strength, "", "Enhance"),
                (edge_warp_strength, "", "EdgeWarp")):
            _connect(src, pin, edge_warp, dst)

        for target in wtr_smoothsteps:
            _connect(edge_warp, "", target, "Value")
        for target in wtg_smoothsteps:
            _connect(edge_warp, "RoadOut", target, "Value")

        # Stage 2: Macro breakup, road verge shoulder, and 3D triplanar cliffs before settled snow.
        if bedrock_src is not None:
            suppress = EDIT.create_material_expression(material, unreal.MaterialExpressionMax, 1960, 1280)
            _connect(bedrock_src[0], bedrock_src[1], suppress, "A")
            _connect(volcanic_src[0], volcanic_src[1], suppress, "B")
            suppress_src = (suppress, "")
        else:
            suppress_src = volcanic_src

        macro_strength = _scalar_param(material, "TerrainMacroStrength", 1.0, 1960, 1400)
        cliff_strength = _scalar_param(material, "TerrainCliffStrength", 1.0, 1960, 1480)
        vertex_normal = EDIT.create_material_expression(material, unreal.MaterialExpressionVertexNormalWS, 1960, 1560)

        bindings = {
            "AbsWorld": abs_world_src,
            "AbsXY": wmask_src,
            "VertexNormalWS": (vertex_normal, ""),
            "IncomingColor": _source(material, snow, "Ground"),
            "IncomingNormal": _source(material, normal_stack, "Town"),
            "IncomingRoughness": _source(material, roughness_lerp, "B"),
            "IncomingCoverage": _source(material, roughness_lerp, "Alpha"),
            "IncomingNormalCoverage": _source(material, normal_stack, "Common"),
            "BaseType": base_idx_src,
            "OverType": over_idx_src,
            "WtR": wt_r_src,
            "OverWeight": _source(material, puddle, "OverlayWeight"),
            "RoadWeight": _source(material, puddle, "RoadWeight"),
            "RoadCoverage": wt_g_src,
            "BedrockSuppress": suppress_src,
            "TownWear": _source(material, town, "GeneratedWear"),
            "TerrainArray": (terrain_arr_obj, ""),
            "PixelDepth": (enhance_depth, ""),
            "Enhance": (enhance_strength, ""),
            "MacroStrength": (macro_strength, ""),
            "CliffStrength": (cliff_strength, ""),
        }
        surface = surface_node(material, ENHANCEMENT_CODE, bindings, OUTPUTS)
        quiet(surface["Color"], "description", DESCRIPTION)
        quiet(surface["Color"], "include_file_paths", [ENHANCEMENT_INCLUDE])

        _connect(surface["Color"], "", snow, "Ground")
        _connect(surface["Normal"], "", normal_stack, "Town")
        _connect(surface["NormalCoverage"], "", normal_stack, "Common")
        _connect(surface["Roughness"], "", roughness_lerp, "B")
        _connect(surface["Coverage"], "", roughness_lerp, "Alpha")

    if build.errors:
        raise RuntimeError(f"{material.get_name()}: terrain enhancement patch failed: {build.errors}")
    return True
