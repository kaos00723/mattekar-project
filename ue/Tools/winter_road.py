"""Seasonal slush shared by the textured road bed and the close instanced paving (#7944)."""
import unreal

import precision_field
import surface_weather_graph as swg
from snow_glint_graph import SNOW_SHADING_INCLUDE

# The road map is a continuous region texture. A small ring finds the long
# axis, then the imbalance across it locates the middle of the travelled lane.
# The ruts follow bends without needing a road spline or another baked map.
SLUSH_HLSL = """
[branch] if (Road > 0.0)
{
    float Slush = AcWorldValueNoise2(LWCAbsXY, 43.0, 217.0);
    float Crust = AcWorldValueNoise2(LWCAbsXY, 11.0, 219.0);
    float Rut = 0.0;
    float Tread = 0.0;
    float Lip = 0.0;
    [branch] if (PixelDepth < 8500.0 && RoadCov > 0.18)
    {
        uint Width, Height;
        RoadMap.GetDimensions(Width, Height);
        float2 Texel = 1.0 / float2(Width, Height);
        float2 Low = 0.5 * Texel;
        float2 High = 1.0 - Low;
        const float2 Axes[4] = {float2(1,0), float2(0,1), float2(0.7071,0.7071), float2(0.7071,-0.7071)};
        float AxisSamples[4];
        [unroll] for (int I = 0; I < 4; ++I)
        {
            float2 Tap = 3.0 * Texel * Axes[I];
            AxisSamples[I] = Texture2DSampleLevel(RoadMap, RoadMapSampler, clamp(RoadUV + Tap, Low, High), 0).g +
                      Texture2DSampleLevel(RoadMap, RoadMapSampler, clamp(RoadUV - Tap, Low, High), 0).g;
        }
        // The second angular moment is sign independent. Fade at junctions
        // with no clear direction, leaving the churned snow between lanes.
        float2 Axis = float2(AxisSamples[0] - AxisSamples[1], AxisSamples[2] - AxisSamples[3]);
        float Confidence = length(Axis);
        float2 Across = Axis.x > 0.0 ? float2(-Axis.y, Confidence + Axis.x) :
                                       float2(Confidence - Axis.x, -Axis.y);
        Across *= rsqrt(max(dot(Across, Across), 1.0e-6));
        float Shift = 0.0;
        // Average the shoulders ahead and behind so the wheels don't
        // follow every wobble of the authored road edge.
        float2 Along = 1.25 * Texel * float2(-Across.y, Across.x);
        [unroll] for (int J = 0; J < 4; ++J)
        {
            float2 Center = RoadUV + (J < 2 ? Along : -Along);
            float2 Tap = (J % 2 ? 1.9 : 3.1) * Texel * Across;
            Shift += Texture2DSampleLevel(RoadMap, RoadMapSampler, clamp(Center + Tap, Low, High), 0).g -
                     Texture2DSampleLevel(RoadMap, RoadMapSampler, clamp(Center - Tap, Low, High), 0).g;
        }
        // Calibrated for the 1.5 m control texels. Sign can flip as the lane curves.
        float Offset = abs(Shift) * 48.0;
        float Broken = AcWorldValueNoise2(LWCAbsXY, 155.0, 223.0);
        float Gap = Offset - 75.0 + (Slush - 0.5) * 20.0 + (Crust - 0.5) * 12.0 + (Broken - 0.5) * 38.0;
        float Track = smoothstep(0.38, 1.14, Confidence) * smoothstep(0.42, 0.86, RoadCov) *
            (1.0 - smoothstep(4700.0, 8500.0, PixelDepth));
        float WidthCm = 16.0 + 28.0 * Broken + 15.0 * Slush;
        float Wear = smoothstep(0.23, 0.71, 0.56 * Broken + 0.28 * Crust + 0.16 * Slush);
        Rut = Track * (1.0 - smoothstep(0.0, WidthCm + 12.0, abs(Gap))) * (0.38 + 0.62 * Wear);
        // Foot traffic connects the two ruts. Churned snow piles up only
        // on the outside, in broken clumps rather than a continuous stripe.
        Tread = Track * (1.0 - smoothstep(32.0, 116.0, Offset)) * (0.56 + 0.44 * Wear);
        Lip = Track * (1.0 - smoothstep(0.0, 32.0, abs(Gap - WidthCm))) * Wear * Crust;
    }
    float Churn = 0.37 * N + 0.35 * Slush + 0.28 * Crust;
    float Fleck = (AcWorldValueNoise2(LWCAbsXY, 3.0, 229.0) - 0.5) * (1.0 - smoothstep(900.0, 3000.0, PixelDepth));
    float Deposit = saturate(0.32 + (Churn - 0.5) * 1.14 + Fleck * 0.24 + Lip * 0.52);
    Deposit *= lerp(1.0, 0.36, Tread);
    float3 Packed = lerp(Ground * (0.74 - 0.32 * Tread), Snow, Deposit);
    float3 Wet = lerp(Ground * float3(0.40, 0.32, 0.26), Snow, 0.02 + 0.09 * Slush * Crust);
    Snow = lerp(Snow, lerp(Packed, Wet, Rut), Road);
    SnowRoughness = lerp(AC_SNOW_ROUGHNESS, lerp(0.61 - 0.14 * Tread, 0.24 + 0.09 * Crust, Rut), Road);
    Cover = max(Cover, Road * WinterSite);
}
"""

