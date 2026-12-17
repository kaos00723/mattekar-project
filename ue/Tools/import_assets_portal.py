"""Portal material builders for the AC->UE importer (domain module of import_assets.py). Verbatim
code motion out of import_assets.py: the portal flow and backdrop builders, the portal prototype
instance/validation helpers, and the PORTAL_PROTOTYPE_* constants. The particle and marker builders
(import_assets_marker_materials, re-exported here) and the portal effect builders
(import_assets_portal_effects, which imports this module) live beside it.
Self-contained: uses only the import_assets_materials foundation (RUNTIME_CONTENT_ROOT, _expr,
_fresh_material) plus stdlib and unreal; imports nothing from the importer facade (acyclic)."""

import hashlib
import json
import os
import sys
import time
from pathlib import Path

_TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
if _TOOLS_DIR not in sys.path:
    sys.path.insert(0, _TOOLS_DIR)

import unreal
from import_assets_materials import RUNTIME_CONTENT_ROOT, _expr, _fresh_material
from import_assets_marker_materials import build_marker_material, build_particle_material

PORTAL_PROTOTYPE_ROOT = f"{RUNTIME_CONTENT_ROOT}/Effects/PortalSpace"
PORTAL_PROTOTYPE_MESH_NAME = "SM_RemasteredPortalSpace_Prototype"
PORTAL_PROTOTYPE_MESH = (
    f"{PORTAL_PROTOTYPE_ROOT}/{PORTAL_PROTOTYPE_MESH_NAME}."
    f"{PORTAL_PROTOTYPE_MESH_NAME}")
# Outer-shell rents open where the advected relief height falls below this value. The master
# default and the DistantMembrane instance both use it so a live-tuned instance cannot drift
# from the baked value.
PORTAL_OUTER_RENT_THRESHOLD = 0.43
PORTAL_PROTOTYPE_LAYERS = (
    ("DistantMembrane", (0.003, 0.012, 0.035), (0.020, 0.120, 0.280),
     1.0, 1.5, 2.4, 2.40, 0.0, 0.2),
    ("MiddleFlow", (0.002, 0.016, 0.045), (0.030, 0.270, 0.680),
     0.84, 0.7, 3.5, 4.35, 0.0, 1.7),
    ("NearRibbons", (0.006, 0.030, 0.080), (0.080, 0.480, 0.950),
     0.58, 2.5, 1.5, 7.05, 1.0, 3.1),
    # Legacy slot name; the looping passage uses wall veins, not an endpoint ring.
    ("FocalThroat", (0.012, 0.002, 0.030), (0.180, 0.015, 0.450),
     0.52, 2.6, 4.0, 0.0, 0.0, 4.6),
)


def portal_remastered_asset_row():
    return {
        "tunnel_mesh": PORTAL_PROTOTYPE_MESH,
        "backdrop_master": f"{RUNTIME_CONTENT_ROOT}/M_AcPortalBackdrop.M_AcPortalBackdrop",
        "composite_master": f"{RUNTIME_CONTENT_ROOT}/M_AcPortalComposite.M_AcPortalComposite",
        "warp_master": f"{RUNTIME_CONTENT_ROOT}/M_AcPortalWarp.M_AcPortalWarp",
        "dissolve_master": f"{RUNTIME_CONTENT_ROOT}/M_AcPortalDissolve.M_AcPortalDissolve",
    }


