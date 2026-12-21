"""Build the authored creature PBR master; no creature or Local inputs are loaded.

Run in UE with PIE stopped: py <absolute path to this file>.
The data default is an original constant pixel, not an authored or retail map.
"""
import importlib
import os
from pathlib import Path
import struct
import sys
import zlib

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import surface_weather_graph
from material_graph_edit import batch, quiet, clear_expressions
# The editor's interpreter keeps sys.modules across runs; use the helper's current source.
importlib.reload(surface_weather_graph)

ROOT = '/Game/Mattekar/RuntimeContent'
RECOLOUR_INCLUDE = '/Plugin/AcBridge/Private/AcItemRecolor.ush'
WEATHER_MPC = ROOT + '/MPC_AcWeather'
WORLD_MPC = ROOT + '/MPC_AcWorld'

# The variant tint (#3192): one tint per region-mask channel, each reaching as far as its
# palette.json region says (TintRegions; 0 leaves the authored colour). The mask's alpha is how much of that tint
# a texel takes: 1 (every opaque mask) all of it, 0 none, so paint retail never recolours (the Lugian helm's ivory
# horns) keeps its authored colour on every look.
REGION_TINTS = """float3 M = saturate(Mask.rgb);
float L = saturate(1.0 - M.r - M.g - M.b);
float3 One = float3(1.0, 1.0, 1.0);
float3 T = M.r * lerp(One, Skin, Regions.r) + M.g * lerp(One, Cloth, Regions.g) + M.b * lerp(One, Metal, Regions.b) + L * lerp(One, Leather, Regions.a);
return Base * lerp(One, T / max(M.r + M.g + M.b + L, 0.0001), saturate(Mask.a));"""

# A retail variant's markings (#3240: tattoos, cuffs, limb wraps; AcCreaturePilotMarkings.cpp): the overlay the pilot
# composes over the authored UVs (MarkingsMap: the live retail colour, alpha its coverage) draws over the tinted skin
# (region mask R) at MarkingsStrength (ac.CreatureMarkings). The authored base colour's luma over the skin's mean
# (MarkingsDetailLuma) keeps the authored grain under the paint.
MARKINGS = """float A = saturate(Marks.a) * saturate(Strength) * saturate(Mask.r);
[branch] if (A <= 0) return Tinted;
float Luma = dot(Base, float3(0.2126, 0.7152, 0.0722));
float Grain = clamp(Luma / max(DetailLuma, 0.0001), 0.5, 1.5);
return lerp(Tinted, Marks.rgb * Grain, A);"""

# A retail look's face (faces.json; AcCreaturePilotFaces.cpp): where the look's clothing swaps the face texture (the
# Virindi masks), the pilot picks that face's tile of faces.png, a vertical stack of FaceTiles.y tiles, and draws it over
# FaceRect (u0, v0, u1, v1 of the authored UVs), alpha its coverage, before the variant tint, so the tint and the
# rest of the material treat it as authored paint. FaceOn 0 (the default) leaves the authored face.
# The tile is sampled inside the branch, so a creature without faces pays no texture fetch; its gradients are taken
# before the branch, where they are defined, from the unclamped remap so a quad straddling the rect's edge keeps
# its true footprint. Only the sample coordinate is clamped into the tile.
FACE = """float2 F = (Uv - Rect.xy) / max(Rect.zw - Rect.xy, 1e-6);
float Count = max(Tiles.y, 1);
float2 Footprint = float2(F.x, (F.y + Tiles.x) / Count);
float2 Dx = ddx(Footprint);
float2 Dy = ddy(Footprint);
[branch] if (On <= 0 || any(F < 0) || any(F > 1)) return Base;
float2 T = float2(F.x, (saturate(F.y) + Tiles.x) / Count);
float4 Face = FaceMap.SampleGrad(FaceMapSampler, T, Dx, Dy);
return lerp(Base, Face.rgb, saturate(Face.a));"""

# The glow under a look's face (faces-glow.png, an optional stack laid out as faces.png): where the pilot draws a face
# tile, its glow tile replaces EmissiveMap's over the face's outline (alpha), so the Servant's ember eyes or the
# Apostate's lit face glow while the authored face's own glow (its eyes, in emissive.png) goes out with it. A payload
# with faces but no glow stack gets the black default: a swapped face does not glow. The tile is sampled as FACE does,
# and the map by explicit gradients too (the ray-tracing hit shaders have no implicit ones).
# The glow breathes (fx.json glow_pulse; GlowPulsePeriod seconds a breath, dimming by GlowPulseDepth at its lowest)
# where EmissiveMap's alpha is below 1: alpha 1 (every map's default) holds steady, 0 breathes fully. Each creature
# breathes in its own phase, from where it stands, so a group does not pulse in step. Depth 0 (the default) is steady.
FACE_GLOW = """float4 Map = EmissiveMap.SampleGrad(EmissiveMapSampler, Uv, ddx(Uv), ddy(Uv));
float Phase = frac(dot(Where, float3(0.000123, 0.000157, 0.000091)));
float Wave = (WaveSpeed > 0.001) ? (Position.z * 0.0085 * WaveSpeed) : 0.0;
float Cycle = frac(Time / max(Period, 0.001) + Phase - Wave);
float Breath = 0.5 - 0.5 * cos(6.2831853 * Cycle);
if (WaveSpeed > 0.001) {
    Breath = pow(Breath, 1.35);
}
float3 BaseGlow = Map.rgb;
if (MagmaFlow > 0.001) {
    float FlowMask = saturate((1.0 - Map.a) * 1.8);
    float BaseHeat = max(BaseGlow.r, max(BaseGlow.g, BaseGlow.b));
    if (FlowMask > 0.01 && BaseHeat > 0.01) {
        float T = Time * MagmaFlow;
        float3 P = Position * 0.14;
        float3 Warp = float3(
            sin(P.z * 1.45 + T * 1.25 + Phase * 6.283),
            cos(P.z * 1.25 - T * 1.05 + Phase * 4.17),
            sin(P.x * 1.30 + P.y * 1.15 + T * 0.85)
        ) * 0.68;
        float3 Q = P + Warp + float3(0.0, 0.0, T * 1.05);
        float C1 = sin(Q.x * 2.1 + sin(Q.z * 2.2 + Q.y * 1.6));
        float C2 = cos(Q.y * 2.7 - sin(Q.z * 2.6 - Q.x * 1.9));
        float C3 = sin((Q.x - Q.y) * 3.8 + Q.z * 3.6 + T * 1.85);
        float Surge = saturate(0.48 + 0.32 * C1 + 0.24 * C2 + 0.20 * C3);
        float3 B = Position * 0.22 + float3(0.0, 0.0, T * 0.88);
        float Boil = saturate(0.5 + 0.5 * sin(B.x * 2.6 + cos(B.y * 2.4 + T * 1.4)) * cos(B.z * 3.2 + T * 1.9));
        Boil = pow(Boil, 2.0);
        float Slag = smoothstep(0.42, 0.80, saturate(0.5 - 0.5 * C1 * C2 + 0.30 * C3));
        float Temp = saturate(BaseHeat * lerp(0.28, 1.42, Surge) + Boil * 0.46 * BaseHeat - Slag * 0.60 * BaseHeat);
        // True linear-space volcanic blackbody ramp (deep cherry -> vivid magma orange -> hot gold core).
        float3 DeepRed = float3(0.22, 0.004, 0.0005);
        float3 LavaOrange = float3(0.95, 0.095, 0.002);
        float3 HotGold = float3(1.00, 0.36, 0.015);
        float3 Flowing = lerp(DeepRed, LavaOrange, smoothstep(0.06, 0.58, Temp));
        Flowing = lerp(Flowing, HotGold, smoothstep(0.56, 1.00, Temp));
        float LumaBoost = lerp(0.38, 1.36, Surge) + Boil * 0.34;
        BaseGlow = lerp(BaseGlow, Flowing * saturate(BaseHeat * 1.18) * LumaBoost, FlowMask);
    }
}
if (TintClothOn > 0.5 && LiveCloth.a > 0.5) {
    float Peak = max(BaseGlow.r, max(BaseGlow.g, BaseGlow.b));
    float Mid = min(BaseGlow.r, max(BaseGlow.g, BaseGlow.b));
    float Hot = saturate((Mid / max(Peak, 0.0001) - 0.04) / 0.28);
    float3 CoreCol = saturate(LiveCloth.rgb + float3(0.45, 0.42, 0.14));
    BaseGlow = lerp(LiveCloth.rgb, CoreCol, Hot * 0.62) * Peak;
}
float3 Glow = BaseGlow * (1.0 - saturate(Depth) * saturate(1.0 - Map.a) * Breath);
float2 F = (Uv - Rect.xy) / max(Rect.zw - Rect.xy, 1e-6);
float Count = max(Tiles.y, 1);
float2 Footprint = float2(F.x, (F.y + Tiles.x) / Count);
float2 Dx = ddx(Footprint);
float2 Dy = ddy(Footprint);
[branch] if (On <= 0 || any(F < 0) || any(F > 1)) return Glow;
float2 T = float2(F.x, (saturate(F.y) + Tiles.x) / Count);
float4 Face = FaceGlowMap.SampleGrad(FaceGlowMapSampler, T, Dx, Dy);
return lerp(Glow, Face.rgb, saturate(Face.a));"""

# Wet ichor/slime coat (fx-6): slow downward-scrolling wet rivulets in pre-skinned local space where wet.png
# (WetMask) is painted, so it moves cleanly with skeletal limbs and never breaks across UV seams. Returns
# (BendLocal.xyz, WetCover). Branch-skipped at zero GPU cost when WetStrength <= 0 or WetMask == 0.
WET_FLOW = """float W = saturate(Mask) * saturate(Strength);
[branch] if (W <= 0.001) return float4(0, 0, 0, 0);
float Flow = Time * max(FlowSpeed, 0.0) * 16.0;
float3 P = Position * float3(0.32, 0.32, 0.14);
float S1 = sin(P.x * 2.1 + P.y * 1.7 + sin(P.z * 0.9 + Flow * 0.25));
float S2 = sin(P.x * 3.7 - P.y * 2.9 + cos(P.z * 1.3 + Flow * 0.18));
float Streak = saturate(0.5 + 0.5 * S1 * S2);
float DropPhase = P.z * 1.8 + Flow * 0.35 + S1 * 1.4;
float DropWave = 0.5 + 0.5 * sin(DropPhase);
float Rivulet = saturate(Streak * (0.45 + 0.55 * pow(DropWave, 2.2)));
float dZ = cos(DropPhase) * 1.8 * Streak;
float dXY = cos(P.x * 2.1 + P.y * 1.7) * 1.4;
float3 Bend = float3(dXY, -dXY * 0.7, dZ) * (0.14 * W);
return float4(Bend, W * (0.55 + 0.45 * Rivulet));"""

# The markings' glow (fx.json marking_glow, here MarkingsGlow): the mark's own colour where it covers the skin,
# at a fixed on-screen brightness (the caller compensates exposure, as for EmissiveMap), so tattoos that read as
# paint by day stand out once it is dark. 0 (the default) keeps them paint.
MARKINGS_GLOW = """float A = saturate(Marks.a) * saturate(Strength) * saturate(Mask.r);
return Marks.rgb * (A * max(Glow, 0));"""

# Wind through the fur (fx.json fur_sway_cm, here FurSway): the weather's travelling gust fronts,
# the ones foliage, rain and the pavilion canvas follow, push the fur downwind, and a finer ruffle
# stirs it even in still air. The vertex weight (Fur) runs from 0 at a tuft's root to 1 at its tip, so
# the body holds still while the tufts stream. Everything else is a function of position alone: the
# fur cards' hard edges and UV seams split vertices that share a position, and anything per vertex
# (its normal) would push the copies apart and open cracks. The offset is bounded so a storm never
# inflates the body. Sway is in the mesh's own centimetres: a creature drawn at twice the size sways
# twice as far.
FUR_WIND = """float Mask = saturate(Fur) * Sway * length(Scale) * (1 - saturate(Reduced));
[branch] if (Mask <= 0) return float3(0, 0, 0);
float Strength = saturate(length(Wind.xy));
float2 Direction = Strength > .0001 ? Wind.xy / length(Wind.xy) : float2(1, 0);
float2 AcrossDirection = float2(-Direction.y, Direction.x);
float2 Absolute = Position.xy + WorldOrigin.xy;
float Along = dot(Absolute, Direction) + PhaseOffset.x;
float Across = dot(Absolute, AcrossDirection) + PhaseOffset.y;
float Gust = AcWindDrive(AcWindPhase(Along, Time) + .25 * sin(Across * .001));
float Phase = dot(Absolute, float2(.09, .07)) + Position.z * .08;
float Ruffle = sin(Phase - Time * (2.3 + 3 * Strength)) * sin(dot(Absolute, float2(-.05, .11)) - Time * 1.7);
float Lift = sin(Phase * 1.3 + 1.7 - Time * (1.9 + 2.5 * Strength));
float3 Offset = float3(Direction * Strength * (.45 + .9 * Gust), 0)
              + float3(AcrossDirection * Ruffle, .5 * Lift) * (.15 + .45 * Strength);
Offset *= min(1, 1.5 / max(length(Offset), .0001));
return Offset * Mask;"""