# AcRoadPaving::Realize copies the terrain MID's uniforms. Reconstruct the
# same lane in world space so the gaps between stones continue each rut.
PAVING_HLSL = """
Roughness = 0.9;
// #8155: the terrain MID's Winter shelter corners (copied with its other uniforms), read as the splat reads them.
float2 ShelterUV = saturate(float2(AbsXY.x, -AbsXY.y) * (1.0 / 19200.0) - ShelterOrigin.xy);
float W = Winter * (1.0 - saturate(lerp(lerp(WinterShelter.x, WinterShelter.y, ShelterUV.x),
    lerp(WinterShelter.z, WinterShelter.w, ShelterUV.x), ShelterUV.y)));
[branch] if (W <= 0.0 || CoverageValid <= 0.0 || SkyOpen <= 0.0)
{
    return Ground;
}
float2 RoadUV = AbsXY * Scale.xy + OffsetUV.xy;
float RoadCov = Texture2DSampleLevel(RoadMap, RoadMapSampler, saturate(RoadUV), 0).g;
// Interpolate site weights, never terrain IDs. Each texel has two types
// and its R channel gives the second type's share.
uint SizeX, SizeY;
Types.GetDimensions(SizeX, SizeY);
float2 Pos = RoadUV * float2(SizeX, SizeY) - 0.5;
float2 Part = frac(Pos);
float Affinity = 0.0;
[unroll] for (int Y = 0; Y < 2; ++Y)
{
    [unroll] for (int X = 0; X < 2; ++X)
    {
        int2 Cell = clamp(int2(floor(Pos)) + int2(X, Y), int2(0, 0), int2(SizeX, SizeY) - 1);
        float2 Id = round(Types.Load(int3(Cell, 0)).rg * 255.0);
        float Share = RoadMap.Load(int3(Cell, 0)).r;
        Affinity += AcSeasonTypeAffinity(Id.x, Id.y, Share) *
            (X ? Part.x : 1.0 - Part.x) * (Y ? Part.y : 1.0 - Part.y);
    }
}
// Match the splat's packed fraction. Only XY is rebased, so the stones' Z is already absolute.
float HeightM = WSDemote(GetWorldPosition(Parameters)).z * 0.01;
float SiteCover = AcSeasonSiteCover(Affinity, -AbsXY.y * 0.01, HeightM);
float WinterSite = AcSeasonCoverPotential(W, saturate(SiteCover), 1.0,
    AcSeasonSlopeRetention(NormalWS.z), SkyOpen, CoverageValid);
float Road = 1.0;
float Cover = 0.0;
float SnowRoughness = 0.0;
float N = AcWorldValueNoise2(LWCAbsXY, 370.0, 43.0);
float3 Snow = AcSnowShadeAlbedo(AcSnowAlbedo, NormalWS, 1.0, Parameters.CameraVector);
// The paving payload darkens the low bevels. Pack snow against them and
// expose the mineral grain on high faces, even inside a churned patch.
float Bevel = 1.0 - smoothstep(0.11, 0.158, max(Tint.r, max(Tint.g, Tint.b)));
float Crest = 1.0 - Bevel;
""" + SLUSH_HLSL + """
Snow = lerp(Snow, Ground * 0.80, Crest * 0.43);
Snow = lerp(Snow, AcSnowAlbedo * 0.78, Bevel * 0.54);
Roughness = lerp(Roughness, SnowRoughness, Cover);
return lerp(Ground, Snow, Cover);
"""