def _validate_portal_prototype_source(glb_path, provenance_path):
    with open(provenance_path, "r", encoding="ascii") as handle:
        record = json.load(handle)
    expected_groups = [
        "distant_membrane", "middle_flow", "near_ribbons", "focal_throat"]
    if (record.get("schema") != "mattekar.art-asset.v1"
            or record.get("asset_id") != "remastered-portal-space"
            or record.get("status") not in ("proxy", "integrated", "accepted")
            or record.get("provenance") != "ProjectAuthored"
            or record.get("spdx_license") != "MIT"
            or not isinstance(record.get("authored_revision"), int)
            or record["authored_revision"] < 1
            or record.get("geometry", {}).get("material_groups") != expected_groups
            or record.get("integration", {}).get("generated_collision") != "None"):
        raise RuntimeError("Remastered portal-space provenance contract is invalid")
    digest = hashlib.sha256(Path(glb_path).read_bytes()).hexdigest()
    if record.get("export", {}).get("sha256") != digest:
        raise RuntimeError("Remastered portal-space GLB does not match its promoted provenance")

    identity_name = os.path.basename(record.get("export", {}).get("identity_path", ""))
    identity_path = os.path.join(os.path.dirname(provenance_path), identity_name)
    if not identity_name or not os.path.isfile(identity_path):
        raise RuntimeError("Remastered portal-space mesh identity is missing")
    identity_digest = hashlib.sha256(Path(identity_path).read_bytes()).hexdigest()
    if record.get("export", {}).get("identity_sha256") != identity_digest:
        raise RuntimeError("Remastered portal-space mesh identity hash is invalid")
    with open(identity_path, "r", encoding="ascii") as handle:
        identity = json.load(handle)
    if (identity.get("schema") != "mattekar.portal-space-greybox.v1"
            or identity.get("asset_id") != record.get("asset_id")
            or identity.get("authored_revision") != record.get("authored_revision")
            or identity.get("triangles") != record.get("geometry", {}).get("triangles")
            or identity.get("vertices") != record.get("geometry", {}).get("vertices")
            or identity.get("bounds_m") != record.get("geometry", {}).get("bounds")
            or identity.get("material_groups") != expected_groups
            or identity.get("source_identity", {}).get("glb_sha256") != digest):
        raise RuntimeError("Remastered portal-space mesh identity disagrees with provenance")

    payload = Path(glb_path).read_bytes()
    if (len(payload) < 20 or payload[:4] != b"glTF"
            or int.from_bytes(payload[4:8], "little") != 2
            or int.from_bytes(payload[8:12], "little") != len(payload)
            or int.from_bytes(payload[16:20], "little") != 0x4E4F534A):
        raise RuntimeError("Remastered portal-space GLB header is invalid")
    chunk_length = int.from_bytes(payload[12:16], "little")
    document = json.loads(payload[20:20 + chunk_length].decode("utf-8").rstrip(" \0"))
    expected_materials = [f"M_Portal_{row[0]}" for row in PORTAL_PROTOTYPE_LAYERS]
    materials = [item.get("name") for item in document.get("materials", [])]
    primitives = [primitive for mesh in document.get("meshes", [])
                  for primitive in mesh.get("primitives", [])]
    accessors = document.get("accessors", [])
    try:
        material_indices = [primitive["material"] for primitive in primitives]
        index_counts = [accessors[primitive["indices"]]["count"] for primitive in primitives]
    except (KeyError, IndexError, TypeError):
        raise RuntimeError("Remastered portal-space GLB primitive structure is invalid")
    if (materials != expected_materials
            or material_indices != list(range(len(expected_materials)))
            or any(primitive.get("mode", 4) != 4 for primitive in primitives)
            or any(count % 3 != 0 for count in index_counts)
            or sum(index_counts) // 3 != identity.get("triangles")):
        raise RuntimeError("Remastered portal-space GLB material order or triangle data is invalid")
    return record


def _save_generated_portal_asset(asset_or_path):
    """Persist an in-place rebuilt portal asset, or say plainly that it did not persist.

    The identity-preserving portal builders are deliberately usable from a live PIE session, where
    the editor refuses to save packages. Rebuilding and persisting are therefore separate concerns:
    the rebuild is complete once the material compiled, and this reports the save result instead
    of silently leaving the on-disk asset stale. Re-run the save after stopping PIE.
    """
    if isinstance(asset_or_path, str):
        saved = unreal.EditorAssetLibrary.save_asset(asset_or_path, only_if_is_dirty=False)
        name = asset_or_path
    else:
        saved = unreal.EditorAssetLibrary.save_loaded_asset(asset_or_path, only_if_is_dirty=False)
        name = asset_or_path.get_path_name()
    if not saved:
        unreal.log_warning(
            f"[import_assets] {name} was rebuilt in memory but NOT saved (PIE running?); "
            "stop PIE and save it, or re-run the portal import pass")
    return saved


def build_portal_flow_material(tools):
    """Texture-free animated membrane master for the four authored portal layers."""
    mat, obj = _fresh_material(
        tools, "M_AcPortalRemasteredFlow", PORTAL_PROTOTYPE_ROOT)
    mel = unreal.MaterialEditingLibrary
    mp = unreal.MaterialProperty

    uv = _expr(mat, unreal.MaterialExpressionTextureCoordinate, -1100, -120)
    clock = _expr(mat, unreal.MaterialExpressionTime, -1100, -20)
    dark = _expr(mat, unreal.MaterialExpressionVectorParameter, -1100, 80)
    dark.set_editor_property("parameter_name", "DarkColor")
    dark.set_editor_property("default_value", unreal.LinearColor(0.001, 0.004, 0.012, 1.0))
    bright = _expr(mat, unreal.MaterialExpressionVectorParameter, -1100, 180)
    bright.set_editor_property("parameter_name", "BrightColor")
    bright.set_editor_property("default_value", unreal.LinearColor(0.015, 0.12, 0.25, 1.0))

    scalar_specs = (
        ("Opacity", 0.35), ("EmissiveStrength", 1.5), ("NoiseScale", 3.0),
        ("FlowSpeed", 1.0), ("Feather", 0.0), ("Phase", 0.0), ("WallLayer", 0.0),
        # Both walls sample the same outer strike field, regardless of their own flow.
        ("StrikeFlowSpeed", PORTAL_PROTOTYPE_LAYERS[0][6]),
        ("StrikePhase", PORTAL_PROTOTYPE_LAYERS[0][8]),
        ("RentThreshold", PORTAL_OUTER_RENT_THRESHOLD))
    scalars = []
    for index, (name, value) in enumerate(scalar_specs):
        node = _expr(mat, unreal.MaterialExpressionScalarParameter,
                     -820, -80 + index * 90)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("default_value", value)
        scalars.append(node)

    # Revision-6 bore: 16 m centerline radius, axial UV units of 5.375 m.
    # Twelve broad folds close the loop seam and remain resolved by its 72 rings.
    # One advected field supplies both geometric relief and restrained self-shading.
    folds = _expr(mat, unreal.MaterialExpressionCustom, -460, 740)
    folds.set_editor_property("description", "Shallow staggered wall folds traveling toward the eye")
    folds.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT2)
    fold_inputs = []
    for name in ("UV", "Clock", "FlowSpeed", "Feather"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        fold_inputs.append(item)
    folds.set_editor_property("inputs", fold_inputs)
    folds.set_editor_property("code", """
// Only the two bore walls deform; ribbons and violet accents keep their baseline motion.
if (FlowSpeed <= 0.0 || Feather > 0.5) return float2(0.0, 1.0);
float Angle = UV.x * 6.2831853;
float Arc = (1.0 - UV.y) * 5.375;
// Match the accepted inner-wall travel speed. Positive time carries folds toward the eye.
  float Travel = (Arc + Clock * (4.35 * 5.375)) / 16.0;
float Phase = Travel * 12.0 + 2.2 * sin(Angle) + 0.9 * sin(Angle * 3.0);
float Coverage = smoothstep(0.25, 0.85,
    0.5 + 0.5 * sin(Angle * 2.0 + Travel * 3.0 + 0.7));
float Ridge = 0.5 + 0.5 * cos(Phase);
float Fold = Ridge * Ridge * Coverage;
// At most 18 authored cm inward (6% of the inner bore); no expanding/contracting tube.
return float2(-18.0 * Fold, 1.0 - 0.30 * Fold + 0.12 * Coverage * sin(Phase));
""")
    for node, name in ((uv, "UV"), (clock, "Clock"),
                       (scalars[3], "FlowSpeed"), (scalars[4], "Feather")):
        mel.connect_material_expressions(node, "", folds, name)
    fold_height = _expr(mat, unreal.MaterialExpressionComponentMask, -220, 740)
    fold_height.set_editor_property("r", True); fold_height.set_editor_property("g", False)
    fold_height.set_editor_property("b", False); fold_height.set_editor_property("a", False)
    fold_shade = _expr(mat, unreal.MaterialExpressionComponentMask, -220, 860)
    fold_shade.set_editor_property("r", False); fold_shade.set_editor_property("g", True)
    fold_shade.set_editor_property("b", False); fold_shade.set_editor_property("a", False)
    mel.connect_material_expressions(folds, "", fold_height, "")
    mel.connect_material_expressions(folds, "", fold_shade, "")

    radial = _expr(mat, unreal.MaterialExpressionCustom, 0, 740)
    radial.set_editor_property("description", "Imported looping bore radial displacement in local cm")
    radial.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    radial_inputs = []
    for name in ("UV", "Height", "Expansion"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        radial_inputs.append(item)
    radial.set_editor_property("inputs", radial_inputs)
    radial.set_editor_property("code", """
float Angle = UV.x * 6.2831853;
  float Turn = ((1.0 - UV.y) * 5.375 - 3.5) / 36.0;
  // Blender (X,Y,Z) imports as UE (X,-Y,Z). Recover the revision-7 ellipse's
  // local radial frame rather than displacing from the global origin.
  float2 BoreNormal = normalize(float2(36.0 * cos(Turn), 16.0 * sin(Turn)));
  return (Height + Expansion) * float3(cos(Angle) * BoreNormal, sin(Angle));
""")
    mel.connect_material_expressions(uv, "", radial, "UV")
    mel.connect_material_expressions(fold_height, "", radial, "Height")
    expansion = _expr(mat, unreal.MaterialExpressionScalarParameter, -220, 960)
    expansion.set_editor_property("parameter_name", "ShellExpansionCm")
    expansion.set_editor_property("default_value", 0.0)
    mel.connect_material_expressions(expansion, "", radial, "Expansion")

    straighten = _expr(mat, unreal.MaterialExpressionScalarParameter, -820, 1080)
    straighten.set_editor_property("parameter_name", "CollapseStraighten")
    straighten.set_editor_property("default_value", 0.0)
    straighten.set_editor_property("use_custom_primitive_data", True)
    straighten.set_editor_property("primitive_data_index", 2)
    local = _expr(mat, unreal.MaterialExpressionLocalPosition, -460, 1080)
    local.set_editor_property("included_offsets", unreal.PositionIncludedOffsets.EXCLUDE_OFFSETS)
    bend = _expr(mat, unreal.MaterialExpressionCustom, 0, 1080)
    bend.set_editor_property("description", "Collapse-only closed-loop straightening along the capture axis")
    bend.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    bend_inputs = []
    for name in ("Local", "FoldOffset", "Straighten"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        bend_inputs.append(item)
    bend.set_editor_property("inputs", bend_inputs)
      # The 1600/3600 cm axes below are the revision-7 loop dimensions above.
      # Retune them with the source mesh dimensions and the UV-based fold frame.
    bend.set_editor_property("code", """
// Recover the revision-7 elliptical centerline frame from position, not UVs:
// the violet veins have strip UVs but must stay attached to the deformed bore.
if (Straighten <= 0.0) return FoldOffset;
float3 P = Local + FoldOffset;
float2 Frame = normalize(float2((1600.0 - P.x) / 1600.0, -P.y / 3600.0));
float2 SourceNormal = normalize(float2(3600.0 * Frame.x, 1600.0 * Frame.y));
float2 SourceCenter = float2(1600.0 * (1.0 - Frame.x), -3600.0 * Frame.y);
float Radial = dot(P.xy - SourceCenter, SourceNormal);
float T = saturate(Straighten);
float Stretch = 1.0 + 9.0 * T * T * (3.0 - 2.0 * T);
// Stretch the ellipse farther along its forward axis. The mouth/tangent and
// cross-section stay fixed, while its far half still closes behind the eye.
float TargetForward = 3600.0 * Stretch;
float2 TargetNormal = normalize(float2(TargetForward * Frame.x, 1600.0 * Frame.y));
float3 Target = float3(1600.0 * (1.0 - Frame.x) + Radial * TargetNormal.x,
    -TargetForward * Frame.y + Radial * TargetNormal.y, P.z);
return lerp(P, Target, T) - Local;
""")
    for node, name in ((local, "Local"), (radial, "FoldOffset"), (straighten, "Straighten")):
        mel.connect_material_expressions(node, "", bend, name)
    fold_world = _expr(mat, unreal.MaterialExpressionTransform, 220, 740)
    fold_world.set_editor_property(
        "transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL)
    fold_world.set_editor_property(
        "transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    mel.connect_material_expressions(bend, "", fold_world, "")
    mel.connect_material_property(fold_world, "", mp.MP_WORLD_POSITION_OFFSET)

    # The teleport gate owns slots 0/1 on the isolated authored tunnel component.
    # Both zero leaves the accepted travel unchanged; only collapse drives them.
    collapse = _expr(mat, unreal.MaterialExpressionScalarParameter, -820, 580)
    collapse.set_editor_property("parameter_name", "CollapseAccent")
    collapse.set_editor_property("default_value", 0.0)
    collapse.set_editor_property("use_custom_primitive_data", True)
    collapse.set_editor_property("primitive_data_index", 0)
    settle = _expr(mat, unreal.MaterialExpressionScalarParameter, -820, 670)
    settle.set_editor_property("parameter_name", "CollapseSettle")
    settle.set_editor_property("default_value", 0.0)
    settle.set_editor_property("use_custom_primitive_data", True)
    settle.set_editor_property("primitive_data_index", 1)

    flow = _expr(mat, unreal.MaterialExpressionCustom, -460, 20)
    flow.set_editor_property("description", "Layered portal membrane with wall-attached forward flow")
    flow.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    names = (["UV", "Clock", "Dark", "Bright"]
             + [name for name, _value in scalar_specs] + ["CollapseAccent", "CollapseSettle"])
    inputs = []
    for name in names:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    flow.set_editor_property("inputs", inputs)
      # Axial V is tiled, not normalized: each unit is 5.375 m and the revision-7
      # elongated loop spans about 42.1 units. Bend fades use those same units.
    flow.set_editor_property("code", """
// The separate ribbon strips intersect the irregular bore and read as detached slivers.
// Keep their source mesh/slot intact, but render this prototype's filaments on the wall.
if (Feather > 0.5) return float4(0.0, 0.0, 0.0, 0.0);
// Blender's axial V exports as 1-V in glTF; Interchange preserves those UVs.
// A feature at constant Along therefore approaches the eye as Clock increases.
float Depth = 1.0 - UV.y;
float Along = Depth + Clock * max(FlowSpeed, 0.0);
// The loop has seam-split UVs that follow its curved bore. A global polar angle
// would project the pattern across the bend instead of following the passage.
// CollapseAccent may exceed 1 (ac.Portal.CollapseAccent up to 2) for a harder violet; only the
// colour lerp below is clamped so hue never overshoots.
float Arrival = max(CollapseAccent, 0.0);
float AccentVisibility = 1.0 - 0.85 * saturate(CollapseSettle);
// The strip-UV violet veins keep their original breathing and collapse envelope.
if (FlowSpeed <= 0.0)
{
    float Signal = 0.42 + 0.08 * sin(Clock * 0.75 + Phase);
    return float4(lerp(Dark, Bright, 0.04 + Signal * 0.96) * EmissiveStrength
        * (1.0 + 0.45 * Arrival) * AccentVisibility, Opacity);
}

// A fixed gently curved course follows the bore. Only the material advects;
// it does not orbit or morph in place. Integer angular periods close the U seam.
float Angle = UV.x * 6.2831853;
float Course = UV.x - Depth * 0.025
    + 0.012 * sin(Angle * 3.0 + Depth * 0.7 + Phase)
    + 0.006 * sin(Angle * 7.0 - Depth * 0.4);
Course += 0.008 * sin(Along * 1.1 + Angle * 4.0
    + 0.4 * sin(Along * 0.55 + Angle * 2.0));
float AngularCells = max(12.0, floor(NoiseScale * 6.0 + 0.5));
float Height = 0.5;
float2 Slope = float2(0.0, 0.0);
float Fibers = 0.0;
float Resolved = 0.0;
float Weight = 0.53;
[unroll]
for (int Octave = 0; Octave < 3; ++Octave)
{
    float Frequency = exp2(float(Octave));
    float Period = AngularCells * Frequency;
    // Long, irregular grooves carry forward motion through the whole wall, not
    // just five light lanes. The finer currents share the exact same travel speed.
    float2 P = float2(Course * Period, Along * 1.25 * Frequency + Phase * 7.1);
    float Detail = 1.0 - smoothstep(0.25, 0.80, max(fwidth(P.x), fwidth(P.y)));
    float2 Cell = floor(P);
    float2 F = frac(P);
    float2 Blend = F * F * F * (F * (F * 6.0 - 15.0) + 10.0);
    float2 Derivative = 30.0 * F * F * (F - 1.0) * (F - 1.0);
    float4 X = float4(Cell.x, Cell.x + 1.0, Cell.x, Cell.x + 1.0);
    X -= floor(X / Period) * Period;
    float4 Y = float4(Cell.y, Cell.y, Cell.y + 1.0, Cell.y + 1.0);
    // Shared lattice corners must hash identically. The amplified float sin hash
    // produced visible cell-edge breaks in the shaded relief; use integer mixing.
    uint4 Hash = uint4(X) * 1597334677u ^ asuint(int4(Y)) * 3812015801u;
    Hash ^= Hash >> 16;
    Hash *= 2246822519u;
    Hash ^= Hash >> 13;
    Hash *= 3266489917u;
    Hash ^= Hash >> 16;
    float4 H = float4(Hash & 0x00ffffffu) * (1.0 / 16777216.0);
    float Value = lerp(lerp(H.x, H.y, Blend.x), lerp(H.z, H.w, Blend.x), Blend.y);
    float2 Gradient = float2(lerp(H.y - H.x, H.w - H.z, Blend.y),
        lerp(H.z - H.x, H.w - H.y, Blend.x)) * Derivative;
    // Smooth ridged noise supplies a rounded pleat with a dark trough. Its
    // analytic derivative supplies the lighting; no separate animated light mask.
    float Signed = Value * 2.0 - 1.0;
    float Rounded = sqrt(Signed * Signed + 0.04);
    float Ridge = 1.0 - Rounded;
    float2 RidgeGradient = -2.0 * Signed / Rounded * Gradient;
    Height += (Ridge - 0.5) * Weight * Detail;
    Slope += RidgeGradient * Weight * sqrt(Frequency) * Detail;
    Fibers += smoothstep(0.52, 0.78, Ridge) * Weight * Detail;
    Resolved += Weight * Detail;
    Weight *= 0.5;
}

// A simple tangent-space relief model gives the membrane a shaded body and
// shoulder catches. It does not displace geometry or depend on the world lighting.
float3 Normal = normalize(float3(-Slope.x * 1.10, -Slope.y * 0.18, 1.0));
float3 Light = normalize(float3(-0.65, 0.20, 0.72));
float Diffuse = 0.16 + 0.84 * saturate(dot(Normal, Light));
float Cavity = smoothstep(0.25, 0.78, Height);
float Body = (0.10 + 0.65 * Cavity) * Diffuse;
float Shoulder = pow(saturate(dot(Normal, normalize(float3(-0.42, 0.10, 0.90)))), 14.0);
Shoulder *= Fibers * saturate(Resolved);
float NearWall = 1.0 - smoothstep(0.8, 4.0, Depth);
// Desaturate the body toward cold blue-grey. Cyan belongs to selected shoulders,
// not the entire wall. Keep the unresolved far field dark, without a bright target.
float Luminance = dot(Bright, float3(0.2126, 0.7152, 0.0722));
float3 BodyTint = lerp(Bright, Luminance * float3(0.65, 0.95, 1.0), 0.80);
float3 Wall = lerp(Dark * float3(1.5, 1.1, 0.75), BodyTint, Body);
    // Preserve broad foreground relief while letting scale and contrast fall away
    // sooner through the bend. The distant cover stays dark rather than becoming
    // a second luminous destination.
    Wall *= lerp(0.58, 1.0, NearWall);
float3 CatchColor = float3(0.060, 0.180, 0.220);
// Only the inner membrane owns these highlights and their collapse response.
// Dim the accents during settling, not the membrane that maintains visual cover.
if (WallLayer > 0.5 && WallLayer < 1.5)
{
    CatchColor = lerp(CatchColor, float3(0.180, 0.050, 0.250), saturate(Arrival * 0.75));
    Wall += CatchColor * Shoulder * (0.35 + 0.65 * NearWall) * AccentVisibility;
    Wall += float3(0.024, 0.005, 0.040) * Fibers * NearWall * Arrival * AccentVisibility;

    // Sparse fissures belong to the moving membrane, not a cloud in front of it.
    // A dark slit with broken, asymmetric edges avoids a luminous filled petal.
    // Reuse the wall's advected coordinate and wrap angular cells at the UV seam.
    float2 TearP = float2(Course * 6.0, Along * 0.65);
    float2 TearCell = floor(TearP);
    float2 TearQ = frac(TearP);
    uint TearX = uint(TearCell.x - floor(TearCell.x / 6.0) * 6.0);
    uint TearHash = TearX * 1597334677u ^ asuint(int(TearCell.y)) * 3812015801u;
    TearHash ^= TearHash >> 16;
    TearHash *= 2246822519u;
    TearHash ^= TearHash >> 13;
    float TearSeed = float(TearHash & 0xffffu) / 65535.0;
    float TearSeed2 = float((TearHash >> 16) & 0xffffu) / 65535.0;
    float TearSelected = step(0.52, TearSeed);
    // Piecewise bends, not a smooth symmetric lens or a zigzag lightning bolt.
    float TearBend = lerp(-0.10, 0.10, TearSeed2)
        + 0.16 * abs(TearQ.y - 0.34) - 0.23 * abs(TearQ.y - 0.51)
        + 0.12 * abs(TearQ.y - 0.64);
    float TearDistance = TearQ.x - 0.5 - TearBend;
    float TearEnds = smoothstep(0.20, 0.29, TearQ.y)
        * (1.0 - smoothstep(0.66, 0.73, TearQ.y));
    float TearLife = smoothstep(-0.15, 0.65, sin(Clock * 1.8 + TearSeed * 19.0));
    float TearWidth = (0.007 + 0.030 * TearLife) * TearEnds
        * (0.65 + 0.35 * sin(TearQ.y * 21.0 + TearSeed2 * 8.0));
    float TearEdgeDistance = abs(abs(TearDistance) - TearWidth);
    // Differentiate the continuous coordinates, not frac(): cell boundaries otherwise
    // create a one-pixel false rim where the local coordinate jumps from one to zero.
    float TearBendSlope = 0.16 * sign(TearQ.y - 0.34) - 0.23 * sign(TearQ.y - 0.51)
        + 0.12 * sign(TearQ.y - 0.64);
    float TearAA = max(abs(ddx(TearP.x) - TearBendSlope * ddx(TearP.y))
        + abs(ddy(TearP.x) - TearBendSlope * ddy(TearP.y)), 0.001);
    float TearEdge = 1.0 - smoothstep(0.006, 0.006 + TearAA, TearEdgeDistance);
    float TearInside = 1.0 - smoothstep(max(0.0, TearWidth - TearAA),
        TearWidth + TearAA, abs(TearDistance));
    float TearBreaks = smoothstep(-0.55, 0.05,
        sin(TearQ.y * 43.0 + TearSeed * 21.0));
    float TearSide = lerp(0.35, 1.0, step(0.0, TearDistance));
    float TearMask = TearSelected * TearEnds * TearLife * NearWall * AccentVisibility;
    Wall *= 1.0 - 0.88 * TearInside * TearMask;
    float TearHalo = exp2(-TearEdgeDistance * TearEdgeDistance * 1600.0);
    Wall += float3(0.38, 0.18, 0.70) * TearMask
        * (TearEdge * TearBreaks * TearSide + TearHalo * 0.06);
    float TearGlint = pow(saturate(sin(TearQ.y * 31.0 + TearSeed2 * 13.0)), 12.0);
    Wall += float3(0.40, 0.50, 0.60) * TearEdge * TearGlint * TearMask * 0.75;
}
if (WallLayer > 0.5)
{
    // Both bore walls share axial/angular coordinates. Evaluate the source once with
    // the OUTER flow, so illumination stays attached to its bolt while inner folds pass.
    float2 StrikeP = float2(UV.x * 6.0,
        (Depth + Clock * max(StrikeFlowSpeed, 0.0)) * 0.32 + StrikePhase);
    float2 StrikeCell = floor(StrikeP);
    float2 StrikeQ = frac(StrikeP);
    uint StrikeX = uint(StrikeCell.x - floor(StrikeCell.x / 6.0) * 6.0);
    uint StrikeHash = StrikeX * 1597334677u ^ asuint(int(StrikeCell.y)) * 3812015801u;
    StrikeHash ^= StrikeHash >> 16;
    StrikeHash *= 2246822519u;
    StrikeHash ^= StrikeHash >> 13;
    float Seed = float(StrikeHash & 0xffffu) / 65535.0;
    float Seed2 = float((StrikeHash >> 16) & 0xffffu) / 65535.0;
    float Age = frac(Clock * 0.38 + Seed * 7.0);
    float Life = smoothstep(0.04, 0.16, Age) * (1.0 - smoothstep(0.30, 0.72, Age));
    float Ends = smoothstep(0.08, 0.20, StrikeQ.y)
        * (1.0 - smoothstep(0.73, 0.88, StrikeQ.y));
    float Path = 0.42 + 0.15 * Seed2 + 0.22 * (StrikeQ.y - 0.5)
        + 0.15 * abs(StrikeQ.y - 0.25) - 0.32 * abs(StrikeQ.y - 0.43)
        + 0.28 * abs(StrikeQ.y - 0.66)
        + 0.012 * sin(StrikeQ.y * 83.0 + Seed * 19.0);
    float Distance = abs(StrikeQ.x - Path);
    // Use continuous coordinates for filtering; frac derivatives create false cell rims.
    float AA = max(fwidth(StrikeP.x) + 0.7 * fwidth(StrikeP.y), 0.0015);
    float Core = 1.0 - smoothstep(0.003, 0.003 + AA, Distance);
    float Halo = exp2(-Distance * Distance * 650.0);
    // Break the bolt into bounded strokes instead of letting a bright event read as
    // one broad sheet. Keep a dim floor so the path remains spatially coherent.
    float BreakSignal = 0.65 * sin(StrikeQ.y * 31.0 + Seed * 17.0)
        + 0.35 * sin(StrikeQ.y * 73.0 - Seed2 * 11.0);
    float StrokeBreak = lerp(0.35, 1.0, smoothstep(-0.20, 0.35, BreakSignal));
    float BranchPath = Path + (StrikeQ.y - 0.48) * 0.55;
    float BranchEnds = smoothstep(0.31, 0.37, StrikeQ.y)
        * (1.0 - smoothstep(0.48, 0.52, StrikeQ.y));
    float Branch = (1.0 - smoothstep(0.0015, 0.0015 + AA,
        abs(StrikeQ.x - BranchPath))) * BranchEnds;
    float DistanceFade = 1.0 - smoothstep(1.8, 5.5, Depth);
    float Mask = step(0.42, Seed) * Life * Ends * DistanceFade * AccentVisibility;
    float3 StrikeColor = lerp(float3(0.28, 0.50, 0.75), float3(0.65, 0.48, 0.90), Seed2);
    if (WallLayer > 1.5)
    {
        // The wider opaque wall closes the bend. A restrained cool shoulder catch
        // keeps that silhouette reading as curved membrane rather than a hard mask.
          float BendRim = smoothstep(1.2, 3.0, Depth)
              * (1.0 - smoothstep(5.8, 8.0, Depth));
          Wall = Wall * 0.26 + float3(0.018, 0.065, 0.100) * BendRim
              * (0.24 + 0.76 * Shoulder);
          // Darken the shell toward each rent so the hard Masked edge lands in near-black
          // membrane rather than cutting a lit wall; the opening then reads as a torn shadowed lip.
          Wall *= lerp(0.10, 1.0, smoothstep(RentThreshold + 0.02, RentThreshold + 0.20, Height));
        Wall += StrikeColor * Mask * StrokeBreak
            * (Core * 4.35 + Branch * 2.2 + Halo * 0.45);
    }
    else
    {
          // Backscatter through the inner membrane, not another copy of the bright line.
          // Let the distance field feather itself instead of clipping the broad glow at
          // strike-cell edges: those hidden cells otherwise become visible as lit bands.
          float Scatter = 0.60 * exp2(-Distance * Distance * 180.0)
              + 0.06 * exp2(-Distance * Distance * 60.0);
          // Crossed, low-contrast variation keeps the response organic without laying a
          // single periodic wave across depth, which also reads as banding behind the bolt.
          float ScatterVariation = 0.88
              + 0.06 * sin(Angle * 4.0 + Depth * 0.61 + Seed * 12.0)
              + 0.06 * sin(Angle * 9.0 - Depth * 0.37 + Seed2 * 7.0);
          float ScatterBreak = 0.75 + 0.25 * StrokeBreak;
        float3 ToStrike = normalize(float3((StrikeQ.x - Path) * 3.0, 0.15, 1.4));
        float LitRelief = 0.18 + 0.82 * saturate(dot(Normal, ToStrike));
        float Transmission = (0.35 + 0.65 * Cavity) * LitRelief + Shoulder * 0.45;
          Wall += StrikeColor * Mask * ScatterBreak * Scatter * ScatterVariation
              * Transmission * 1.20;
    }
}
// Preserve the authored wall wherever its relief catches light, but let the genuinely dark
// troughs act as windows onto exterior portal space instead of fading the whole tunnel uniformly.
float WallCoverage = max(smoothstep(0.020, 0.18, Body), Shoulder * 0.72);
float Alpha = saturate(Opacity * WallCoverage);
if (WallLayer > 1.5)
{
    // The outer shell is Masked, not Translucent: solid membrane writes depth, so the far leg
    // of the loop stays hidden and no per-primitive translucent order is needed. Sparse rents in
    // the shadowed near-field troughs open onto the exterior sky; cover closes completely toward
    // the bend so the passage still reads as continuation.
    // Rents follow the relief troughs (low Height), not the lighting, so they stay attached to
    // the moving membrane and do not flicker with the shading direction.
    float Rent = smoothstep(RentThreshold - 0.05, RentThreshold + 0.05, Height);
    float DistantCover = smoothstep(3.4, 5.8, Depth);
    Alpha = max(Rent, DistantCover);
}
if (WallLayer > 0.5 && WallLayer < 1.5)
{
    // The inner membrane keeps slightly softer openings than the outer shell. Dense folds and
    // selected shoulders still close over the background, preserving the tunnel's depth cues.
    float InnerCoverage = max(smoothstep(0.015, 0.16, Body), Shoulder * 0.82);
    Alpha = saturate(Opacity * InnerCoverage * lerp(0.82, 1.08, Cavity));
}
return float4(Wall * EmissiveStrength, Alpha);
""")
    for node, name in zip([uv, clock, dark, bright] + scalars + [collapse, settle], names):
        mel.connect_material_expressions(node, "", flow, name)

    rgb = _expr(mat, unreal.MaterialExpressionComponentMask, -220, 0)
    rgb.set_editor_property("r", True); rgb.set_editor_property("g", True)
    rgb.set_editor_property("b", True); rgb.set_editor_property("a", False)
    alpha = _expr(mat, unreal.MaterialExpressionComponentMask, -220, 160)
    alpha.set_editor_property("r", False); alpha.set_editor_property("g", False)
    alpha.set_editor_property("b", False); alpha.set_editor_property("a", True)
    mel.connect_material_expressions(flow, "", rgb, "")
    mel.connect_material_expressions(flow, "", alpha, "")
    shaded = _expr(mat, unreal.MaterialExpressionMultiply, 0, 0)
    mel.connect_material_expressions(rgb, "", shaded, "A")
    mel.connect_material_expressions(fold_shade, "", shaded, "B")
    mel.connect_material_property(shaded, "", mp.MP_EMISSIVE_COLOR)
    mel.connect_material_property(alpha, "", mp.MP_OPACITY)
    # The same alpha feeds the Masked outer-shell instance; its clip threshold decides rent size.
    mel.connect_material_property(alpha, "", mp.MP_OPACITY_MASK)

    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("opacity_mask_clip_value", 0.333)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_static_mesh", True)
    mel.recompile_material(mat)
    _save_generated_portal_asset(obj)
    return obj


def _build_portal_flow_instance(tools, parent, spec):
    name, dark, bright, opacity, emission, scale, speed, feather, phase = spec
    asset_name = f"MI_AcPortal{name}"
    object_path = f"{PORTAL_PROTOTYPE_ROOT}/{asset_name}.{asset_name}"
    # Load directly rather than probing EditorAssetLibrary first: that library refuses to answer
    # while PIE runs, and this identity-preserving path is deliberately usable from a live editor.
    instance = unreal.load_asset(object_path)
    if instance is None:
        instance = tools.create_asset(
            asset_name, PORTAL_PROTOTYPE_ROOT, unreal.MaterialInstanceConstant,
            unreal.MaterialInstanceConstantFactoryNew())
    if instance is None:
        raise RuntimeError(f"failed to create portal flow instance {object_path}")
    if not isinstance(instance, unreal.MaterialInstanceConstant):
        raise RuntimeError(
            f"expected MaterialInstanceConstant at {object_path}; existing asset left untouched")
    instance.set_editor_property("parent", parent)
    if name in ("DistantMembrane", "MiddleFlow"):
        # The outer shell is Masked: it keeps depth-writing cover over the far leg of the loop
        # while sparse rents open onto the exterior sky. The inner membrane stays Translucent
        # and is the only blended wall layer in front of that sky.
        overrides = unreal.MaterialInstanceBasePropertyOverrides()
        overrides.set_editor_property("override_blend_mode", True)
        overrides.set_editor_property(
            "blend_mode",
            unreal.BlendMode.BLEND_MASKED if name == "DistantMembrane"
            else unreal.BlendMode.BLEND_TRANSLUCENT)
        instance.set_editor_property("base_property_overrides", overrides)
    mel = unreal.MaterialEditingLibrary
    mel.set_material_instance_vector_parameter_value(
        instance, "DarkColor", unreal.LinearColor(*dark, 1.0))
    mel.set_material_instance_vector_parameter_value(
        instance, "BrightColor", unreal.LinearColor(*bright, 1.0))
    for parameter, value in (
            ("Opacity", opacity), ("EmissiveStrength", emission),
            ("NoiseScale", scale), ("FlowSpeed", speed),
            ("Feather", feather), ("Phase", phase),
            ("WallLayer", 2.0 if name == "DistantMembrane" else 1.0 if name == "MiddleFlow" else 0.0),
            ("ShellExpansionCm", 75.0 if name == "DistantMembrane" else 0.0),
            ("RentThreshold", PORTAL_OUTER_RENT_THRESHOLD)):
        mel.set_material_instance_scalar_parameter_value(instance, parameter, value)
    mel.update_material_instance(instance)
    _save_generated_portal_asset(instance)
    return instance


def _configure_portal_tunnel_mesh(mesh):
    # The mixed opaque/additive tunnel needs the conventional raster path. Nanite's
    # auto fallback reduced this small mesh from ~28k to ~2k triangles, visibly
    # faceting the bend and undersampling its animated folds. Keep the authored mesh.
    settings = mesh.get_editor_property("nanite_settings")
    settings.set_editor_property("enabled", False)
    unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem).set_nanite_settings(
        mesh, settings, True)


def build_portal_backdrop_material(tools, mat_path=RUNTIME_CONTENT_ROOT, mat_name="M_AcPortalBackdrop"):
    """The black behind the swirl. UNLIT + OPAQUE + two-sided, emissive black. Placed as a small
    sphere around the camera (closer than world geometry), its OPAQUE depth write occludes the
    streaming-in world and gives the additive swirl a depth to sort in front of -- reproducing the
    client's black-cleared buffer, without the finicky translucency sorting a translucent backdrop
    needed. Shown/hidden via component visibility (no opacity fade)."""
    mat, obj = _fresh_material(tools, mat_name, mat_path)
    MEL = unreal.MaterialEditingLibrary
    MP = unreal.MaterialProperty
    black = _expr(mat, unreal.MaterialExpressionConstant3Vector, -320, 0)
    black.set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 0.0, 1.0))
    MEL.connect_material_property(black, "", MP.MP_EMISSIVE_COLOR)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_static_mesh", True)
    MEL.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(obj)
    unreal.log(f"[import_assets] built portal backdrop material -> {obj}")
    return obj
