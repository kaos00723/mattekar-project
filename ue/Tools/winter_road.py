"""Seasonal finishes shared by the textured road bed and the close instanced paving."""
import unreal

import precision_field
import surface_weather_graph as swg
from snow_glint_graph import SNOW_SHADING_INCLUDE

DRY_ROAD_INCLUDE = "/Plugin/AcBridge/Private/AcDryRoad.ush"
WEATHER_MPC = "/Game/Mattekar/RuntimeContent/MPC_AcWeather"

# The road map is a continuous region texture. A small ring finds the long
# axis, then the imbalance across it locates the middle of the travelled lane.
# The ruts follow bends without needing a road spline or another baked map.
TRACKS_HLSL = """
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
""".strip("\n")

SLUSH_HLSL = """
[branch] if (Road > 0.0)
{
""" + TRACKS_HLSL + """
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
Fill = 0.0;
float Dry = AcDryRoadWeight(Winter, Spring, Autumn, Rain, Wetness, SkyOpen);
[branch] if (Dry > 0.0)
{
    float Patch = AcRoadDustPatch(LWCAbsXY, PixelDepth);
    float Recess = 1.0 - smoothstep(0.12, 0.173, max(Tint.r, max(Tint.g, Tint.b)));
    Ground = AcDustRoad(Ground, Dry, Patch, Edge, Recess);
    Roughness += 0.07 * Dry * Patch;
}
// #8155: the terrain MID's Winter shelter corners (copied with its other uniforms), read as the splat reads them.
float2 ShelterUV = saturate(float2(AbsXY.x, -AbsXY.y) * (1.0 / 19200.0) - ShelterOrigin.xy);
float W = Winter * (1.0 - saturate(lerp(lerp(WinterShelter.x, WinterShelter.y, ShelterUV.x),
    lerp(WinterShelter.z, WinterShelter.w, ShelterUV.x), ShelterUV.y)));
[branch] if (W <= 0.0 || CoverageValid <= 0.0 || SkyOpen <= 0.0)
{
    return Ground;
}
float2 RoadUV = AbsXY * Scale.xy + OffsetUV.xy;
// The site weight the splat reads: the per-texel type cover blended across seams (#8579), never terrain IDs.
float2 Control = Texture2DSampleLevel(RoadMap, RoadMapSampler, saturate(RoadUV), 0).gb;
float RoadCov = Control.x;
float Affinity = Control.y;
// #8579: a paved housing plaza keeps a light dusting, trodden clear in its core, as on the splat.
float2 PlazaField = AcSeasonPlazaField(Types, RoadUV);
float Plaza = AcSeasonPlazaShare(PlazaField.x);
// Match the splat's packed fraction. Only XY is rebased, so the stones' Z is already absolute.
float HeightM = WSDemote(GetWorldPosition(Parameters)).z * 0.01;
float SiteScale = AcSeasonSiteScale(-AbsXY.y * 0.01, HeightM);
float SiteCover = AcSeasonSiteCover(Affinity, -AbsXY.y * 0.01, HeightM);
// Placement aligns the instance Z axis with the road. Testing the stone's
// own vertex normal here would clear the joints before the worn crowns.
float3 Bed = normalize(BedNormal);
float BedSlope = AcSeasonSlopeRetention(Bed.z);
float WinterSite = AcSeasonCoverPotential(W, saturate(SiteCover), 1.0, BedSlope, SkyOpen, CoverageValid);
float PlazaSite = Plaza * AcSeasonCoverPotential(W, saturate(SiteScale), 1.0, BedSlope, SkyOpen, CoverageValid);
[branch] if (WinterSite > 0.0 || PlazaSite > 0.0)
{
    float N = AcSeasonWindField(LWCAbsXY);
    float Breakup = saturate((N - 0.5) * 2.2 + 0.5);
    WinterSite = max(WinterSite, PlazaSite * AcSeasonPlazaDusting(1.0, PlazaField.y + (N - 0.5) * 0.35, Breakup));
    float3 Snow = AcSnowShadeAlbedo(AcSnowAlbedo, Bed, 1.0, Parameters.CameraVector);
""" + TRACKS_HLSL + """
    // Loose patches span many stones. First fill the low edges in the
    // authored tint, then let the same tracks cut through the whole layer.
    float Joint = 1.0 - smoothstep(0.12, 0.173, max(Tint.r, max(Tint.g, Tint.b)));
    float Load = 0.65 + (Churn - 0.5) * 1.25 + Fleck * 0.24 + Lip * 0.40;
    float Powder = smoothstep(0.20, 0.96, Load + Joint * 0.29);
    float Traffic = saturate(0.34 * Tread + 0.78 * Rut);
    float Deposit = lerp(0.04, 0.92, Powder) * (1.0 - (0.91 - 0.17 * Joint) * Traffic);
    float3 Stone = Ground * (0.94 - 0.23 * Traffic);
    Snow *= 0.94 + 0.12 * Crust + 0.10 * Fleck;
    Fill = WinterSite * smoothstep(0.06, 0.64, Deposit);
    Roughness = lerp(Roughness, lerp(0.87, 0.64, Traffic), WinterSite);
    return lerp(Ground, lerp(Stone, Snow, Deposit), WinterSite);
}
return Ground;
"""