def compose_paving(mat, color, tint, world_mpc, coverage_default):
    """Layer winter under the existing weather response. Return colour and dry roughness."""
    mel = unreal.MaterialEditingLibrary

    def make(cls, x=-800, y=0):
        return mel.create_material_expression(mat, cls, x, y)

    def parameter(cls, name, prop=None, value=None):
        node = make(cls)
        node.set_editor_property("parameter_name", name)
        if prop:
            node.set_editor_property(prop, value)
        return node

    world = precision_field.add_world_position_cm(make, world_mpc, -1200, 0)
    xy = make(unreal.MaterialExpressionComponentMask)
    xy.set_editor_property("r", True)
    xy.set_editor_property("g", True)
    xy.set_editor_property("b", False)
    mel.connect_material_expressions(world, "", xy, "")
    winter = make(unreal.MaterialExpressionCollectionParameter)
    winter.set_editor_property("collection", unreal.load_asset(world_mpc))
    winter.set_editor_property("parameter_name", "SeasonWinter")
    default = unreal.load_asset(coverage_default)
    bindings = {
        "Ground": color, "Tint": tint, "Winter": winter, "AbsXY": xy,
        "NormalWS": make(unreal.MaterialExpressionVertexNormalWS),
        "PixelDepth": make(unreal.MaterialExpressionPixelDepth),
        "Scale": parameter(unreal.MaterialExpressionVectorParameter, "ControlScale"),
        "OffsetUV": parameter(unreal.MaterialExpressionVectorParameter, "ControlOffset"),
        "Types": parameter(unreal.MaterialExpressionTextureObjectParameter, "ControlIdx", "texture", default),
        "RoadMap": parameter(unreal.MaterialExpressionTextureObjectParameter, "ControlWt", "texture", default),
        "CoverageValid": parameter(unreal.MaterialExpressionScalarParameter, "SeasonCoverValid", "default_value", 1.0),
        # #8155: unbound reads 0, no shelter.
        "WinterShelter": parameter(unreal.MaterialExpressionVectorParameter, "WinterShelter"),
        "ShelterOrigin": parameter(unreal.MaterialExpressionVectorParameter, "SpringAridOrigin"),
        "SkyOpen": swg.build_sky_open(mat, world_mpc, coverage_default),
    }
    node = make(unreal.MaterialExpressionCustom, -500, 0)
    node.set_editor_property("description", "Winter road slush on paving")
    node.set_editor_property("include_file_paths", [
        precision_field.INCLUDE, "/Plugin/AcBridge/Private/AcSeasonCover.ush", SNOW_SHADING_INCLUDE])
    node.set_editor_property("code", PAVING_HLSL)
    node.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    pins = []
    for name in bindings:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    node.set_editor_property("inputs", pins)
    rough = unreal.CustomOutput()
    rough.set_editor_property("output_name", "Roughness")
    rough.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    node.set_editor_property("additional_outputs", [rough])
    for name, source in bindings.items():
        # The shelter corners need all four channels; a vector parameter's default output is RGB.
        output = "RGBA" if name == "WinterShelter" else ""
        if not mel.connect_material_expressions(source, output, node, name):
            raise RuntimeError(f"Winter paving: cannot connect {name}")
    return node, swg.pinned(mat, node, "Roughness")