# Shared mail (#4485): interlocked rings drawn where a payload's mail.png (MailMask) is set, so armour concepts and models
# keep mail as a plain panel. Rings sit on a staggered grid MailPitchCm apart in the mesh's own (pre-skinned)
# centimetres, projected along each local axis and blended by the normal, so they keep one size across UV islands and
# move with the mesh. Returns the local-space normal bend (xyz) and ring cover (w: 1 on a ring's crown, 0 in a gap),
# faded to a flat mid cover where a ring is smaller than a pixel. The base colour (and its palette recolour) shows
# through; the rings only shade it.
MAIL_RINGS = """float Pitch = max(Pitch_, 0.05);
// Derivatives before the branch: how many rings one pixel spans.
float Fade = saturate(1.5 - 6.0 * max(length(fwidth(Position)) / Pitch, 1e-4));
[branch] if (Mask <= 0) return float4(0, 0, 0, 0);
float3 W = pow(abs(Normal), 4);
W /= max(W.x + W.y + W.z, 1e-4);
float3 Bend = 0;
float Cover = 0;
for (int Axis = 0; Axis < 3; ++Axis)
{
    float2 P = (Axis == 0 ? Position.yz : (Axis == 1 ? Position.xz : Position.xy)) / Pitch;
    float Best = 0;
    float2 Slope = 0;
    float Row0 = floor(P.y / 0.5);
    for (int Row = -1; Row <= 1; ++Row)
    {
        float RowIndex = Row0 + Row;
        float Shift = 0.5 * fmod(abs(RowIndex), 2.0);
        float Column0 = floor(P.x - Shift);
        for (int Column = -1; Column <= 2; ++Column)
        {
            float2 Centre = float2(Column0 + Column + Shift, RowIndex * 0.5);
            float2 Offset = P - Centre;
            float Distance = max(length(Offset), 1e-4);
            float T = (Distance - 0.42) / 0.11;
            float Height = sqrt(saturate(1 - T * T));
            if (Height > Best)
            {
                Best = Height;
                Slope = Offset / Distance * (-T / max(Height, 0.2));
            }
        }
    }
    float3 Bend3 = Axis == 0 ? float3(0, Slope.x, Slope.y) : (Axis == 1 ? float3(Slope.x, 0, Slope.y) : float3(Slope.x, Slope.y, 0));
    Bend += W[Axis] * Bend3 * Fade;
    Cover += W[Axis] * lerp(0.55, Best, Fade);
}
return float4(Bend * Mask, Cover);"""



def data_texture(name, rgba):
    """A 1x1 linear data texture of one RGBA value: a PBR master's default for a map the payload may lack."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    path = ROOT + '/' + name
    texture = unreal.load_asset(path)
    if texture is None:
        def chunk(kind, data):
            return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
        png = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', 1, 1, 8, 6, 0, 0, 0)) +
               chunk(b'IDAT', zlib.compress(bytes((0,) + tuple(rgba)))) + chunk(b'IEND', b''))
        # Imported from the project's Saved/, so the asset records a project-relative source path, never a machine's.
        imports = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'GeneratedImport'
        imports.mkdir(parents=True, exist_ok=True)
        source = imports / (name + '.png')
        source.write_bytes(png)
        task = unreal.AssetImportTask()
        task.set_editor_property('filename', str(source))
        task.set_editor_property('destination_path', ROOT)
        task.set_editor_property('destination_name', name)
        task.set_editor_property('automated', True)
        task.set_editor_property('save', False)
        tools.import_asset_tasks([task])
        texture = unreal.load_asset(path)
    if texture is None:
        raise RuntimeError('Could not create data texture ' + name)
    texture.set_editor_property('srgb', False)
    texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
    unreal.EditorAssetLibrary.save_loaded_asset(texture)
    return texture


def neutral_data_texture():
    """The constant data texture the PBR masters' normal/roughness/metallic samples default to."""
    return data_texture('T_CreaturePilotDataDefault', (128, 128, 255, 255))


def node(material, kind, x, y):
    return unreal.MaterialEditingLibrary.create_material_expression(material, kind, x, y)


def wire(source, output, target, input_name):
    if not unreal.MaterialEditingLibrary.connect_material_expressions(source, output, target, input_name):
        raise RuntimeError('Failed material connection: ' + input_name)


def scalar(material, name, value, x, y):
    parameter = node(material, unreal.MaterialExpressionScalarParameter, x, y)
    parameter.set_editor_property('parameter_name', name)
    parameter.set_editor_property('default_value', value)
    return parameter


def custom(material, description, code, output_type, inputs, x, y, includes=()):
    """A Custom node with `inputs` (name -> source expression, or (expression, output))."""
    expression = node(material, unreal.MaterialExpressionCustom, x, y)
    expression.set_editor_property('description', description)
    expression.set_editor_property('output_type', output_type)
    expression.set_editor_property('include_file_paths', list(includes))
    pins = []
    for name in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property('input_name', name)
        pins.append(pin)
    expression.set_editor_property('inputs', pins)
    expression.set_editor_property('code', code)
    for name, source in inputs.items():
        source, output = source if isinstance(source, tuple) else (source, '')
        wire(source, output, expression, name)
    return expression


def collection(material, path, name, x, y):
    parameter = node(material, unreal.MaterialExpressionCollectionParameter, x, y)
    parameter.set_editor_property('collection', unreal.load_asset(path))
    parameter.set_editor_property('parameter_name', name)
    return parameter


def region_mask(material, coordinates):
    """The payload's region mask (RegionMask: R skin, G cloth, B metal, the rest leather; A how much a texel is
    tinted)."""
    mask = node(material, unreal.MaterialExpressionTextureSampleParameter2D, -650, 1100)
    mask.set_editor_property('parameter_name', 'RegionMask')
    mask.set_editor_property('texture', unreal.load_asset('/Engine/EngineResources/Black'))
    mask.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    wire(coordinates, '', mask, 'UVs')
    return mask


def region_tints(material, base, mask, base_output='RGB'):
    """The region mask weighs one tint per channel, over the share of the tint its alpha gives."""
    inputs = {'Base': (base, base_output), 'Mask': (mask, 'RGBA')}
    for pin, parameter in (('Skin', 'TintSkin'), ('Cloth', 'TintCloth'), ('Metal', 'TintMetal'), ('Leather', 'TintLeather')):
        tint = node(material, unreal.MaterialExpressionVectorParameter, -420, 1100 + len(inputs) * 80)
        tint.set_editor_property('parameter_name', parameter)
        tint.set_editor_property('default_value', unreal.LinearColor(1, 1, 1, 1))
        inputs[pin] = tint
    reach = node(material, unreal.MaterialExpressionVectorParameter, -420, 1060)
    reach.set_editor_property('parameter_name', 'TintRegions')
    reach.set_editor_property('default_value', unreal.LinearColor(0, 0, 0, 0))
    inputs['Regions'] = (reach, 'RGBA')
    return custom(material, 'RegionTints', REGION_TINTS, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -40, 1100)


def markings(material, tinted, base, mask, coordinates):
    """The live variant's markings (MARKINGS) over the tinted skin; off (MarkingsStrength 0) until a pilot paints.
    Returns the base colour and the markings' exposure-compensated glow (MARKINGS_GLOW, MarkingsGlow)."""
    marks = node(material, unreal.MaterialExpressionTextureSampleParameter2D, -650, 2300)
    marks.set_editor_property('parameter_name', 'MarkingsMap')
    marks.set_editor_property('texture', unreal.load_asset('/Engine/EngineResources/Black'))
    marks.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    wire(coordinates, '', marks, 'UVs')
    strength = scalar(material, 'MarkingsStrength', 0.0, -420, 2300)
    inputs = {'Tinted': tinted, 'Base': base, 'Mask': (mask, 'RGB'), 'Marks': (marks, 'RGBA'),
              'Strength': strength, 'DetailLuma': scalar(material, 'MarkingsDetailLuma', 0.5, -420, 2360)}
    colour = custom(material, 'CreatureMarkings', MARKINGS, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, 200, 1100)
    glow = custom(material, 'CreatureMarkingsGlow', MARKINGS_GLOW, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                  {'Marks': (marks, 'RGBA'), 'Mask': (mask, 'RGB'), 'Strength': strength,
                   'Glow': scalar(material, 'MarkingsGlow', 0.0, -420, 2420)}, 200, 1240)
    exposure = node(material, unreal.MaterialExpressionEyeAdaptationInverse, 200, 1320)
    compensated = node(material, unreal.MaterialExpressionMultiply, 400, 1260)
    wire(glow, '', compensated, 'A')
    wire(exposure, '', compensated, 'B')
    return colour, compensated


def face(material, colour, coordinates):
    """The live look's face tile (FACE) over the authored base colour; off (FaceOn 0) until a pilot picks one.
    Returns it and the face's inputs, which the glow (emissive) reads too."""
    rect = node(material, unreal.MaterialExpressionVectorParameter, -1100, 2600)
    rect.set_editor_property('parameter_name', 'FaceRect')
    rect.set_editor_property('default_value', unreal.LinearColor(0, 0, 0, 0))
    tiles = node(material, unreal.MaterialExpressionVectorParameter, -1100, 2680)
    tiles.set_editor_property('parameter_name', 'FaceTiles')
    tiles.set_editor_property('default_value', unreal.LinearColor(0, 1, 0, 0))
    faces = node(material, unreal.MaterialExpressionTextureObjectParameter, -900, 2600)
    faces.set_editor_property('parameter_name', 'FaceMap')
    faces.set_editor_property('texture', unreal.load_asset('/Engine/EngineResources/Black'))
    faces.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    on = scalar(material, 'FaceOn', 0.0, -650, 2800)
    drawn = custom(material, 'CreatureFace', FACE, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                   {'Base': colour, 'FaceMap': faces, 'Uv': coordinates, 'Rect': (rect, 'RGBA'),
                    'Tiles': (tiles, 'RGBA'), 'On': on}, -420, 2600)
    return drawn, {'Rect': (rect, 'RGBA'), 'Tiles': (tiles, 'RGBA'), 'On': on}


def texture_object(material, name, x, y):
    """A colour texture object parameter, black by default."""
    texture = node(material, unreal.MaterialExpressionTextureObjectParameter, x, y)
    texture.set_editor_property('parameter_name', name)
    texture.set_editor_property('texture', unreal.load_asset('/Engine/EngineResources/Black'))
    texture.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    return texture


def emissive(material, base, face_inputs, pre_pos, base_output=''):
    """A Remastered item part standing in for a luminous retail surface glows in its own colour
    (AcItemReplacement sets GlowScale from the retail surface; 0 everywhere else). A creature's
    optional emissive.png (EmissiveMap: its glowing eyes) glows at a fixed on-screen brightness,
    compensated for exposure like the pavilion's lit paper, so it reads alike by day and night.
    Under a look's face tile the face's glow tile (FaceGlowMap, FACE_GLOW) stands in for it."""
    glow = scalar(material, 'GlowScale', 0.0, -220, 860)
    surface = node(material, unreal.MaterialExpressionMultiply, 40, 860)
    wire(base, base_output, surface, 'A')
    wire(glow, '', surface, 'B')
    coordinates = node(material, unreal.MaterialExpressionTextureCoordinate, -900, 940)
    live_cloth = node(material, unreal.MaterialExpressionVectorParameter, -900, 1480)
    live_cloth.set_editor_property('parameter_name', 'LiveClothColor')
    live_cloth.set_editor_property('default_value', unreal.LinearColor(0, 0, 0, 0))
    sample = custom(material, 'CreatureGlow', FACE_GLOW, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                    {'EmissiveMap': texture_object(material, 'EmissiveMap', -900, 1020),
                     'FaceGlowMap': texture_object(material, 'FaceGlowMap', -900, 1100), 'Uv': coordinates,
                     'Time': node(material, unreal.MaterialExpressionTime, -900, 1180),
                     'Where': node(material, unreal.MaterialExpressionObjectPositionWS, -900, 1240),
                     'Period': scalar(material, 'GlowPulsePeriod', 4.0, -900, 1300),
                     'Depth': scalar(material, 'GlowPulseDepth', 0.0, -900, 1360),
                     'Position': pre_pos,
                     'WaveSpeed': scalar(material, 'GlowWaveSpeed', 0.0, -900, 1420),
                     'MagmaFlow': scalar(material, 'MagmaFlow', 0.0, -900, 1450),
                     'TintClothOn': scalar(material, 'EmissiveTintCloth', 0.0, -900, 1540),
                     'LiveCloth': (live_cloth, 'RGBA'),
                     **face_inputs}, -650, 940)
    strength = scalar(material, 'EmissiveStrength', 1.0, -420, 1000)
    scaled = node(material, unreal.MaterialExpressionMultiply, -220, 940)
    wire(sample, '', scaled, 'A')
    wire(strength, '', scaled, 'B')
    exposure = node(material, unreal.MaterialExpressionEyeAdaptationInverse, -220, 1020)
    compensated = node(material, unreal.MaterialExpressionMultiply, 40, 960)
    wire(scaled, '', compensated, 'A')
    wire(exposure, '', compensated, 'B')
    total = node(material, unreal.MaterialExpressionAdd, 240, 900)
    wire(surface, '', total, 'A')
    wire(compensated, '', total, 'B')
    return total