def compose_paving(mat, color, tint, edge, world_mpc, coverage_default):
    """Dry the paving or settle snow across the road bed before the wet response."""
    mel = unreal.MaterialEditingLibrary

    def make(cls, x=-800, y=0):
        return mel.create_material_expression(mat, cls, x, y)

    def parameter(cls, name, prop=None, value=None):
        node = make(cls)
        node.set_editor_property("parameter_name", name)
        if prop:
            node.set_editor_property(prop, value)
        return node

    def driver(collection, name):
        node = make(unreal.MaterialExpressionCollectionParameter)
        node.set_editor_property("collection", unreal.load_asset(collection))
        node.set_editor_property("parameter_name", name)
        return node

    world = precision_field.add_world_position_cm(make, world_mpc, -1200, 0)
    xy = make(unreal.MaterialExpressionComponentMask)
    xy.set_editor_property("r", True)
    xy.set_editor_property("g", True)
    xy.set_editor_property("b", False)
    mel.connect_material_expressions(world, "", xy, "")
    winter = driver(world_mpc, "SeasonWinter")
    up = make(unreal.MaterialExpressionConstant3Vector)
    up.set_editor_property("constant", unreal.LinearColor(0, 0, 1, 1))
    transform = make(unreal.MaterialExpressionTransform)
    transform.set_editor_property("transform_source_type",
                                  unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
    transform.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    bed = make(unreal.MaterialExpressionVertexInterpolator)
    mel.connect_material_expressions(up, "", transform, "")
    mel.connect_material_expressions(transform, "", bed, "")
    default = unreal.load_asset(coverage_default)
    bindings = {
        "Ground": color, "Tint": tint, "Winter": winter, "AbsXY": xy,
        "Edge": edge, "Spring": driver(world_mpc, "SeasonSpring"), "Autumn": driver(world_mpc, "SeasonAutumn"),
        "Rain": driver(WEATHER_MPC, "RainIntensity"), "Wetness": driver(WEATHER_MPC, "Wetness"),
        "BedNormal": bed,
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
    node.set_editor_property("description", "Dry mineral dust and winter slush on paving")
    node.set_editor_property("include_file_paths", [
        precision_field.INCLUDE, "/Plugin/AcBridge/Private/AcSeasonThaw.ush", SNOW_SHADING_INCLUDE, DRY_ROAD_INCLUDE])
    node.set_editor_property("code", PAVING_HLSL)
    node.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    pins = []
    for name in bindings:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    node.set_editor_property("inputs", pins)
    outputs = []
    for name in ("Roughness", "Fill"):
        output = unreal.CustomOutput()
        output.set_editor_property("output_name", name)
        output.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        outputs.append(output)
    node.set_editor_property("additional_outputs", outputs)
    for name, source in bindings.items():
        # The shelter corners need all four channels; a vector parameter's default output is RGB.
        output = "RGBA" if name == "WinterShelter" else ""
        if not mel.connect_material_expressions(source, output, node, name):
            raise RuntimeError(f"Winter paving: cannot connect {name}")
    return node, swg.pinned(mat, node, "Roughness"), winter, bed