def occupant_ambient(material, colour, output=''):
    """The occupant glow the streamer writes into custom primitive data 1 (AcWorldStreamerEnvCells.cpp):
    ac.NightCharacterAmbient on an animated actor outdoors at night, ac.InteriorObjectAmbient on an object
    in a building. Albedo-shaped and already exposure-compensated, the runtime masters' InteriorCellAmbient
    term. A creature pilot copies it from the driver it draws in place of; a Remastered item part carries it
    on its own primitive. This is the readability floor its retail stand-in gets (#3204), not the room fill
    ADR 0041 keeps off authored world art."""
    ambient = scalar(material, 'InteriorCellAmbient', 0.0, -220, 1240)
    ambient.set_editor_property('use_custom_primitive_data', True)
    ambient.set_editor_property('primitive_data_index', 1)
    glow = node(material, unreal.MaterialExpressionMultiply, 40, 1240)
    wire(colour, output, glow, 'A')
    wire(ambient, '', glow, 'B')
    return glow


def object_scale(material, x, y):
    """The primitive's local X axis in world space; its length is the drawn scale (uniform for a pilot)."""
    axis = node(material, unreal.MaterialExpressionConstant3Vector, x - 200, y)
    axis.set_editor_property('constant', unreal.LinearColor(1, 0, 0, 1))
    to_world = node(material, unreal.MaterialExpressionTransform, x, y)
    to_world.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL)
    to_world.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    wire(axis, '', to_world, '')
    return to_world


def fur_wind(material):
    """The mesh's per-vertex sway weight rides the vertex colour's red channel (0 at a tuft's root, 1
    at its tip); a mesh without one draws white, so fx.json may only sway a mesh that has it."""
    weights = node(material, unreal.MaterialExpressionVertexColor, -650, 1500)
    inputs = {'Fur': (weights, 'R'), 'Sway': scalar(material, 'FurSway', 0.0, -420, 1500),
              'Wind': collection(material, WEATHER_MPC, 'BiomeWind', -420, 1560),
              'Reduced': collection(material, WEATHER_MPC, 'BiomeReducedMotion', -420, 1620),
              'PhaseOffset': collection(material, WEATHER_MPC, 'WindPhaseOffset', -420, 1680),
              'WorldOrigin': collection(material, WORLD_MPC, 'WorldOriginCm', -420, 1740),
              'Position': node(material, unreal.MaterialExpressionWorldPosition, -420, 1800),
              'Time': node(material, unreal.MaterialExpressionTime, -420, 1860),
              'Scale': object_scale(material, -420, 1980)}
    return custom(material, 'CreatureFurWind', FUR_WIND, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -40, 1500,
                  includes=('/Plugin/AcBridge/Private/AcWindField.ush',))


MAGMA_HEAVE = """[branch] if (MagmaFlow <= 0.001) return float3(0.0, 0.0, 0.0);
float4 Em = EmissiveMap.SampleLevel(EmissiveMapSampler, Uv, 0);
float FlowMask = saturate((1.0 - Em.a) * 1.8);
float Lava = max(Em.r, max(Em.g, Em.b)) * FlowMask;
if (Lava <= 0.04) return float3(0.0, 0.0, 0.0);
float T = Time * MagmaFlow;
float3 P = PrePos * 0.14;
float B1 = sin(P.z * 2.1 + T * 1.55 + sin(P.x * 2.4 - P.y * 2.0));
float B2 = cos(P.x * 3.0 - P.z * 2.5 - T * 2.10 + cos(P.y * 2.7));
float Heave = pow(saturate(0.54 + 0.32 * B1 + 0.22 * B2), 1.45);
float ScaleLen = max(length(ScaleAxis), 0.05);
float Amount = smoothstep(0.08, 0.72, Lava) * (0.75 + 3.45 * Heave) * ScaleLen;
return normalize(NormalWS) * Amount;"""


def magma_heave(material, coordinates):
    """Pressurized outward volcanic swell strictly over molten lava fissures/blisters (EmissiveMap) when MagmaFlow > 0."""
    inputs = {
        'EmissiveMap': texture_object(material, 'EmissiveMap', -420, 2140),
        'Uv': coordinates,
        'PrePos': node(material, unreal.MaterialExpressionPreSkinnedPosition, -420, 2220),
        'NormalWS': node(material, unreal.MaterialExpressionVertexNormalWS, -420, 2280),
        'ScaleAxis': object_scale(material, -420, 2340),
        'MagmaFlow': scalar(material, 'MagmaFlow', 0.0, -420, 2400),
        'Time': node(material, unreal.MaterialExpressionTime, -420, 2460),
    }
    return custom(material, 'MagmaHeave', MAGMA_HEAVE, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, 180, 2220)


def data_parameter(material, name, x, y):
    """A texture object parameter the recolour reads texel by texel (Load), defaulting to a black data texture."""
    parameter = node(material, unreal.MaterialExpressionTextureObjectParameter, x, y)
    parameter.set_editor_property('parameter_name', name)
    parameter.set_editor_property('texture', data_texture('T_CreaturePilotMailDefault', (0, 0, 0, 255)))
    parameter.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    return parameter


def recolour(material, base, coordinates, source):
    """The loot recolour of a Remastered item, worn piece or garment (#4408, Shaders/Private/AcItemRecolor.ush): the
    alias hue shift and the palette tint over the authored base colour, each off until AcItemRecolor turns it on, so
    a creature pays two uniform branches. source is the swapped UV every map samples at."""
    inputs = {'Base': (base, 'RGB'), 'Uv': coordinates, 'SourceUv': source,
              'Hue': data_parameter(material, 'RecolorHue', -1100, -420),
              'HueTable': data_parameter(material, 'RecolorHueTable', -1100, -340),
              'HueOn': scalar(material, 'RecolorHueOn', 0.0, -1100, -260),
              'Regions': data_parameter(material, 'RecolorRegions', -1100, -180),
              'Palette': data_parameter(material, 'RecolorPalette', -1100, -100),
              'PaletteOn': scalar(material, 'RecolorPaletteOn', 0.0, -1100, -20),
              'IndexScale': scalar(material, 'RecolorIndexScale', 255.0, -1100, 60)}
    return custom(material, 'ItemRecolor',
                  'return AcItemRecolor(Base, Uv, SourceUv, Hue, HueTable, HueOn, Regions, Palette, PaletteOn, '
                  'IndexScale);', unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -420, -200,
                  includes=(RECOLOUR_INCLUDE,))


def authored_pbr_graph(material, neutral):
    """The authored payload's map samples (BaseColor, NormalMap, RoughnessMap, MetallicMap, AoMap, keyed by parameter
    name, and its Occlusion value), its recoloured base colour (recolour(): use it, not the BaseColor sample) and its
    world-space normal, turned to the side the camera sees: the shared front of the PBR masters. Returns (samples,
    facing, coordinates, colour)."""
    coordinates = node(material, unreal.MaterialExpressionTextureCoordinate, -1300, 0)
    coordinates.set_editor_property('coordinate_index', 0)
    # A surface swap (#3254) samples every map at another pixel's UV; the mip follows the drawn UV's own footprint,
    # so the seams between swapped islands do not drop to a coarse mip.
    source = custom(material, 'ItemRecolorUv', 'return AcItemRecolorUv(Uv, Swap, On);',
                    unreal.CustomMaterialOutputType.CMOT_FLOAT2,
                    {'Uv': coordinates, 'Swap': data_parameter(material, 'RecolorSwap', -1100, 160),
                     'On': scalar(material, 'RecolorSwapOn', 0.0, -1100, 240)}, -900, 0, includes=(RECOLOUR_INCLUDE,))
    ddx = node(material, unreal.MaterialExpressionDDX, -900, 120)
    wire(coordinates, '', ddx, '')
    ddy = node(material, unreal.MaterialExpressionDDY, -900, 180)
    wire(coordinates, '', ddy, '')
    samples = {}
    for index, parameter in enumerate(('BaseColor', 'NormalMap', 'RoughnessMap', 'MetallicMap')):
        sample = node(material, unreal.MaterialExpressionTextureSampleParameter2D, -650, index * 220)
        sample.set_editor_property('parameter_name', parameter)
        sample.set_editor_property('texture', unreal.load_asset('/Engine/EngineResources/WhiteSquareTexture') if index == 0 else neutral)
        sample.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR if index == 0 else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        sample.set_editor_property('mip_value_mode', unreal.TextureMipValueMode.TMVM_DERIVATIVE)
        wire(source, '', sample, 'UVs')
        wire(ddx, '', sample, 'DDX(UVs)')
        wire(ddy, '', sample, 'DDY(UVs)')
        samples[parameter] = sample
    occlusion_sample(material, samples, source, ddx, ddy)
    # The export reflects X and flips UV V. Its bitangent is consequently the
    # negative reflected Blender bitangent: invert tangent-normal Y once here.
    scale = node(material, unreal.MaterialExpressionConstant3Vector, -420, 390)
    scale.set_editor_property('constant', unreal.LinearColor(2, -2, 2, 1))
    bias = node(material, unreal.MaterialExpressionConstant3Vector, -220, 390)
    bias.set_editor_property('constant', unreal.LinearColor(-1, 1, -1, 1))
    multiply = node(material, unreal.MaterialExpressionMultiply, -420, 220)
    add = node(material, unreal.MaterialExpressionAdd, -220, 220)
    normal = node(material, unreal.MaterialExpressionNormalize, -40, 220)
    wire(samples['NormalMap'], 'RGB', multiply, 'A')
    wire(scale, '', multiply, 'B')
    wire(multiply, '', add, 'A')
    wire(bias, '', add, 'B')
    wire(add, '', normal, 'VectorInput')
    # Match the established world-space facing correction for the live skinned
    # tangent basis (see build_runtime_content_base.py), now with the detail map.
    to_world = node(material, unreal.MaterialExpressionTransform, 160, 220)
    to_world.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_TANGENT)
    to_world.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    wire(normal, '', to_world, '')
    facing = surface_weather_graph.visible_side_normal(material, to_world, 360, 220)
    colour = recolour(material, samples['BaseColor'], coordinates, source)
    return samples, facing, coordinates, colour


def occlusion_sample(material, samples, source, ddx, ddy):
    """The payload's baked occlusion (AoMap, ao.png at half the roughness map's size, #8962), white where a payload has
    none: adds the AoMap sample and its Occlusion value to samples."""
    ao = node(material, unreal.MaterialExpressionTextureSampleParameter2D, -650, 880)
    ao.set_editor_property('parameter_name', 'AoMap')
    ao.set_editor_property('texture', data_texture('T_CreaturePilotAoDefault', (255, 255, 255, 255)))
    ao.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    ao.set_editor_property('mip_value_mode', unreal.TextureMipValueMode.TMVM_DERIVATIVE)
    wire(source, '', ao, 'UVs')
    wire(ddx, '', ao, 'DDX(UVs)')
    wire(ddy, '', ao, 'DDY(UVs)')
    samples['AoMap'] = ao
    samples['Occlusion'] = (ao, 'R')


def ambient_occlusion(material, occlusion):
    """The payload's baked occlusion (occlusion_sample()'s Occlusion) raised to AoStrength. The #8962 pilot (tusker-plate,
    broad-sword, night) read the baked map as faint at 1; 2 makes the plate rims and the crossguard joint read."""
    return custom(material, 'AmbientOcclusion', 'return pow(max(Occlusion, 0.001), max(Strength, 0));',
                  unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                  {'Occlusion': occlusion, 'Strength': scalar(material, 'AoStrength', 2.0, -220, 1160)}, -40, 1120)


def interpolated(material, kind, x, y):
    """A vertex-shader-only value (the pre-skinned position or normal) carried to the pixel shader."""
    source = node(material, kind, x - 200, y)
    carried = node(material, unreal.MaterialExpressionVertexInterpolator, x, y)
    wire(source, '', carried, '')
    return carried


def mail(material, samples, facing, colour, pre_pos, pre_nrm):
    """The shared mail (MAIL_RINGS) over the authored surface (colour: the recoloured base colour): returns (base
    colour, normal, roughness, metallic) expressions, each the authored one where MailMask is black."""
    coordinates = node(material, unreal.MaterialExpressionTextureCoordinate, -900, 1900)
    mask = node(material, unreal.MaterialExpressionTextureSampleParameter2D, -650, 1900)
    mask.set_editor_property('parameter_name', 'MailMask')
    # No mail unless the payload has a mask: a black linear default (mail.png loads linear, bakes to BC4).
    mask.set_editor_property('texture', data_texture('T_CreaturePilotMailDefault', (0, 0, 0, 255)))
    mask.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    wire(coordinates, '', mask, 'UVs')
    rings = custom(material, 'MailRings', MAIL_RINGS, unreal.CustomMaterialOutputType.CMOT_FLOAT4, {
        'Mask': (mask, 'R'),
        'Position': pre_pos,
        'Normal': pre_nrm,
        'Pitch_': scalar(material, 'MailPitchCm', 1.1, -420, 2120)}, -40, 1960)
    bend_local = node(material, unreal.MaterialExpressionComponentMask, 160, 1960)
    for channel, keep in zip('rgba', (True, True, True, False)):
        bend_local.set_editor_property(channel, keep)
    wire(rings, '', bend_local, '')
    bend_world = node(material, unreal.MaterialExpressionTransform, 340, 1960)
    bend_world.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL)
    bend_world.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    wire(bend_local, '', bend_world, '')
    inputs = {'Base': colour, 'Facing': facing, 'Bend': bend_world, 'Rings': rings,
              'Mask': (mask, 'R'), 'Rough': (samples['RoughnessMap'], 'R'), 'Metal': (samples['MetallicMap'], 'R'),
              'Strength': scalar(material, 'MailBend', 0.6, 340, 2120),
              'RingRough': scalar(material, 'MailRoughness', 0.38, 340, 2180),
              'Gap': scalar(material, 'MailGapShade', 0.3, 340, 2240)}
    # One Custom node per output keeps the blend in one place: each returns its own channel of the mail.
    blend = """float M = saturate(Mask);
float C = saturate(Rings.w);
%s"""
    base = custom(material, 'MailBase', blend % 'return Base * lerp(1, lerp(Gap, 1, C), M);',
                  unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, 560, 1900)
    normal = custom(material, 'MailNormal', blend % 'return normalize(Facing + Bend * Strength * M);',
                    unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, 560, 1980)
    roughness = custom(material, 'MailRoughness', blend % 'return lerp(Rough, lerp(0.8, RingRough, C), M);',
                       unreal.CustomMaterialOutputType.CMOT_FLOAT1, inputs, 560, 2060)
    metallic = custom(material, 'MailMetallic', blend % 'return lerp(Metal, 0.9 * C, M);',
                      unreal.CustomMaterialOutputType.CMOT_FLOAT1, inputs, 560, 2140)
    return base, normal, roughness, metallic


def predator_surface(material, base, normal, roughness, coordinates, pre_pos):
    """fx-6 biological surface response: opt-in dielectric specular + glossy chitin grazing Fresnel
    (SurfaceSpecular) and glistening wet ichor coat with downward scrolling rivulets (WetMask + WetStrength).
    All parameters default to 0, leaving existing creatures untouched (specular stays 0)."""
    wet_mask = node(material, unreal.MaterialExpressionTextureSampleParameter2D, -420, 2320)
    wet_mask.set_editor_property('parameter_name', 'WetMask')
    wet_mask.set_editor_property('texture', data_texture('T_CreaturePilotMailDefault', (0, 0, 0, 255)))
    wet_mask.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    wire(coordinates, '', wet_mask, 'UVs')
    wet_strength = scalar(material, 'WetStrength', 0.0, -420, 2420)
    wet_flow_speed = scalar(material, 'WetFlowSpeed', 0.0, -420, 2480)
    wet_darkening = scalar(material, 'WetDarkening', 0.0, -420, 2540)
    surface_spec = scalar(material, 'SurfaceSpecular', 0.0, -420, 2600)
    flow = custom(material, 'WetFlow', WET_FLOW, unreal.CustomMaterialOutputType.CMOT_FLOAT4, {
        'Mask': (wet_mask, 'R'),
        'Strength': wet_strength,
        'FlowSpeed': wet_flow_speed,
        'Position': pre_pos,
        'Time': node(material, unreal.MaterialExpressionTime, -420, 2660)}, -40, 2380)
    bend_local = node(material, unreal.MaterialExpressionComponentMask, 160, 2380)
    for channel, keep in zip('rgba', (True, True, True, False)):
        bend_local.set_editor_property(channel, keep)
    wire(flow, '', bend_local, '')
    bend_world = node(material, unreal.MaterialExpressionTransform, 340, 2380)
    bend_world.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL)
    bend_world.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    wire(bend_local, '', bend_world, '')
    cam_vec = node(material, unreal.MaterialExpressionCameraVectorWS, 340, 2480)
    inputs = {'Base': base, 'Facing': normal, 'Bend': bend_world, 'Flow': flow,
              'Mask': (wet_mask, 'R'), 'Strength': wet_strength, 'Darkening': wet_darkening,
              'Rough': roughness, 'SurfaceSpec': surface_spec, 'CamVec': cam_vec}
    out_base = custom(
        material, 'WetBase',
        'float C = saturate(Flow.w);'
        'float3 Dark = Base * (1.0 - saturate(Darkening) * C);'
        'float Gloss = pow(saturate(1.0 - Rough), 2.2);'
        'float Rim = pow(1.0 - saturate(dot(normalize(Facing), normalize(CamVec))), 3.8) * saturate(SurfaceSpec) * Gloss;'
        'return Dark + (Dark * 0.55 + float3(0.06, 0.04, 0.04)) * (Rim * 0.45);',
        unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, 560, 2300)
    out_normal = custom(
        material, 'WetNormal',
        'return normalize(Facing + Bend);',
        unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, 560, 2380)
    out_rough = custom(
        material, 'WetRoughness',
        'float W = saturate(Mask) * saturate(Strength);'
        'float C = saturate(Flow.w);'
        'return lerp(Rough, lerp(0.09, 0.03, C), W);',
        unreal.CustomMaterialOutputType.CMOT_FLOAT1, inputs, 560, 2460)
    out_spec = custom(
        material, 'SurfaceSpecularOut',
        'float C = saturate(Flow.w);'
        'float BaseSpec = saturate(SurfaceSpec) * lerp(1.0, 0.22, saturate(Rough));'
        'return saturate(lerp(BaseSpec, 0.90, C));',
        unreal.CustomMaterialOutputType.CMOT_FLOAT1, inputs, 560, 2540)
    return out_base, out_normal, out_rough, out_spec


def build_saliva():
    """M_CreatureSaliva: the drool a creature's fx.json hangs from its mouth (AcCreaturePilotDrool), drawn
    as instanced ellipsoids. Clear and glossy: see-through face-on, denser and catching the light at
    its edges, the way a wet thread reads."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    edit = unreal.MaterialEditingLibrary
    material = unreal.load_asset(ROOT + '/M_CreatureSaliva')
    if material is None:
        material = tools.create_asset('M_CreatureSaliva', ROOT, unreal.Material, unreal.MaterialFactoryNew())
    with batch(material) as graph:
        clear_expressions(material)
        quiet(material, 'blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        quiet(material, 'translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
        quiet(material, 'used_with_instanced_static_meshes', True)
        colour = node(material, unreal.MaterialExpressionConstant3Vector, -400, 0)
        colour.set_editor_property('constant', unreal.LinearColor(0.72, 0.74, 0.66, 1))
        fresnel = node(material, unreal.MaterialExpressionFresnel, -600, 200)
        fresnel.set_editor_property('exponent', 2.5)
        opacity = node(material, unreal.MaterialExpressionLinearInterpolate, -300, 200)
        for value, pin in ((0.35, 'A'), (0.9, 'B')):
            constant = node(material, unreal.MaterialExpressionConstant, -500, 160 if pin == 'A' else 260)
            constant.set_editor_property('r', value)
            wire(constant, '', opacity, pin)
        wire(fresnel, '', opacity, 'Alpha')
        roughness = node(material, unreal.MaterialExpressionConstant, -300, 360)
        roughness.set_editor_property('r', 0.08)
        specular = node(material, unreal.MaterialExpressionConstant, -300, 440)
        specular.set_editor_property('r', 0.9)
        for source, prop in ((colour, unreal.MaterialProperty.MP_BASE_COLOR), (opacity, unreal.MaterialProperty.MP_OPACITY),
                             (roughness, unreal.MaterialProperty.MP_ROUGHNESS), (specular, unreal.MaterialProperty.MP_SPECULAR)):
            if not edit.connect_material_property(source, '', prop):
                raise RuntimeError('Failed saliva connection')
    if graph.errors:
        raise RuntimeError('Saliva material compile failed: ' + str(graph.errors))
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('CREATURE_SALIVA_READY ' + material.get_path_name())


def build_acid_drool():
    """M_CreatureAcidDrool: corrosive bile-green Olthoi acid for fx-6 drool_style='acid' (AcCreaturePilotDrool),
    matching weapon-acid's M_AcWeaponAcidDrop look: murky dark-green core, bright sickly yellow-green wet rim,
    crisp wet specular highlight, and a restrained exposure-compensated rim glow so it reads in dark hives too."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    edit = unreal.MaterialEditingLibrary
    material = unreal.load_asset(ROOT + '/M_CreatureAcidDrool')
    if material is None:
        material = tools.create_asset('M_CreatureAcidDrool', ROOT, unreal.Material, unreal.MaterialFactoryNew())
    with batch(material) as graph:
        clear_expressions(material)
        quiet(material, 'blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        quiet(material, 'translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
        quiet(material, 'used_with_instanced_static_meshes', True)
        fresnel = node(material, unreal.MaterialExpressionFresnel, -620, 120)
        fresnel.set_editor_property('exponent', 2.0)
        core = node(material, unreal.MaterialExpressionConstant3Vector, -620, -80)
        core.set_editor_property('constant', unreal.LinearColor(0.08, 0.24, 0.02, 1))
        rim = node(material, unreal.MaterialExpressionConstant3Vector, -620, 20)
        rim.set_editor_property('constant', unreal.LinearColor(0.58, 0.92, 0.10, 1))
        colour = node(material, unreal.MaterialExpressionLinearInterpolate, -320, -20)
        wire(core, '', colour, 'A')
        wire(rim, '', colour, 'B')
        wire(fresnel, '', colour, 'Alpha')
        opacity = node(material, unreal.MaterialExpressionLinearInterpolate, -320, 180)
        for value, pin in ((0.72, 'A'), (0.98, 'B')):
            constant = node(material, unreal.MaterialExpressionConstant, -520, 150 if pin == 'A' else 230)
            constant.set_editor_property('r', value)
            wire(constant, '', opacity, pin)
        wire(fresnel, '', opacity, 'Alpha')
        roughness = node(material, unreal.MaterialExpressionConstant, -320, 320)
        roughness.set_editor_property('r', 0.05)
        specular = node(material, unreal.MaterialExpressionConstant, -320, 400)
        specular.set_editor_property('r', 0.95)
        # Subtle exposure-compensated rim glow matching M_AcWeaponAcidDrop so acid reads in dark Olthoi hives.
        glow_scale = node(material, unreal.MaterialExpressionConstant, -520, 480)
        glow_scale.set_editor_property('r', 0.55)
        glow_rgb = node(material, unreal.MaterialExpressionMultiply, -320, 480)
        wire(colour, '', glow_rgb, 'A')
        wire(glow_scale, '', glow_rgb, 'B')
        exposure = node(material, unreal.MaterialExpressionEyeAdaptationInverse, -320, 560)
        emissive_out = node(material, unreal.MaterialExpressionMultiply, -120, 500)
        wire(glow_rgb, '', emissive_out, 'A')
        wire(exposure, '', emissive_out, 'B')
        for source, prop in ((colour, unreal.MaterialProperty.MP_BASE_COLOR),
                             (opacity, unreal.MaterialProperty.MP_OPACITY),
                             (roughness, unreal.MaterialProperty.MP_ROUGHNESS),
                             (specular, unreal.MaterialProperty.MP_SPECULAR),
                             (emissive_out, unreal.MaterialProperty.MP_EMISSIVE_COLOR)):
            if not edit.connect_material_property(source, '', prop):
                raise RuntimeError('Failed acid drool connection')
    if graph.errors:
        raise RuntimeError('Acid drool material compile failed: ' + str(graph.errors))
    import material_weather_intent
    material_weather_intent.exempt(material, 'character')
    material_weather_intent.require(material, ROOT + '/M_CreatureAcidDrool')
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('CREATURE_ACID_DROOL_READY ' + material.get_path_name())


def build_blood_drool():
    """M_CreatureBloodDrool: thick glossy arterial blood for fx-6 drool_style='blood' and per-point
    style='blood' (AcCreaturePilotDrool): deep venous-crimson core, wet translucent ruby Fresnel rim,
    and razor-sharp wet specular catchlights without emissive glow so it stays grounded at night."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    edit = unreal.MaterialEditingLibrary
    material = unreal.load_asset(ROOT + '/M_CreatureBloodDrool')
    if material is None:
        material = tools.create_asset('M_CreatureBloodDrool', ROOT, unreal.Material, unreal.MaterialFactoryNew())
    with batch(material) as graph:
        clear_expressions(material)
        quiet(material, 'blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        quiet(material, 'translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
        quiet(material, 'used_with_instanced_static_meshes', True)
        fresnel = node(material, unreal.MaterialExpressionFresnel, -620, 120)
        fresnel.set_editor_property('exponent', 2.2)
        core = node(material, unreal.MaterialExpressionConstant3Vector, -620, -80)
        core.set_editor_property('constant', unreal.LinearColor(0.055, 0.003, 0.003, 1))
        rim = node(material, unreal.MaterialExpressionConstant3Vector, -620, 20)
        rim.set_editor_property('constant', unreal.LinearColor(0.36, 0.012, 0.010, 1))
        colour = node(material, unreal.MaterialExpressionLinearInterpolate, -320, -20)
        wire(core, '', colour, 'A')
        wire(rim, '', colour, 'B')
        wire(fresnel, '', colour, 'Alpha')
        opacity = node(material, unreal.MaterialExpressionLinearInterpolate, -320, 180)
        for value, pin in ((0.84, 'A'), (0.99, 'B')):
            constant = node(material, unreal.MaterialExpressionConstant, -520, 150 if pin == 'A' else 230)
            constant.set_editor_property('r', value)
            wire(constant, '', opacity, pin)
        wire(fresnel, '', opacity, 'Alpha')
        roughness = node(material, unreal.MaterialExpressionConstant, -320, 320)
        roughness.set_editor_property('r', 0.04)
        specular = node(material, unreal.MaterialExpressionConstant, -320, 400)
        specular.set_editor_property('r', 0.96)
        for source, prop in ((colour, unreal.MaterialProperty.MP_BASE_COLOR),
                             (opacity, unreal.MaterialProperty.MP_OPACITY),
                             (roughness, unreal.MaterialProperty.MP_ROUGHNESS),
                             (specular, unreal.MaterialProperty.MP_SPECULAR)):
            if not edit.connect_material_property(source, '', prop):
                raise RuntimeError('Failed blood drool connection')
    if graph.errors:
        raise RuntimeError('Blood drool material compile failed: ' + str(graph.errors))
    import material_weather_intent
    material_weather_intent.exempt(material, 'character')
    material_weather_intent.require(material, ROOT + '/M_CreatureBloodDrool')
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('CREATURE_BLOOD_DROOL_READY ' + material.get_path_name())


def build_magma_bridge():
    """M_CreatureMagmaBridge: viscous, continuously flowing molten-magma joint bridges for fx-7 bindings.style='magma'
    (AcCreaturePilotBindings procedural mesh). Seamless cylindrical magma currents scroll along UV.y from upper/core
    boulders into lower/limb boulders, with dark charred volcanic basalt slag ribbons clinging near the rock collars
    and tearing open into incandescent orange-gold molten cores through the stretched necks."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    edit = unreal.MaterialEditingLibrary
    material = unreal.load_asset(ROOT + '/M_CreatureMagmaBridge')
    if material is None:
        material = tools.create_asset('M_CreatureMagmaBridge', ROOT, unreal.Material, unreal.MaterialFactoryNew())
    surface_code = r'''
float NeckHeat = saturate(VCol.r);
float Seed = VCol.g;
float StretchHeat = saturate(VCol.b);
float Thick = saturate(VAlpha);
float Angle = Uv.x * 6.2831853;
float2 Ring = float2(cos(Angle), sin(Angle));
// Strictly constant per-strand speed: never multiply Time by a frame-varying parameter like StretchHeat,
// or stretching a limb jumps the phase by Time * dStretch and rapidly scrolls the texture.
float FlowSpeed = 1.45 + (1.0 - Thick) * 0.25;
float FlowV = Uv.y * 3.0 - Time * FlowSpeed + Seed * 19.3;
// Seamless cylindrical domain-warped lava convection along the strand.
float W1 = sin(Ring.x * 2.4 + FlowV * 1.45 + sin(Ring.y * 2.1 - FlowV * 0.90));
float W2 = cos(Ring.y * 2.9 - FlowV * 2.05 + cos(Ring.x * 2.3 + FlowV * 1.20));
float W3 = sin((Ring.x - Ring.y) * 3.6 + FlowV * 3.25 + Time * 0.95);
float Field = saturate(0.50 + 0.30 * W1 + 0.24 * W2 + 0.16 * W3);
// Charred volcanic basalt slag ribbons ride the outer surface and tear open into fiery molten lava
// where the bridge necks down or stretches during limb swings.
float CrustBias = lerp(0.20, 0.48, Thick) * lerp(1.16, 0.64, NeckHeat) * (1.0 - 0.32 * StretchHeat);
float Molten = smoothstep(CrustBias, CrustBias + 0.34, Field);
float HotCore = smoothstep(0.62, 0.94, Field + 0.12 * NeckHeat + 0.12 * StretchHeat);
float Rim = pow(1.0 - saturate(dot(normalize(NormalWS), normalize(CamVec))), 1.75);
// Match M_CreaturePilotPbr linear-space volcanic blackbody exactly (rich crimson -> lava orange -> hot gold,
// never pale bleached cream).
float3 Crust = float3(0.018, 0.006, 0.005);
float3 DeepRed = float3(0.24, 0.004, 0.0005);
float3 Orange = float3(0.95, 0.088, 0.0018);
float3 Gold = float3(1.00, 0.31, 0.010);
float3 Lava = lerp(DeepRed, Orange, smoothstep(0.06, 0.58, Molten));
Lava = lerp(Lava, Gold, HotCore * 0.78);
float3 Col = lerp(Crust, Lava, Molten * (1.0 - Rim * 0.32));
float Glow = Molten * lerp(0.65, 1.45, HotCore) * (0.82 + 0.24 * NeckHeat + 0.20 * StretchHeat) * (1.0 - Rim * 0.28);
return float4(Col, Glow);
'''
    wpo_code = r'''
float Neck = saturate(VCol.r);
float Seed = VCol.g;
float Angle = Uv.x * 6.2831853;
float2 Ring = float2(cos(Angle), sin(Angle));
float FlowV = Uv.y * 3.4 - Time * 2.25 + Seed * 19.3;
float Ripple = sin(FlowV * 2.1 + Ring.x * 2.4) * 0.6 + cos(FlowV * 3.3 - Ring.y * 2.6) * 0.4;
return normalize(NormalWS) * (Ripple * 0.85 * Neck);
'''
    with batch(material) as graph:
        clear_expressions(material)
        quiet(material, 'blend_mode', unreal.BlendMode.BLEND_OPAQUE)
        uv = node(material, unreal.MaterialExpressionTextureCoordinate, -760, -180)
        vcol = node(material, unreal.MaterialExpressionVertexColor, -760, -80)
        normal_ws = node(material, unreal.MaterialExpressionVertexNormalWS, -760, 40)
        cam_vec = node(material, unreal.MaterialExpressionCameraVectorWS, -760, 140)
        time_node = node(material, unreal.MaterialExpressionTime, -760, 240)
        glow_param = scalar(material, 'BridgeGlow', 1.35, -200, 320)
        surf = custom(
            material, 'MagmaBridgeSurface', surface_code, unreal.CustomMaterialOutputType.CMOT_FLOAT4,
            {'Uv': uv, 'VCol': vcol, 'VAlpha': (vcol, 'A'), 'NormalWS': normal_ws,
             'CamVec': cam_vec, 'Time': time_node},
            -440, 0)
        wpo = custom(
            material, 'MagmaBridgeWpo', wpo_code, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
            {'Uv': uv, 'VCol': vcol, 'NormalWS': normal_ws, 'Time': time_node},
            -440, 380)
        rgb = node(material, unreal.MaterialExpressionComponentMask, -200, -60)
        for ch, keep in zip('rgba', (True, True, True, False)):
            rgb.set_editor_property(ch, keep)
        wire(surf, '', rgb, '')
        heat = node(material, unreal.MaterialExpressionComponentMask, -200, 80)
        for ch, keep in zip('rgba', (False, False, False, True)):
            heat.set_editor_property(ch, keep)
        wire(surf, '', heat, '')
        base_scale = node(material, unreal.MaterialExpressionConstant, -200, -160)
        base_scale.set_editor_property('r', 0.36)
        base_col = node(material, unreal.MaterialExpressionMultiply, 20, -100)
        wire(rgb, '', base_col, 'A')
        wire(base_scale, '', base_col, 'B')
        # Wet glassy specular on exposed liquid lava, matte volcanic basalt on cooled slag ribbons.
        heat_sat = node(material, unreal.MaterialExpressionSaturate, -20, 40)
        wire(heat, '', heat_sat, '')
        rough_slag = node(material, unreal.MaterialExpressionConstant, -20, -10)
        rough_slag.set_editor_property('r', 0.82)
        rough_lava = node(material, unreal.MaterialExpressionConstant, -20, 110)
        rough_lava.set_editor_property('r', 0.16)
        roughness = node(material, unreal.MaterialExpressionLinearInterpolate, 160, 20)
        wire(rough_slag, '', roughness, 'A')
        wire(rough_lava, '', roughness, 'B')
        wire(heat_sat, '', roughness, 'Alpha')
        specular = node(material, unreal.MaterialExpressionConstant, 160, 120)
        specular.set_editor_property('r', 0.88)
        glow_scaled = node(material, unreal.MaterialExpressionMultiply, 20, 200)
        wire(heat, '', glow_scaled, 'A')
        wire(glow_param, '', glow_scaled, 'B')
        glow_rgb = node(material, unreal.MaterialExpressionMultiply, 160, 220)
        wire(rgb, '', glow_rgb, 'A')
        wire(glow_scaled, '', glow_rgb, 'B')
        exposure = node(material, unreal.MaterialExpressionEyeAdaptationInverse, 160, 320)
        emissive_out = node(material, unreal.MaterialExpressionMultiply, 320, 240)
        wire(glow_rgb, '', emissive_out, 'A')
        wire(exposure, '', emissive_out, 'B')
        for source, prop in ((base_col, unreal.MaterialProperty.MP_BASE_COLOR),
                             (roughness, unreal.MaterialProperty.MP_ROUGHNESS),
                             (specular, unreal.MaterialProperty.MP_SPECULAR),
                             (emissive_out, unreal.MaterialProperty.MP_EMISSIVE_COLOR),
                             (wpo, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)):
            if not edit.connect_material_property(source, '', prop):
                raise RuntimeError('Failed magma bridge connection')
    if graph.errors:
        raise RuntimeError('Magma bridge material compile failed: ' + str(graph.errors))
    import material_weather_intent
    material_weather_intent.exempt(material, 'character')
    material_weather_intent.require(material, ROOT + '/M_CreatureMagmaBridge')
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('CREATURE_MAGMA_BRIDGE_READY ' + material.get_path_name())


def build_magma_spatter():
    """M_CreatureMagmaSpatter: flung molten magma globs & cooling ground splatter puddles for fx-7 bindings.style='magma'
    (AcCreaturePilotBindings ISM). Organic lumpy 3D WPO turns airborne spheres into heavy irregular lava gobs and
    grounded spheres into irregular volcanic splatter puddles that cool smoothly from incandescent orange-gold to
    crusted dark basalt via PerInstanceCustomData (0=Heat, 1=Seed, 2=Grounded, 3=Age)."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    edit = unreal.MaterialEditingLibrary
    material = unreal.load_asset(ROOT + '/M_CreatureMagmaSpatter')
    if material is None:
        material = tools.create_asset('M_CreatureMagmaSpatter', ROOT, unreal.Material, unreal.MaterialFactoryNew())
    wpo_code = r'''
float3 Offset = WorldPos - ObjectPos;
float Rad = length(Offset);
float3 Dir = normalize(NormalWS);
float S = Seed * 37.0;
// Irregular splat lobes on grounded puddles; heavy churning lumps while airborne.
float3 P = Dir * 2.8 + float3(S, S * 0.71, S * 1.33);
float L1 = sin(P.x * 2.3 + cos(P.z * 1.9 + P.y * 2.1));
float L2 = cos(P.y * 3.1 - sin(P.x * 2.5 - P.z * 2.2));
float Lump = L1 * 0.62 + L2 * 0.38;
float3 Disp = Dir * (Rad * lerp(0.26, 0.32, Grounded) * Lump);
Disp.z *= lerp(1.0, 0.28, Grounded);
return Disp;
'''
    surf_code = r'''
float S = Seed * 41.0;
float3 P = WorldPos * 0.30 + float3(S, S * 0.63, Time * 0.45);
float W1 = sin(P.x * 2.1 + sin(P.z * 1.8 + P.y * 1.6));
float W2 = cos(P.y * 2.7 - sin(P.z * 2.4 - P.x * 1.9));
float W3 = sin((P.x - P.y) * 3.5 + P.z * 3.0);
float Field = saturate(0.50 + 0.28 * W1 + 0.22 * W2 + 0.14 * W3);
// As Heat cools from 1 -> 0 on the ground, charred volcanic basalt crust overtakes the molten cracks.
float Cool = saturate(Heat);
float CrustCut = lerp(0.92, 0.22, Cool);
float Molten = smoothstep(CrustCut, CrustCut + 0.32, Field) * smoothstep(0.02, 0.25, Cool);
float HotCore = smoothstep(0.58, 0.92, Field) * Cool;
float Rim = pow(1.0 - saturate(dot(normalize(NormalWS), normalize(CamVec))), 1.75);
float3 Crust = float3(0.018, 0.007, 0.006);
float3 DeepRed = float3(0.24, 0.004, 0.0005);
float3 Orange = float3(0.95, 0.088, 0.0018);
float3 Gold = float3(1.00, 0.31, 0.010);
float3 Lava = lerp(DeepRed, Orange, smoothstep(0.06, 0.58, Molten));
Lava = lerp(Lava, Gold, HotCore * 0.80);
float3 Col = lerp(Crust, Lava, Molten * (1.0 - Rim * 0.26));
float Glow = Molten * lerp(0.55, 1.55, HotCore) * Cool * (1.0 - Rim * 0.22);
return float4(Col, Glow);
'''
    with batch(material) as graph:
        clear_expressions(material)
        quiet(material, 'blend_mode', unreal.BlendMode.BLEND_OPAQUE)
        quiet(material, 'used_with_instanced_static_meshes', True)
        world_pos = node(material, unreal.MaterialExpressionWorldPosition, -780, -180)
        obj_pos = node(material, unreal.MaterialExpressionObjectPositionWS, -780, -280)
        normal_ws = node(material, unreal.MaterialExpressionVertexNormalWS, -780, -60)
        cam_vec = node(material, unreal.MaterialExpressionCameraVectorWS, -780, 40)
        time_node = node(material, unreal.MaterialExpressionTime, -780, 140)
        def inst(index, y, default_val):
            expr = node(material, unreal.MaterialExpressionPerInstanceCustomData, -780, y)
            expr.set_editor_property('data_index', index)
            expr.set_editor_property('const_default_value', default_val)
            return expr
        heat_in = inst(0, 240, 1.0)
        seed_in = inst(1, 320, 0.0)
        grounded_in = inst(2, 400, 0.0)
        glow_param = scalar(material, 'SpatterGlow', 1.0, -200, 320)
        surf = custom(
            material, 'MagmaSpatterSurface', surf_code, unreal.CustomMaterialOutputType.CMOT_FLOAT4,
            {'WorldPos': world_pos, 'NormalWS': normal_ws, 'CamVec': cam_vec, 'Time': time_node,
             'Heat': heat_in, 'Seed': seed_in, 'Grounded': grounded_in},
            -440, 0)
        wpo = custom(
            material, 'MagmaSpatterWpo', wpo_code, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
            {'WorldPos': world_pos, 'ObjectPos': obj_pos, 'NormalWS': normal_ws,
             'Seed': seed_in, 'Grounded': grounded_in},
            -440, 380)
        rgb = node(material, unreal.MaterialExpressionComponentMask, -200, -60)
        for ch, keep in zip('rgba', (True, True, True, False)):
            rgb.set_editor_property(ch, keep)
        wire(surf, '', rgb, '')
        glow_val = node(material, unreal.MaterialExpressionComponentMask, -200, 80)
        for ch, keep in zip('rgba', (False, False, False, True)):
            glow_val.set_editor_property(ch, keep)
        wire(surf, '', glow_val, '')
        base_scale = node(material, unreal.MaterialExpressionConstant, -200, -160)
        base_scale.set_editor_property('r', 0.36)
        base_col = node(material, unreal.MaterialExpressionMultiply, 20, -100)
        wire(rgb, '', base_col, 'A')
        wire(base_scale, '', base_col, 'B')
        glow_sat = node(material, unreal.MaterialExpressionSaturate, -20, 40)
        wire(glow_val, '', glow_sat, '')
        rough_slag = node(material, unreal.MaterialExpressionConstant, -20, -10)
        rough_slag.set_editor_property('r', 0.85)
        rough_lava = node(material, unreal.MaterialExpressionConstant, -20, 110)
        rough_lava.set_editor_property('r', 0.16)
        roughness = node(material, unreal.MaterialExpressionLinearInterpolate, 160, 20)
        wire(rough_slag, '', roughness, 'A')
        wire(rough_lava, '', roughness, 'B')
        wire(glow_sat, '', roughness, 'Alpha')
        specular = node(material, unreal.MaterialExpressionConstant, 160, 120)
        specular.set_editor_property('r', 0.88)
        glow_scaled = node(material, unreal.MaterialExpressionMultiply, 20, 200)
        wire(glow_val, '', glow_scaled, 'A')
        wire(glow_param, '', glow_scaled, 'B')
        glow_rgb = node(material, unreal.MaterialExpressionMultiply, 160, 220)
        wire(rgb, '', glow_rgb, 'A')
        wire(glow_scaled, '', glow_rgb, 'B')
        exposure = node(material, unreal.MaterialExpressionEyeAdaptationInverse, 160, 320)
        emissive_out = node(material, unreal.MaterialExpressionMultiply, 320, 240)
        wire(glow_rgb, '', emissive_out, 'A')
        wire(exposure, '', emissive_out, 'B')
        for source, prop in ((base_col, unreal.MaterialProperty.MP_BASE_COLOR),
                             (roughness, unreal.MaterialProperty.MP_ROUGHNESS),
                             (specular, unreal.MaterialProperty.MP_SPECULAR),
                             (emissive_out, unreal.MaterialProperty.MP_EMISSIVE_COLOR),
                             (wpo, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)):
            if not edit.connect_material_property(source, '', prop):
                raise RuntimeError('Failed magma spatter connection')
    if graph.errors:
        raise RuntimeError('Magma spatter material compile failed: ' + str(graph.errors))
    import material_weather_intent
    material_weather_intent.exempt(material, 'character')
    material_weather_intent.require(material, ROOT + '/M_CreatureMagmaSpatter')
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('CREATURE_MAGMA_SPATTER_READY ' + material.get_path_name())


def build_binding():
    """M_CreatureBinding: recessed volumetric amber-gold core glow tucked inside fractured floating-construct
    joints (fx-7 bindings, AcCreaturePilotBindings). Camera-independent soft volumetric sphere falloff with
    depth fade and slow churning turbulence so warm light shines through the irregular cracks between the
    floating granite chunks without forming ropes, rings, or outer smoke."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    edit = unreal.MaterialEditingLibrary
    material = unreal.load_asset(ROOT + '/M_CreatureBinding')
    if material is None:
        material = tools.create_asset('M_CreatureBinding', ROOT, unreal.Material, unreal.MaterialFactoryNew())
    glow_code = r'''
struct CoreNoise
{
    float Hash(float2 p)
    {
        return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
    }
    float Noise(float2 p)
    {
        float2 i = floor(p);
        float2 f = frac(p);
        f = f * f * (3.0 - 2.0 * f);
        return lerp(lerp(Hash(i), Hash(i + float2(1, 0)), f.x),
                    lerp(Hash(i + float2(0, 1)), Hash(i + float2(1, 1)), f.x), f.y);
    }
};
CoreNoise n;
float NdotV = saturate(dot(normalize(NormalWS), normalize(ToEye)));
float3 L = normalize(LocalNormal);
float S = Seed * 41.0;
float2 Coord = float2(atan2(L.y, L.x) * 1.1 + Clock * 0.22 + S, L.z * 2.4 - Clock * 0.35 + S * 0.7);
float N1 = n.Noise(Coord * 1.8);
float N2 = n.Noise(Coord * 4.1 - Clock * 0.4 + N1 * 1.2);
float Turb = 0.62 + 0.56 * (N1 * 0.6 + N2 * 0.4);
float Contact = saturate((SceneDepth - PixelDepth) / 14.0);
float Pulse = 0.90 + 0.10 * sin(Clock * 2.6 + PulsePhase);
float HotCore = pow(NdotV, 5.2) * CoreHeat * 0.62;
float WarmBody = pow(NdotV, 2.8) * lerp(0.18, 0.30, CoreHeat) * Turb;
float3 HotGold = saturate(Color.rgb * 1.25 + float3(0.42, 0.38, 0.28));
float3 SoftGold = float3(Color.r * 0.72, Color.g * 0.58, Color.b * 0.24);
float3 Rgb = lerp(SoftGold, Color.rgb, saturate(NdotV * 1.15 + Turb * 0.15));
Rgb = lerp(Rgb, HotGold, saturate(HotCore * 1.15));
return Rgb * (HotCore + WarmBody) * Contact * Pulse * Alpha * Strength;
'''
    with batch(material) as graph:
        clear_expressions(material)
        quiet(material, 'blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
        quiet(material, 'shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
        quiet(material, 'two_sided', False)
        quiet(material, 'used_with_instanced_static_meshes', True)
        colour = node(material, unreal.MaterialExpressionVectorParameter, -700, -180)
        colour.set_editor_property('parameter_name', 'BindingColour')
        colour.set_editor_property('default_value', unreal.LinearColor(0.96, 0.60, 0.12, 1.0))
        strength = scalar(material, 'BindingStrength', 1.05, -700, -20)
        clock = node(material, unreal.MaterialExpressionTime, -700, 80)
        normal_ws = node(material, unreal.MaterialExpressionVertexNormalWS, -860, 160)
        local_nrm = node(material, unreal.MaterialExpressionTransform, -640, 160)
        local_nrm.set_editor_property('transform_source_type',
                                      unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
        local_nrm.set_editor_property('transform_type',
                                      unreal.MaterialVectorCoordTransform.TRANSFORM_INSTANCE)
        wire(normal_ws, '', local_nrm, '')
        to_eye = node(material, unreal.MaterialExpressionCameraVectorWS, -700, 260)
        def inst(index, y):
            expr = node(material, unreal.MaterialExpressionPerInstanceCustomData, -700, y)
            expr.set_editor_property('data_index', index)
            return expr
        alpha = inst(0, 340)
        seed = inst(1, 400)
        core_heat = inst(2, 460)
        pulse_phase = inst(3, 520)
        scene_depth = node(material, unreal.MaterialExpressionSceneDepth, -700, 580)
        pixel_depth = node(material, unreal.MaterialExpressionPixelDepth, -700, 640)
        glow = custom(material, 'Binding recessed core glow', glow_code,
                      unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                      {'NormalWS': normal_ws, 'LocalNormal': local_nrm, 'ToEye': to_eye, 'Clock': clock,
                       'Color': (colour, ''), 'Strength': strength, 'Alpha': alpha, 'Seed': seed,
                       'CoreHeat': core_heat, 'PulsePhase': pulse_phase,
                       'SceneDepth': scene_depth, 'PixelDepth': pixel_depth}, -220, 180)
        exposure = node(material, unreal.MaterialExpressionEyeAdaptationInverse, 80, 180)
        wire(glow, '', exposure, 'LightValueInput')
        if not edit.connect_material_property(exposure, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR):
            raise RuntimeError('Failed binding emissive connection')
    if graph.errors:
        raise RuntimeError('Binding material compile failed: ' + str(graph.errors))
    import material_weather_intent
    material_weather_intent.exempt(material, 'character')
    material_weather_intent.require(material, ROOT + '/M_CreatureBinding')
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('CREATURE_BINDING_READY ' + material.get_path_name())


def build_magic_mote():
    """M_CreatureMagicMote: tiny twinkling incandescent starlight motes spiraling inward around floating
    construct joint gaps (fx-7 bindings, AcCreaturePilotBindings). Pinpoint white-gold core + soft amber
    halo so it reads cleanly as swirling arcane sparks from every angle."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    edit = unreal.MaterialEditingLibrary
    material = unreal.load_asset(ROOT + '/M_CreatureMagicMote')
    if material is None:
        material = tools.create_asset('M_CreatureMagicMote', ROOT, unreal.Material, unreal.MaterialFactoryNew())
    mote_code = r'''
float NdotV = saturate(dot(normalize(NormalWS), normalize(ToEye)));
float Core = pow(NdotV, 6.5);
float Halo = pow(NdotV, 2.0) * 0.34;
float Shimmer = 0.78 + 0.22 * sin(Clock * 13.0 + Seed * 57.0);
float3 HotCore = saturate(Color.rgb * 1.45 + float3(0.55, 0.48, 0.30));
float3 Rgb = lerp(Color.rgb, HotCore, saturate(Core * 1.6));
return Rgb * (Core * 2.8 + Halo) * Shimmer * Alpha * Strength;
'''
    with batch(material) as graph:
        clear_expressions(material)
        quiet(material, 'blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
        quiet(material, 'shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
        quiet(material, 'two_sided', False)
        quiet(material, 'used_with_instanced_static_meshes', True)
        colour = node(material, unreal.MaterialExpressionVectorParameter, -680, -140)
        colour.set_editor_property('parameter_name', 'MoteColour')
        colour.set_editor_property('default_value', unreal.LinearColor(0.95, 0.62, 0.16, 1.0))
        strength = scalar(material, 'MoteStrength', 1.15, -680, 20)
        clock = node(material, unreal.MaterialExpressionTime, -680, 120)
        normal_ws = node(material, unreal.MaterialExpressionVertexNormalWS, -680, 200)
        to_eye = node(material, unreal.MaterialExpressionCameraVectorWS, -680, 280)
        alpha = node(material, unreal.MaterialExpressionPerInstanceCustomData, -680, 360)
        alpha.set_editor_property('data_index', 0)
        seed = node(material, unreal.MaterialExpressionPerInstanceCustomData, -680, 420)
        seed.set_editor_property('data_index', 1)
        glow = custom(material, 'Binding magic mote starlight', mote_code,
                      unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                      {'NormalWS': normal_ws, 'ToEye': to_eye, 'Clock': clock,
                       'Color': (colour, ''), 'Strength': strength, 'Alpha': alpha, 'Seed': seed}, -220, 140)
        exposure = node(material, unreal.MaterialExpressionEyeAdaptationInverse, 80, 140)
        wire(glow, '', exposure, 'LightValueInput')
        if not edit.connect_material_property(exposure, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR):
            raise RuntimeError('Failed magic mote emissive connection')
    if graph.errors:
        raise RuntimeError('Magic mote material compile failed: ' + str(graph.errors))
    import material_weather_intent
    material_weather_intent.exempt(material, 'character')
    material_weather_intent.require(material, ROOT + '/M_CreatureMagicMote')
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('CREATURE_MAGIC_MOTE_READY ' + material.get_path_name())


def build_stone_dust():
    """M_CreatureStoneDust: feathery dry granite-flour wisps shedding off floating construct undersides
    (fx-7 bindings, AcCreaturePilotBindings). Samples Unreal's 3D Perlin-Worley volumetric cloud textures
    with wide soft ramps so dust breaks into organic billows with neither circular-billboard edges nor
    grid-noise camo patches; falling mineral grit is rendered as real 3D cleaved rock crumbs."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    edit = unreal.MaterialEditingLibrary
    material = unreal.load_asset(ROOT + '/M_CreatureStoneDust')
    if material is None:
        material = tools.create_asset('M_CreatureStoneDust', ROOT, unreal.Material, unreal.MaterialFactoryNew())
    shape_vol = unreal.load_asset('/Engine/EngineSky/VolumetricClouds/T_VolumeNoiseShape64')
    erode_vol = unreal.load_asset('/Engine/EngineSky/VolumetricClouds/T_VolumeNoiseErosion32')
    if shape_vol is None or erode_vol is None:
        raise RuntimeError('Missing Engine volumetric cloud noise textures for M_CreatureStoneDust')
    opacity_code = r'''
float NdotV = saturate(dot(normalize(NormalWS), normalize(ToEye)));
float d = 1.0 - NdotV;
float Contact = saturate((SceneDepth - PixelDepth) / 14.0);
float3 SeedOff = float3(Seed * 3.71, Seed * 2.13, Seed * 5.29);
float3 WNorm = AnchoredPos / 512.0;
float3 Drift = float3(0.0, 0.0, Clock * 0.08 + Life * 0.22);
float4 Shape = ShapeVol.SampleLevel(ShapeVolSampler, WNorm * 9.0 + Drift + SeedOff, 0.0);
float3 Warp = (Shape.rgb - 0.5) * 0.34;
float4 Erode = ErodeVol.SampleLevel(ErodeVolSampler, WNorm * 27.0 + Warp + Drift * 1.35 + SeedOff * 1.7, 0.0);
float Cloud = Shape.r * 0.52 + Shape.g * 0.28 + Erode.r * 0.20;
float Fine = Erode.r * 0.50 + Erode.g * 0.32 + Erode.b * 0.18;
// Wide feathery transitions (never steep thresholds, never a flat solid center disc).
float Edge = 1.0 - smoothstep(0.06, 0.94, d + (Cloud - 0.5) * 0.72);
float Wisps = smoothstep(0.18 + Life * 0.34, 0.84 + Life * 0.12, Cloud * 0.62 + Fine * 0.38);
float Thick = Edge * Wisps;
return saturate(Thick * Opacity * Contact);
'''
    color_code = r'''
float Tone = 0.80 + 0.20 * frac(Seed * 19.73);
float TopShade = 0.76 + 0.32 * saturate(normalize(NormalWS).z * 0.5 + 0.5);
return Color.rgb * Tone * TopShade;
'''
    with batch(material) as graph:
        clear_expressions(material)
        quiet(material, 'blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        quiet(material, 'translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
        quiet(material, 'two_sided', False)
        quiet(material, 'used_with_instanced_static_meshes', True)
        colour = node(material, unreal.MaterialExpressionVectorParameter, -640, -160)
        colour.set_editor_property('parameter_name', 'DustColour')
        colour.set_editor_property('default_value', unreal.LinearColor(0.48, 0.44, 0.38, 1.0))
        import precision_field
        normal_ws = node(material, unreal.MaterialExpressionVertexNormalWS, -820, -20)
        anchored_pos = precision_field.add_tile_anchored_position_cm(
            lambda cls, x, y: node(material, cls, x, y), WORLD_MPC, 512.0, -640, -80)
        shape_tex = node(material, unreal.MaterialExpressionTextureObject, -820, 500)
        shape_tex.set_editor_property('texture', shape_vol)
        shape_tex.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        erode_tex = node(material, unreal.MaterialExpressionTextureObject, -820, 620)
        erode_tex.set_editor_property('texture', erode_vol)
        erode_tex.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        def inst(index, y):
            expr = node(material, unreal.MaterialExpressionPerInstanceCustomData, -640, y)
            expr.set_editor_property('data_index', index)
            return expr
        life = inst(0, 140)
        seed = inst(1, 200)
        opacity_in = inst(2, 260)
        base_col = custom(material, 'Stone dust tint', color_code, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                          {'Color': (colour, ''), 'NormalWS': normal_ws, 'Seed': seed},
                          -240, -120)
        alpha_out = custom(material, 'Stone dust cloud', opacity_code, unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                           {'NormalWS': normal_ws, 'AnchoredPos': anchored_pos,
                            'ToEye': node(material, unreal.MaterialExpressionCameraVectorWS, -640, 60),
                            'Clock': node(material, unreal.MaterialExpressionTime, -640, 100),
                            'Life': life, 'Seed': seed, 'Opacity': opacity_in,
                            'SceneDepth': node(material, unreal.MaterialExpressionSceneDepth, -640, 390),
                            'PixelDepth': node(material, unreal.MaterialExpressionPixelDepth, -640, 450),
                            'ShapeVol': shape_tex, 'ErodeVol': erode_tex},
                           -240, 180)
        roughness = node(material, unreal.MaterialExpressionConstant, -240, 360)
        roughness.set_editor_property('r', 0.96)
        specular = node(material, unreal.MaterialExpressionConstant, -240, 430)
        specular.set_editor_property('r', 0.14)
        for source, prop in ((base_col, unreal.MaterialProperty.MP_BASE_COLOR),
                             (alpha_out, unreal.MaterialProperty.MP_OPACITY),
                             (roughness, unreal.MaterialProperty.MP_ROUGHNESS),
                             (specular, unreal.MaterialProperty.MP_SPECULAR)):
            if not edit.connect_material_property(source, '', prop):
                raise RuntimeError('Failed stone dust connection')
    if graph.errors:
        raise RuntimeError('Stone dust material compile failed: ' + str(graph.errors))
    import material_weather_intent
    material_weather_intent.exempt(material, 'character')
    material_weather_intent.require(material, ROOT + '/M_CreatureStoneDust')
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('CREATURE_STONE_DUST_READY ' + material.get_path_name())


def build_stone_chip():
    """M_CreatureStoneChip: high-contrast fractured granite mineral grain and 3D procedural bump relief on the
    craggy cleaved rock shard mesh (fx-7 bindings, AcCreaturePilotBindings). Local 3D coordinates are packed into
    VertexColor.rgb so grain and micro-bump stay seamless and rigid as each shard tumbles."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    edit = unreal.MaterialEditingLibrary
    material = unreal.load_asset(ROOT + '/M_CreatureStoneChip')
    if material is None:
        material = tools.create_asset('M_CreatureStoneChip', ROOT, unreal.Material, unreal.MaterialFactoryNew())
    granite_code = r'''
struct RockNoise
{
    float Hash(float3 p)
    {
        return frac(sin(dot(p, float3(127.1, 311.7, 74.7))) * 43758.5453);
    }
    float Noise(float3 p)
    {
        float3 i = floor(p);
        float3 f = frac(p);
        f = f * f * (3.0 - 2.0 * f);
        float n000 = Hash(i + float3(0, 0, 0));
        float n100 = Hash(i + float3(1, 0, 0));
        float n010 = Hash(i + float3(0, 1, 0));
        float n110 = Hash(i + float3(1, 1, 0));
        float n001 = Hash(i + float3(0, 0, 1));
        float n101 = Hash(i + float3(1, 0, 1));
        float n011 = Hash(i + float3(0, 1, 1));
        float n111 = Hash(i + float3(1, 1, 1));
        float nx00 = lerp(n000, n100, f.x);
        float nx10 = lerp(n010, n110, f.x);
        float nx01 = lerp(n001, n101, f.x);
        float nx11 = lerp(n011, n111, f.x);
        return lerp(lerp(nx00, nx10, f.y), lerp(nx01, nx11, f.y), f.z);
    }
};
RockNoise n;
float3 P = (LocalPos * 2.0 - 1.0) * 14.0 + float3(Seed * 23.0, Seed * 41.0, Seed * 17.0);
float Macro = n.Noise(P * 0.55);
float Mid = n.Noise(P * 1.8 + 5.1);
float Fine = n.Noise(P * 4.8 + 11.7);
float Grit = n.Noise(P * 12.0 + 2.3);
float Fbm = Macro * 0.34 + Mid * 0.30 + Fine * 0.24 + Grit * 0.12;
// High-contrast dark charcoal-obsidian granite + crisp pale quartz/feldspar mineral flecks matching the main boulders.
float Crack = smoothstep(0.20, 0.03, abs(Macro - 0.5) * 1.45 + abs(Mid - 0.5) * 0.65);
float Biotite = smoothstep(0.44, 0.12, Fine * 0.60 + Grit * 0.40);
float QuartzSpeck = smoothstep(0.70, 0.86, Grit * 0.56 + Fine * 0.44);
float MicroVein = smoothstep(0.06, 0.01, abs(Mid - 0.52 + (Fine - 0.5) * 0.25)) * smoothstep(0.45, 0.75, Macro);
float Shade = lerp(0.14, 0.96, pow(Fbm, 1.35)) * (1.0 - Biotite * 0.68) * (1.0 - Crack * 0.76);
float3 Base = Color.rgb * Shade;
float3 Mineral = float3(0.42, 0.40, 0.37);
float3 Rgb = lerp(Base, Mineral, saturate(QuartzSpeck * 0.62 + MicroVein * 0.55));
float Rough = lerp(0.92, 0.30, saturate(QuartzSpeck * 0.85 + MicroVein * 0.75 + smoothstep(0.64, 0.88, Fine) * 0.28));
Rough = lerp(Rough, 0.96, Crack);
return float4(Rgb, Rough);
'''
    bounce_code = r'''
float3 CoreVec = float3(CoreX, CoreY, CoreZ);
float Intensity = length(CoreVec);
if (Intensity < 0.001) { return float3(0.0, 0.0, 0.0); }
float3 CoreDir = CoreVec / Intensity;
// Strictly illuminate ONLY the inner/core-facing fractured planes in pure arcane gold (never molten red-orange).
float Facing = saturate(dot(normalize(LocalNormal), CoreDir));
float Rim = pow(1.0 - saturate(dot(normalize(NormalWS), normalize(ToEye))), 2.2);
float Bounce = (pow(Facing, 2.8) * 0.78 + pow(Facing, 1.8) * Rim * 0.45) * Intensity;
float3 HotEdge = saturate(GlowColor.rgb * 1.25 + float3(0.40, 0.36, 0.26));
float3 SoftGold = float3(GlowColor.r * 0.72, GlowColor.g * 0.58, GlowColor.b * 0.24);
float3 Rgb = lerp(SoftGold, GlowColor.rgb, saturate(Facing * 1.15));
Rgb = lerp(Rgb, HotEdge, saturate(pow(Facing, 3.0) * 0.65 + Rim * Facing * 0.40));
return Rgb * Bounce;
'''
    bump_code = r'''
struct BumpNoise
{
    float Hash(float3 p)
    {
        return frac(sin(dot(p, float3(127.1, 311.7, 74.7))) * 43758.5453);
    }
    float Noise(float3 p)
    {
        float3 i = floor(p);
        float3 f = frac(p);
        f = f * f * (3.0 - 2.0 * f);
        float n000 = Hash(i + float3(0, 0, 0));
        float n100 = Hash(i + float3(1, 0, 0));
        float n010 = Hash(i + float3(0, 1, 0));
        float n110 = Hash(i + float3(1, 1, 0));
        float n001 = Hash(i + float3(0, 0, 1));
        float n101 = Hash(i + float3(1, 0, 1));
        float n011 = Hash(i + float3(0, 1, 1));
        float n111 = Hash(i + float3(1, 1, 1));
        float nx00 = lerp(n000, n100, f.x);
        float nx10 = lerp(n010, n110, f.x);
        float nx01 = lerp(n001, n101, f.x);
        float nx11 = lerp(n011, n111, f.x);
        return lerp(lerp(nx00, nx10, f.y), lerp(nx01, nx11, f.y), f.z);
    }
    float H(float3 p)
    {
        return Noise(p) * 0.55 + Noise(p * 2.5 + 4.3) * 0.30 + Noise(p * 6.0 + 9.1) * 0.15;
    }
};
BumpNoise n;
float3 P = (LocalPos * 2.0 - 1.0) * 13.0 + float3(Seed * 23.0, Seed * 41.0, Seed * 17.0);
float E = 0.08;
float H0 = n.H(P);
float3 Grad = float3(n.H(P + float3(E, 0, 0)) - H0, n.H(P + float3(0, E, 0)) - H0, n.H(P + float3(0, 0, E)) - H0) / E;
return Grad * 0.48;
'''
    with batch(material) as graph:
        clear_expressions(material)
        quiet(material, 'blend_mode', unreal.BlendMode.BLEND_OPAQUE)
        quiet(material, 'tangent_space_normal', False)
        quiet(material, 'used_with_instanced_static_meshes', True)
        colour = node(material, unreal.MaterialExpressionVectorParameter, -640, -140)
        colour.set_editor_property('parameter_name', 'PebbleColour')
        colour.set_editor_property('default_value', unreal.LinearColor(0.12, 0.11, 0.10, 1.0))
        glow_col = node(material, unreal.MaterialExpressionVectorParameter, -640, -320)
        glow_col.set_editor_property('parameter_name', 'CoreGlowColour')
        glow_col.set_editor_property('default_value', unreal.LinearColor(0.96, 0.60, 0.12, 1.0))
        vcol = node(material, unreal.MaterialExpressionVertexColor, -640, 40)
        def inst(index, y):
            expr = node(material, unreal.MaterialExpressionPerInstanceCustomData, -640, y)
            expr.set_editor_property('data_index', index)
            return expr
        seed = inst(0, 160)
        core_x = inst(1, 220)
        core_y = inst(2, 280)
        core_z = inst(3, 340)
        rock = custom(material, 'Granite chip 3D grain', granite_code, unreal.CustomMaterialOutputType.CMOT_FLOAT4,
                      {'Color': (colour, ''), 'LocalPos': (vcol, ''), 'Seed': seed}, -280, -40)
        rgb = node(material, unreal.MaterialExpressionComponentMask, -40, -80)
        for ch in 'rgba':
            rgb.set_editor_property(ch, ch != 'a')
        wire(rock, '', rgb, '')
        rough = node(material, unreal.MaterialExpressionComponentMask, -40, 40)
        for ch in 'rgba':
            rough.set_editor_property(ch, ch == 'a')
        wire(rock, '', rough, '')
        bump_local = custom(material, 'Granite chip 3D bump', bump_code, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                            {'LocalPos': (vcol, ''), 'Seed': seed}, -340, 420)
        bump_ws = node(material, unreal.MaterialExpressionTransform, -140, 420)
        bump_ws.set_editor_property('transform_source_type',
                                    unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
        bump_ws.set_editor_property('transform_type',
                                    unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        wire(bump_local, '', bump_ws, '')
        nrm_ws = node(material, unreal.MaterialExpressionVertexNormalWS, -340, 540)
        nrm_add = node(material, unreal.MaterialExpressionAdd, 40, 460)
        wire(nrm_ws, '', nrm_add, 'A')
        wire(bump_ws, '', nrm_add, 'B')
        nrm_out = node(material, unreal.MaterialExpressionNormalize, 180, 460)
        wire(nrm_add, '', nrm_out, '')
        nrm_local = node(material, unreal.MaterialExpressionTransform, 320, 460)
        nrm_local.set_editor_property('transform_source_type',
                                      unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
        nrm_local.set_editor_property('transform_type',
                                      unreal.MaterialVectorCoordTransform.TRANSFORM_INSTANCE)
        wire(nrm_out, '', nrm_local, '')
        to_eye = node(material, unreal.MaterialExpressionCameraVectorWS, -340, 620)
        bounce = custom(material, 'Granite chip core bounce', bounce_code, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                        {'GlowColor': (glow_col, ''), 'LocalNormal': nrm_local, 'NormalWS': nrm_out, 'ToEye': to_eye,
                         'CoreX': core_x, 'CoreY': core_y, 'CoreZ': core_z}, 480, 260)
        exposure = node(material, unreal.MaterialExpressionEyeAdaptationInverse, 680, 260)
        wire(bounce, '', exposure, 'LightValueInput')
        specular = node(material, unreal.MaterialExpressionConstant, -40, 160)
        specular.set_editor_property('r', 0.54)
        for source, prop in ((rgb, unreal.MaterialProperty.MP_BASE_COLOR),
                             (rough, unreal.MaterialProperty.MP_ROUGHNESS),
                             (specular, unreal.MaterialProperty.MP_SPECULAR),
                             (nrm_out, unreal.MaterialProperty.MP_NORMAL),
                             (exposure, unreal.MaterialProperty.MP_EMISSIVE_COLOR)):
            if not edit.connect_material_property(source, '', prop):
                raise RuntimeError('Failed stone chip connection')
    if graph.errors:
        raise RuntimeError('Stone chip material compile failed: ' + str(graph.errors))
    import material_weather_intent
    material_weather_intent.exempt(material, 'character')
    material_weather_intent.require(material, ROOT + '/M_CreatureStoneChip')
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('CREATURE_STONE_CHIP_READY ' + material.get_path_name())


def build():
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    edit = unreal.MaterialEditingLibrary
    neutral = neutral_data_texture()
    name = 'M_CreaturePilotPbr'
    material = unreal.load_asset(ROOT + '/' + name)
    if material is None:
        material = tools.create_asset(name, ROOT, unreal.Material, unreal.MaterialFactoryNew())
    # One batch: the graph compiles once, complete, when it ends (#2547).
    with batch(material) as graph:
        clear_expressions(material)
        # Retain the approved runtime master's two-sided coverage. This payload's
        # winding cannot support a switch to back-face culling during material polish.
        quiet(material, 'two_sided', True)
        quiet(material, 'tangent_space_normal', False)
        samples, facing, coordinates, colour = authored_pbr_graph(material, neutral)
        pre_pos = interpolated(material, unreal.MaterialExpressionPreSkinnedPosition, -420, 2000)
        pre_nrm = interpolated(material, unreal.MaterialExpressionPreSkinnedNormal, -420, 2060)
        colour, face_inputs = face(material, colour, coordinates)
        mail_base, mail_normal, mail_roughness, mail_metallic = mail(material, samples, facing, colour, pre_pos, pre_nrm)
        mask = region_mask(material, coordinates)
        tinted, marks_glow = markings(material, region_tints(material, mail_base, mask, base_output=''), colour, mask,
                                      coordinates)
        final_base, final_normal, final_roughness, final_specular = predator_surface(
            material, tinted, mail_normal, mail_roughness, coordinates, pre_pos)
        if not edit.connect_material_property(final_base, '', unreal.MaterialProperty.MP_BASE_COLOR):
            raise RuntimeError('Failed base colour connection')
        for source, prop in ((final_roughness, unreal.MaterialProperty.MP_ROUGHNESS),
                             (mail_metallic, unreal.MaterialProperty.MP_METALLIC),
                             (final_specular, unreal.MaterialProperty.MP_SPECULAR)):
            if not edit.connect_material_property(source, '', prop):
                raise RuntimeError('Failed material property: ' + str(prop))
        if not edit.connect_material_property(final_normal, '', unreal.MaterialProperty.MP_NORMAL):
            raise RuntimeError('Failed tangent normal connection')
        if not edit.connect_material_property(ambient_occlusion(material, samples['Occlusion']), '',
                                              unreal.MaterialProperty.MP_AMBIENT_OCCLUSION):
            raise RuntimeError('Failed ambient occlusion connection')
        glow = node(material, unreal.MaterialExpressionAdd, 440, 1000)
        wire(emissive(material, colour, face_inputs, pre_pos), '', glow, 'A')
        wire(occupant_ambient(material, final_base), '', glow, 'B')
        lit = node(material, unreal.MaterialExpressionAdd, 600, 1060)
        wire(glow, '', lit, 'A')
        wire(marks_glow, '', lit, 'B')
        if not edit.connect_material_property(lit, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR):
            raise RuntimeError('Failed emissive connection')
        wpo_total = node(material, unreal.MaterialExpressionAdd, 440, 1750)
        wire(fur_wind(material), '', wpo_total, 'A')
        wire(magma_heave(material, coordinates), '', wpo_total, 'B')
        if not edit.connect_material_property(wpo_total, '',
                                              unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET):
            raise RuntimeError('Failed world position offset connection')
        quiet(material, 'used_with_skeletal_mesh', True)
    if graph.errors:
        raise RuntimeError('Creature material compile failed: ' + str(graph.errors))
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('CREATURE_PBR_MASTER_READY ' + material.get_path_name())


def build_dissolve():
    """M_CreaturePilotPbrDissolve: the shipped M_CreaturePilotPbr duplicated, made masked, with coverage =
    1 - AcDissolve driving the shared temporal dither (surface_weather_graph.build_dissolve_dither). The mirror's
    fades (a translucent weapon's steady translucency, the camera and portal fades) swap a Remastered item's or
    creature's slots to it and keep its textures and weather (issue #3462). It copies the saved master rather
    than rebuilding its graph, so it carries the master exactly as it ships; rebuild it after the master changes."""
    edit = unreal.MaterialEditingLibrary
    source = ROOT + '/M_CreaturePilotPbr'
    target = ROOT + '/M_CreaturePilotPbrDissolve'
    if unreal.EditorAssetLibrary.does_asset_exist(target):
        unreal.EditorAssetLibrary.delete_asset(target)
    material = unreal.EditorAssetLibrary.duplicate_asset(source, target)
    if material is None:
        raise RuntimeError('Could not duplicate ' + source)
    with batch(material) as graph:
        fade = scalar(material, 'AcDissolve', 0.0, 200, 1400)
        keep = node(material, unreal.MaterialExpressionOneMinus, 360, 1400)
        wire(fade, '', keep, '')
        mask = surface_weather_graph.build_dissolve_dither(material, keep, x=560, y=1400)
        if not edit.connect_material_property(mask, '', unreal.MaterialProperty.MP_OPACITY_MASK):
            raise RuntimeError('Failed dissolve mask connection')
        quiet(material, 'blend_mode', unreal.BlendMode.BLEND_MASKED)
        quiet(material, 'opacity_mask_clip_value', 0.333)
        quiet(material, 'used_with_static_mesh', True)
        quiet(material, 'used_with_skeletal_mesh', True)
    if graph.errors:
        raise RuntimeError('Creature dissolve material compile failed: ' + str(graph.errors))
    # The weather intent is package metadata, which a duplicate does not carry: take the master's (character).
    import material_weather_intent
    declared = material_weather_intent.exemption(unreal.load_asset(source))
    if declared.startswith('Exempt:'):
        material_weather_intent.exempt(material, declared[len('Exempt:'):])
    material_weather_intent.require(material, target)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('CREATURE_PBR_DISSOLVE_READY ' + material.get_path_name())
    # Its front-surface translucent twin, for steady translucency and the close-camera fade (#4750).
    import front_surface_twin
    front_surface_twin.build(target)


# The see-through body's coverage: 1 - Translucency where this pixel is the body's nearest surface. The body writes
# its own nearest depth to custom depth (the pilot sets bRenderCustomDepth while it draws; the twin allows translucent
# custom depth writes), so a farther layer of it (the back of a robe, the far sleeve) draws nothing rather than
# showing through and sorting wrongly. Custom depth is shared by every see-through body: where the nearest custom depth
# lies in front of this body's bounding sphere it is another creature's, and this body draws there (two whose bounds
# overlap can still clip each other at the overlap). The bias scales with distance for depth precision.
FRONT_SURFACE = """float Bias = max(2.0, 0.004 * Pixel);
float OwnNearest = dot(Offset, ResolvedView.ViewForward) - Radius;
bool Foreign = Custom.r < OwnNearest - Bias;
float Front = (Foreign || Pixel <= Custom.r + Bias) ? 1.0 : 0.0;
return saturate(1.0 - Translucency) * Front;"""


def build_translucent():
    """M_CreaturePilotPbrTranslucent: the shipped M_CreaturePilotPbr duplicated and made translucent (lit per pixel,
    writing velocity), its opacity FRONT_SURFACE. A payload's fx.json translucency (fx-3) draws its body on it, as
    retail draws a translucent surface (the shadow Virindi, 0x08001347 at 0.4): smooth and front surface only, where the
    dissolve twin's dither reads grainy. It copies the saved master; rebuild it after the master changes."""
    edit = unreal.MaterialEditingLibrary
    source = ROOT + '/M_CreaturePilotPbr'
    target = ROOT + '/M_CreaturePilotPbrTranslucent'
    if unreal.EditorAssetLibrary.does_asset_exist(target):
        unreal.EditorAssetLibrary.delete_asset(target)
    material = unreal.EditorAssetLibrary.duplicate_asset(source, target)
    if material is None:
        raise RuntimeError('Could not duplicate ' + source)
    with batch(material) as graph:
        translucency = scalar(material, 'Translucency', 0.4, 200, 1400)
        pixel = node(material, unreal.MaterialExpressionPixelDepth, 200, 1500)
        custom_depth = node(material, unreal.MaterialExpressionSceneTexture, 200, 1600)
        custom_depth.set_editor_property('scene_texture_id', unreal.SceneTextureId.PPI_CUSTOM_DEPTH)
        # The body's centre from the camera and its bounding radius: how near its own surface can be.
        offset = node(material, unreal.MaterialExpressionSubtract, 200, 1800)
        wire(node(material, unreal.MaterialExpressionObjectPositionWS, 0, 1760), '', offset, 'A')
        wire(node(material, unreal.MaterialExpressionCameraPositionWS, 0, 1840), '', offset, 'B')
        radius = node(material, unreal.MaterialExpressionObjectRadius, 200, 1900)
        opacity = custom(material, 'Front surface opacity', FRONT_SURFACE, unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                         {'Pixel': pixel, 'Custom': (custom_depth, 'Color'), 'Offset': offset, 'Radius': radius,
                          'Translucency': translucency}, 480, 1450)
        if not edit.connect_material_property(opacity, '', unreal.MaterialProperty.MP_OPACITY):
            raise RuntimeError('Failed translucent opacity connection')
        quiet(material, 'blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        quiet(material, 'translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
        quiet(material, 'output_translucent_velocity', True)
        quiet(material, 'allow_translucent_custom_depth_writes', True)
        quiet(material, 'used_with_skeletal_mesh', True)
    if graph.errors:
        raise RuntimeError('Creature translucent material compile failed: ' + str(graph.errors))
    # The weather intent is package metadata, which a duplicate does not carry: take the master's (character).
    import material_weather_intent
    declared = material_weather_intent.exemption(unreal.load_asset(source))
    if declared.startswith('Exempt:'):
        material_weather_intent.exempt(material, declared[len('Exempt:'):])
    material_weather_intent.require(material, target)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('CREATURE_PBR_TRANSLUCENT_READY ' + material.get_path_name())


if __name__ == '__main__':
    build()
    build_dissolve()
    build_translucent()
    build_saliva()
    build_acid_drool()
    build_blood_drool()
    build_magma_bridge()
    build_magma_spatter()
    build_binding()
    build_magic_mote()
    build_stone_dust()
    build_stone_chip()
