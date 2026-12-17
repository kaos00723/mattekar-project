"""Portal-space effect material builders for the AC->UE importer (split out of import_assets_portal):
the radial warp graph, the portal composite/warp/dissolve and nebula cloud masters, and the body
dissolve. Verbatim code motion; builds on import_assets_portal's prototype root and asset saver."""

import os
import sys

_TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
if _TOOLS_DIR not in sys.path:
    sys.path.insert(0, _TOOLS_DIR)


import unreal
from import_assets_materials import RUNTIME_CONTENT_ROOT, _expr, _fresh_material
from import_assets_portal import PORTAL_PROTOTYPE_ROOT, _save_generated_portal_asset
from material_graph_edit import batch, quiet


def _portal_radial_warp_graph(mat, source, default_tex=None):
    """SINGLE-SAMPLE radial distortion that emulates the client's extreme-FOV exit (ADR 0012 P2).

    This is the CORE of the retail exit transition, not a polish effect: the late-90s client rendered the
    hand-off at a near-180 deg FOV and ramped it back to normal, so straight features stretch into rays
    converging at a central vanishing point (see re/assets/portal-space reference / the two acclient exit
    shots). We reproduce that in screen space so we are NOT bound by UE's 170 deg SetFOV cap. It is ONE
    texture sample at a radially-remapped UV -- deliberately NO multi-tap averaging (that was a blur, which
    is a separate polish pass that goes ON TOP, never the transition itself).

    Remap: d = uv - centre; sampleUV = centre + d * u^exp, where u = 2*max(|d.x|,|d.y|) is the normalized
    BOX radius (0 at the centre, exactly 1 on the source's rectangular edge) and exp = -Warp*WarpStrength,
    clamped to [-1, 0].

    The box metric is what makes this a FULLSCREEN bend rather than a bend inside a visible ring. u^exp
    fixes u=1, so the source's rect edge maps to the screen's rect edge and the sample provably never
    leaves the source: the largest UV component of the offset is m*u^exp = u^(1+exp)/2 <= 0.5 for u<=1 and
    exp>=-1. No clamp is needed anywhere. Using a CIRCULAR radius (|d|) instead does not fix the edge -- it
    samples off the rectangle near the borders and has to be clamped, and that clamp IS the boundary
    artifact: clamping per-UV-axis draws a rectangle ("square" mid-collapse), clamping the radius draws a
    circle (a ring where the bend starts). Both are the same mistake.

    A NEGATIVE exponent samples FURTHER from centre as you approach it, so the centre COMPRESSES to a
    distant vanishing point while the pinned edge stretches the whole frame inward -- the "receding down a
    tunnel" look of the acclient exit. (A positive exponent does the opposite -- magnifies/expands the
    centre -- which read backwards.) exp=0 (Warp 0) is identity; exp=-1 (Warp*WarpStrength = 1) makes every
    pixel sample the rect edge along its own direction, the full radial-ray collapse the exit ends on.
    Shared by the Slate composite ('ui') and the world post-process ('scene'); both take the same Warp so
    portal-space-ending and world-returning distort identically and the swap between them is hidden inside
    the peak distortion.
    """
    MEL = unreal.MaterialEditingLibrary
    if source == "ui":
        uv = _expr(mat, unreal.MaterialExpressionTextureCoordinate, -1500, 0)
        uv_out = ""
    else:
        uv = _expr(mat, unreal.MaterialExpressionScreenPosition, -1500, 0)
        uv_out = "ViewportUV"

    center = _expr(mat, unreal.MaterialExpressionConstant2Vector, -1500, 160)
    center.set_editor_property("r", 0.5)
    center.set_editor_property("g", 0.5)
    d = _expr(mat, unreal.MaterialExpressionSubtract, -1320, 40)          # d = uv - centre
    MEL.connect_material_expressions(uv, uv_out, d, "A")
    MEL.connect_material_expressions(center, "", d, "B")
    # u = 2*max(|d.x|,|d.y|): the normalized BOX radius -- 0 at the centre, exactly 1 on the source's
    # rectangular edge. (NOT length(d): a circular radius does not pin the rect edge, so it samples off the
    # source near the borders and needs a clamp -- the ring/square boundary artifact.)
    d_abs = _expr(mat, unreal.MaterialExpressionAbs, -1180, 40)
    MEL.connect_material_expressions(d, "", d_abs, "")
    dx = _expr(mat, unreal.MaterialExpressionComponentMask, -1060, 10)
    dx.set_editor_property("r", True)
    dx.set_editor_property("g", False)
    dx.set_editor_property("b", False)
    dx.set_editor_property("a", False)
    MEL.connect_material_expressions(d_abs, "", dx, "")
    dy = _expr(mat, unreal.MaterialExpressionComponentMask, -1060, 80)
    dy.set_editor_property("r", False)
    dy.set_editor_property("g", True)
    dy.set_editor_property("b", False)
    dy.set_editor_property("a", False)
    MEL.connect_material_expressions(d_abs, "", dy, "")
    m = _expr(mat, unreal.MaterialExpressionMax, -940, 40)                # m = max(|d.x|,|d.y|)
    MEL.connect_material_expressions(dx, "", m, "A")
    MEL.connect_material_expressions(dy, "", m, "B")
    two_c = _expr(mat, unreal.MaterialExpressionConstant, -940, 120)
    two_c.set_editor_property("r", 2.0)
    u = _expr(mat, unreal.MaterialExpressionMultiply, -820, 40)           # u = 2m -> 1 on the rect edge
    MEL.connect_material_expressions(m, "", u, "A")
    MEL.connect_material_expressions(two_c, "", u, "B")
    r_eps = _expr(mat, unreal.MaterialExpressionMax, -700, 60)            # avoid 0^neg at the centre
    r_eps_c = _expr(mat, unreal.MaterialExpressionConstant, -820, 140)
    r_eps_c.set_editor_property("r", 0.0015)
    MEL.connect_material_expressions(u, "", r_eps, "A")
    MEL.connect_material_expressions(r_eps_c, "", r_eps, "B")

    # exp = -Warp * WarpStrength (<= 0): a NEGATIVE radius-remap exponent so the centre RECEDES to a point.
    warp = _expr(mat, unreal.MaterialExpressionScalarParameter, -1320, 200)
    warp.set_editor_property("parameter_name", "Warp")
    warp.set_editor_property("default_value", 0.0)
    strength = _expr(mat, unreal.MaterialExpressionScalarParameter, -1320, 280)
    strength.set_editor_property("parameter_name", "WarpStrength")
    # Match ac.Portal.WarpStrength's default. The gate drives this every frame so the default is only a
    # fallback, but a disagreeing one is a trap: it makes the material preview a different effect than the
    # game, at the exact value (1.0 = exp -1) the cut's behaviour depends on.
    strength.set_editor_property("default_value", 1.0)
    neg1 = _expr(mat, unreal.MaterialExpressionConstant, -1320, 360)
    neg1.set_editor_property("r", -1.0)
    neg_strength = _expr(mat, unreal.MaterialExpressionMultiply, -1180, 300)  # -WarpStrength
    MEL.connect_material_expressions(strength, "", neg_strength, "A")
    MEL.connect_material_expressions(neg1, "", neg_strength, "B")
    exp = _expr(mat, unreal.MaterialExpressionMultiply, -1060, 300)           # exp = -Warp * WarpStrength
    MEL.connect_material_expressions(warp, "", exp, "A")
    MEL.connect_material_expressions(neg_strength, "", exp, "B")

    # factor = u^exp; sampleUV = centre + d * factor. NO clamp: u^exp pins the rect edge (u=1 -> factor 1),
    # so the offset's largest UV component is u^(1+exp)/2 <= 0.5 and the sample is in-bounds by
    # construction. The gate clamps Warp*WarpStrength to <= 1 to hold exp >= -1, which this relies on.
    factor = _expr(mat, unreal.MaterialExpressionPower, -560, 60)
    MEL.connect_material_expressions(r_eps, "", factor, "Base")
    MEL.connect_material_expressions(exp, "", factor, "Exp")
    scaled = _expr(mat, unreal.MaterialExpressionMultiply, -420, 40)      # displacement = d * u^exp
    MEL.connect_material_expressions(d, "", scaled, "A")
    MEL.connect_material_expressions(factor, "", scaled, "B")
    clamped_uv = _expr(mat, unreal.MaterialExpressionAdd, -300, 40)       # centre + displacement
    MEL.connect_material_expressions(scaled, "", clamped_uv, "A")
    MEL.connect_material_expressions(center, "", clamped_uv, "B")

    # Remastered's short ejection recoil is applied identically to both sources. Zero is
    # exactly identity for Classic/logout. Crop before offsetting so even peak shake never
    # samples outside the viewport (no clamped edge strips or off-screen editor pixels).
    motion = _expr(mat, unreal.MaterialExpressionVectorParameter, -600, 420)
    motion.set_editor_property("parameter_name", "EjectionMotion")
    motion.set_editor_property("default_value", unreal.LinearColor(0, 0, 0, 0))
    # World-side landing after the cut (drop Y, roll rad, forward push, darken). The gate drives
    # it only on the world warp during a Remastered arrival; the composite keeps it at identity.
    landing = _expr(mat, unreal.MaterialExpressionVectorParameter, -600, 520)
    landing.set_editor_property("parameter_name", "Landing")
    landing.set_editor_property("default_value", unreal.LinearColor(0, 0, 0, 0))
    recoil = _expr(mat, unreal.MaterialExpressionCustom, -280, 420)
    recoil.set_editor_property("description", "Bounded ejection stretch, screen recoil and landing stumble")
    recoil.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT2)
    inputs = []
    for name in ("UV", "Motion", "Landing"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    recoil.set_editor_property("inputs", inputs)
    recoil.set_editor_property("code", """
// Every term is clamped so the sample provably stays inside the source: the crop is shrunk by
// twice the largest offset, by the forward push, and by enough margin to cover the roll.
float2 Offset = clamp(Motion.xy, -0.04, 0.04) + float2(0.0, clamp(Landing.x, -0.03, 0.03));
float Roll = clamp(Landing.y, -0.06, 0.06);
float Push = saturate(Landing.z);
float2 Scale = min(1.0 - saturate(Motion.zw), 1.0 - 2.0 * abs(Offset));
Scale = min(Scale, 1.0 - Push) * (1.0 - 1.5 * abs(Roll));
float2 C = UV - 0.5;
float RollCos = cos(Roll);
float RollSin = sin(Roll);
C = float2(RollCos * C.x - RollSin * C.y, RollSin * C.x + RollCos * C.y);
return 0.5 + C * Scale + Offset;
""")
    MEL.connect_material_expressions(clamped_uv, "", recoil, "UV")
    MEL.connect_material_expressions(motion, "RGBA", recoil, "Motion")
    MEL.connect_material_expressions(landing, "RGBA", recoil, "Landing")

    if source == "ui":
        tap = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -260, 40)
        tap.set_editor_property("parameter_name", "PortalTexture")
        if default_tex:
            tap.set_editor_property("texture", default_tex)
        tap.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    else:
        tap = _expr(mat, unreal.MaterialExpressionSceneTexture, -260, 40)
        tap.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    MEL.connect_material_expressions(recoil, "", tap, "UVs")
    if source != "scene":
        return tap
    # Focus recovery: the landed world starts radially blurred and resolves as the glare fades
    # (Landing.w, 0..1). Nine taps along the radial direction, identity at zero. Exposure glare and
    # camera motion are applied to the real camera, not here.
    focus = _expr(mat, unreal.MaterialExpressionCustom, -60, 40)
    focus.set_editor_property("description", "Resolving radial focus blur on the landed world")
    focus.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = []
    for name in ("Center", "UV", "Landing"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    focus.set_editor_property("inputs", inputs)
    # Center is the ordinary warped sample; keeping that SceneTexture node wired is also what
    # lets SceneTextureLookup (PostProcessInput0 = 14) compile inside the custom node. The taps are
    # in ViewportUV and must be converted to buffer UV: the scene buffer is larger than the view
    # (PIE windows especially), so raw viewport coordinates near 1 read past the view rect into
    # uninitialised memory and corrupt the right and bottom edges.
    focus.set_editor_property("code", """
float Amount = saturate(Landing.w);
if (Amount <= 0.001) return Center.rgb;
float2 D = UV - 0.5;
float2 Step = D * Amount * 0.055;
float3 Sum = Center.rgb;
[unroll]
for (int I = 1; I <= 4; ++I)
{
    float2 Outward = clamp(UV + Step * (float(I) / 4.0), 0.001, 0.999);
    float2 Inward = clamp(UV - Step * (float(I) / 4.0), 0.001, 0.999);
    Sum += SceneTextureLookup(ViewportUVToSceneTextureUV(Outward, 14), 14, false).rgb;
    Sum += SceneTextureLookup(ViewportUVToSceneTextureUV(Inward, 14), 14, false).rgb;
}
return Sum / 9.0;
""")
    MEL.connect_material_expressions(tap, "", focus, "Center")
    MEL.connect_material_expressions(recoil, "", focus, "UV")
    MEL.connect_material_expressions(landing, "RGBA", focus, "Landing")
    return focus


def build_portal_composite_material(tools, default_tex, mat_path=RUNTIME_CONTENT_ROOT,
                                    mat_name="M_AcPortalComposite"):
    """Portal RT composite. Classic hard-cuts through Slate opacity; Remastered tears this
    cover open while the destination shares its short stretch/recoil (ADR 0012)."""
    mat, obj = _fresh_material(tools, mat_name, mat_path)
    MEL = unreal.MaterialEditingLibrary
    MP = unreal.MaterialProperty
    # Domain/blend FIRST: MP_OPACITY is only an ACTIVE property on a translucent UI material -- on the
    # default Opaque material the Opacity connect silently no-ops and it renders fully opaque.
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_UI)
    # Must stay Translucent: this widget is the cover over the streaming-in world, so its alpha
    # has to occlude. Additive would add the tunnel over the world and expose it through every
    # dark pixel for the entire hold.
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    warped = _portal_radial_warp_graph(mat, "ui", default_tex)
    uv = _expr(mat, unreal.MaterialExpressionTextureCoordinate, 0, 200)
    rupture = _expr(mat, unreal.MaterialExpressionScalarParameter, 0, 320)
    rupture.set_editor_property("parameter_name", "Rupture")
    rupture.set_editor_property("default_value", 0.0)
    tear = _expr(mat, unreal.MaterialExpressionCustom, 240, 40)
    tear.set_editor_property("description", "Remastered cover: hard cut at peak collapse, no drawn tear")
    tear.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    inputs = []
    for name in ("Portal", "UV", "Rupture"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    tear.set_editor_property("inputs", inputs)
    tear.set_editor_property("code", """
// Exact endpoints matter: ordinary load holds cannot expose the destination, and a late
// frame must never replay the cover. Both the drawn zipper tear and the radial shred were
// judged not to read in motion, so this is retail's approach: the cover is whole until the
// peak collapse to rays, then gone. The peak distortion hides the source switch.
if (Rupture < 0.5) return float4(Portal, 1.0);
return float4(0, 0, 0, 0);
""")
    for node, name in ((warped, "Portal"), (uv, "UV"), (rupture, "Rupture")):
        MEL.connect_material_expressions(node, "", tear, name)
    rgb = _expr(mat, unreal.MaterialExpressionComponentMask, 480, 40)
    rgb.set_editor_property("r", True); rgb.set_editor_property("g", True)
    rgb.set_editor_property("b", True); rgb.set_editor_property("a", False)
    alpha = _expr(mat, unreal.MaterialExpressionComponentMask, 480, 200)
    alpha.set_editor_property("r", False); alpha.set_editor_property("g", False)
    alpha.set_editor_property("b", False); alpha.set_editor_property("a", True)
    MEL.connect_material_expressions(tear, "", rgb, "")
    MEL.connect_material_expressions(tear, "", alpha, "")
    MEL.connect_material_property(rgb, "", MP.MP_EMISSIVE_COLOR)
    MEL.connect_material_property(alpha, "", MP.MP_OPACITY)
    MEL.recompile_material(mat)
    _save_generated_portal_asset(obj)
    unreal.log(f"[import_assets] built portal composite material -> {obj}")
    return obj


def build_portal_warp_material(tools, mat_path=RUNTIME_CONTENT_ROOT, mat_name="M_AcPortalWarp"):
    """Post-process companion to M_AcPortalComposite; warps the loaded world during reveal."""
    mat, obj = _fresh_material(tools, mat_name, mat_path)
    MEL = unreal.MaterialEditingLibrary
    warped = _portal_radial_warp_graph(mat, "scene")
    MEL.connect_material_property(warped, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    MEL.recompile_material(mat)
    _save_generated_portal_asset(obj)
    unreal.log(f"[import_assets] built portal warp material -> {obj}")
    return obj


def build_portal_dissolve_material(tools, mat_path=RUNTIME_CONTENT_ROOT, mat_name="M_AcPortalDissolve"):
    """Classic's additive player-dissolve glow; Remastered accents live on the wall."""
    mat, obj = _fresh_material(tools, mat_name, mat_path)
    MEL = unreal.MaterialEditingLibrary
    MP = unreal.MaterialProperty

    color = _expr(mat, unreal.MaterialExpressionVectorParameter, -420, 0)
    color.set_editor_property("parameter_name", "Color")
    color.set_editor_property("default_value", unreal.LinearColor(0.24, 0.01, 0.65, 1.0))
    boost = _expr(mat, unreal.MaterialExpressionScalarParameter, -420, 180)
    boost.set_editor_property("parameter_name", "Boost")
    boost.set_editor_property("default_value", 1.8)
    glow = _expr(mat, unreal.MaterialExpressionMultiply, -100, 60)
    MEL.connect_material_expressions(color, "RGB", glow, "A")
    MEL.connect_material_expressions(boost, "", glow, "B")
    MEL.connect_material_property(glow, "", MP.MP_EMISSIVE_COLOR)
    opacity = _expr(mat, unreal.MaterialExpressionConstant, -100, 210)
    opacity.set_editor_property("r", 1.0)
    MEL.connect_material_property(opacity, "", MP.MP_OPACITY)

    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("used_with_static_mesh", True)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    MEL.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(obj)
    unreal.log(f"[import_assets] built portal dissolve material -> {obj}")
    return obj


def build_portal_nebula_cloud_material(
        tools, mat_path=PORTAL_PROTOTYPE_ROOT, mat_name="M_AcPortalNebulaCloud"):
    """Exterior sky for Remastered portal space, applied to the capture's backdrop sphere.

    The distant superstructure is painted on the opaque backdrop rather than on a translucent
    volume near the tunnel, so it is always the farthest surface: depth ordering against the
    masked outer shell and the translucent inner membrane is free, and no sort priority is
    involved. The material ray-marches two bounded virtual volumes along the view ray, a far
    superstructure and a nearer passing structure, and composites the nearer over the farther.
    Their world-space centres, radii and fade weights arrive as parameters from the teleport
    gate, which moves them at different rates so the exterior carries real parallax. Pixels
    whose view ray misses both volumes stay black, preserving the black-cover contract.
    """
    mat, obj = _fresh_material(tools, mat_name, mat_path)
    mel = unreal.MaterialEditingLibrary
    mp = unreal.MaterialProperty

    camera_position = _expr(mat, unreal.MaterialExpressionCameraPositionWS, -700, -220)
    camera_vector = _expr(mat, unreal.MaterialExpressionCameraVectorWS, -700, -140)
    vector_specs = (("VolumeCenter", -60), ("VolumeCenter2", 40))
    vectors = []
    for name, y in vector_specs:
        node = _expr(mat, unreal.MaterialExpressionVectorParameter, -700, y)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("default_value", unreal.LinearColor(0.0, 0.0, 0.0, 0.0))
        vectors.append(node)
    # Seen only through rents and the 0.84 inner membrane, so the formation carries more
    # opacity/brightness than the earlier free-floating volume did.
    scalar_specs = (
        ("VolumeRadius", 1.0), ("VolumeRadius2", 1.0),
        ("CloudSeed", 0.37), ("CloudSeed2", 0.61),
        ("Visibility", 1.0), ("Visibility2", 1.0),
        ("CloudOpacity", 0.7), ("CloudBrightness", 5.0), ("CloudViewSpin", 0.0))
    scalars = []
    for index, (name, value) in enumerate(scalar_specs):
        node = _expr(mat, unreal.MaterialExpressionScalarParameter, -700, 140 + index * 80)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("default_value", value)
        scalars.append(node)
    cloud = _expr(mat, unreal.MaterialExpressionCustom, -300, 40)
    cloud.set_editor_property("description", "Ray-marched exterior superstructures with parallax")
    cloud.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    input_names = (["CameraPosition", "CameraVector"] + [name for name, _y in vector_specs]
                   + [name for name, _value in scalar_specs])
    inputs = []
    for name in input_names:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    cloud.set_editor_property("inputs", inputs)
    cloud.set_editor_property("code", """
float3 Centers[2] = { VolumeCenter, VolumeCenter2 };
float Radii[2] = { max(VolumeRadius, 1.0), max(VolumeRadius2, 1.0) };
float Seeds[2] = { frac(CloudSeed * 17.371 + 0.137), frac(CloudSeed2 * 17.371 + 0.137) };
float Weights[2] = { saturate(Visibility), saturate(Visibility2) };
float3 RayDir = -normalize(CameraVector);
float SpinCos = cos(CloudViewSpin);
float SpinSin = sin(CloudViewSpin);
float3 Colors[2] = { float3(0.0, 0.0, 0.0), float3(0.0, 0.0, 0.0) };
float Alphas[2] = { 0.0, 0.0 };
float Starts[2] = { 1.0e9, 1.0e9 };
[unroll]
for (int V = 0; V < 2; ++V)
{
    float Seed = Seeds[V];
    float RadiusWorld = Radii[V];
    float3 CameraOffset = CameraPosition - Centers[V];
    float RayB = dot(CameraOffset, RayDir);
    float RayC = dot(CameraOffset, CameraOffset) - RadiusWorld * RadiusWorld;
    float RayH = RayB * RayB - RayC;
    if (RayH <= 0.0 || Weights[V] <= 0.001) continue;
    float RayRoot = sqrt(RayH);
    float RayStart = max(0.0, -RayB - RayRoot);
    float RayEnd = max(RayStart, -RayB + RayRoot);
    float StepLength = (RayEnd - RayStart) / 20.0;
    float SheetAngle = (Seed - 0.5) * 0.35;
    float SheetCos = cos(SheetAngle);
    float SheetSin = sin(SheetAngle);
    float Accumulated = 0.0;
    float RimAccumulated = 0.0;
    float WarmAccumulated = 0.0;
    [unroll]
    for (int I = 0; I < 20; ++I)
    {
        float RayT = RayStart + StepLength * (float(I) + 0.5);
        float3 S = (CameraOffset + RayDir * RayT) / RadiusWorld;
        S.yz = float2(SpinCos * S.y + SpinSin * S.z,
            -SpinSin * S.y + SpinCos * S.z);
        float R = length(S);
        float2 Plane = float2(SheetCos * S.y + SheetSin * S.z,
            -SheetSin * S.y + SheetCos * S.z);
        float BillowA = sin((S.x + Seed) * 8.1 + sin(S.z * 5.3 - Seed * 7.0))
            * sin((S.y - Seed) * 7.3 + sin(S.x * 4.7 + Seed * 5.0));
        float BillowB = sin((S.x + S.y) * 5.1 + Seed * 13.0)
            * sin((S.y - S.z) * 4.3 - Seed * 17.0);
        float BillowC = sin((S.z + S.x * 0.6) * 9.7 - Seed * 23.0)
            * sin((S.y + S.z * 0.7) * 6.9 + Seed * 11.0);
        float U = Plane.x;
        float Vc = Plane.y;
        float TallT = saturate((Vc + 0.72) / 1.50);
        float TallCenter = -0.28 + 0.055 * sin(Vc * 6.2 + Seed * 13.0);
        float TallWidth = lerp(0.165, 0.045, TallT);
        float TallField = min(TallWidth - abs(U - TallCenter), min(Vc + 0.72, 0.78 - Vc));
        float MidT = saturate((Vc + 0.68) / 1.18);
        float MidCenter = 0.055 + 0.045 * sin(Vc * 7.7 - Seed * 9.0);
        float MidWidth = lerp(0.145, 0.042, MidT);
        float MidField = min(MidWidth - abs(U - MidCenter), min(Vc + 0.68, 0.50 - Vc));
        float ShortT = saturate((Vc + 0.60) / 0.88);
        float ShortCenter = 0.34 + 0.040 * sin(Vc * 8.3 + Seed * 7.0);
        float ShortWidth = lerp(0.125, 0.038, ShortT);
        float ShortField = min(ShortWidth - abs(U - ShortCenter), min(Vc + 0.60, 0.28 - Vc));
        float BaseField = 0.72 - length(float2(U / 0.58, (Vc + 0.63) / 0.25));
        float2 BranchA = float2(0.03, -0.08);
        float2 BranchB = float2(0.39, 0.15);
        float2 BranchDelta = BranchB - BranchA;
        float BranchT = saturate(dot(float2(U, Vc) - BranchA, BranchDelta)
            / dot(BranchDelta, BranchDelta));
        float BranchField = 0.045 - length(float2(U, Vc) - (BranchA + BranchT * BranchDelta));
        float ShapeField = max(BaseField, max(max(TallField, MidField), max(ShortField, BranchField)));
        ShapeField += 0.044 * BillowA + 0.032 * BillowB;
        float CoreShape = smoothstep(-0.006, 0.026, ShapeField);
        float OuterShape = smoothstep(-0.045, 0.006, ShapeField);
        float RimShape = saturate(OuterShape - CoreShape);
        float Warp = 0.12 * sin(U * 4.3 + Seed * 17.0)
            + 0.08 * sin(Vc * 5.1 - Seed * 11.0);
        float CoreDepth = exp(-pow((S.x - Warp) / 0.28, 2.0));
        float RimDepth = exp(-pow((S.x - Warp) / 0.35, 2.0));
        float Edge = 1.0 - smoothstep(0.72, 0.98, R);
        float Cavity = smoothstep(0.72, 0.94,
            0.52 + 0.20 * BillowA + 0.16 * BillowB + 0.12 * BillowC);
        float DustBreak = smoothstep(0.28, 0.66,
            0.49 + 0.20 * BillowA + 0.15 * BillowB + 0.11 * BillowC);
        float CoreSample = CoreShape * CoreDepth * Edge * (0.12 + 0.88 * DustBreak)
            * (1.0 - 0.72 * Cavity);
        float RimSample = RimShape * RimDepth * Edge * (0.18 + 0.82 * DustBreak);
        Accumulated += CoreSample * (StepLength / RadiusWorld) * 2.15;
        RimAccumulated += RimSample * (StepLength / RadiusWorld) * 2.75;
        WarmAccumulated += RimSample * smoothstep(0.62, 0.90, 0.5 + 0.5 * BillowC)
            * (StepLength / RadiusWorld) * 2.75;
    }
    float Density = 1.0 - exp(-1.80 * Accumulated);
    float RimDensity = 1.0 - exp(-2.20 * RimAccumulated);
    float Alpha = CloudOpacity * saturate(1.35 * Density + 0.32 * RimDensity) * Weights[V];
    float WarmRatio = saturate(WarmAccumulated / max(RimAccumulated, 0.001));
    float3 CoreColor = lerp(float3(0.018, 0.012, 0.020), float3(0.155, 0.045, 0.028),
        saturate(Density * 0.78));
    float3 CyanEdge = float3(0.040, 0.320, 0.490);
    float3 WarmEdge = float3(0.720, 0.170, 0.045);
    float3 EdgeColor = lerp(CyanEdge, WarmEdge, 0.48 * WarmRatio);
    float3 Color = lerp(CoreColor, EdgeColor, saturate(RimDensity * 1.45));
    Color += EdgeColor * RimDensity * CloudBrightness;
    Colors[V] = Color;
    Alphas[V] = Alpha;
    Starts[V] = RayStart;
}
// Composite the nearer structure over the farther one; the backdrop itself is opaque black.
float NearIsSecond = step(Starts[1], Starts[0]);
float3 NearColor = lerp(Colors[0], Colors[1], NearIsSecond);
float NearAlpha = lerp(Alphas[0], Alphas[1], NearIsSecond);
float3 FarColor = lerp(Colors[1], Colors[0], NearIsSecond);
float FarAlpha = lerp(Alphas[1], Alphas[0], NearIsSecond);
return FarColor * FarAlpha * (1.0 - NearAlpha) + NearColor * NearAlpha;
""")
    for node, name in zip([camera_position, camera_vector] + vectors + scalars, input_names):
        mel.connect_material_expressions(node, "", cloud, name)
    mel.connect_material_property(cloud, "", mp.MP_EMISSIVE_COLOR)

    # Same contract as M_AcPortalBackdrop: UNLIT + OPAQUE + two-sided, viewed from inside.
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_static_mesh", True)
    mel.recompile_material(mat)
    _save_generated_portal_asset(obj)
    unreal.log(f"[import_assets] built portal nebula-sky material -> {obj}")
    return obj


def build_body_dissolve_material(tools, mat_path=RUNTIME_CONTENT_ROOT, mat_name="M_AcBodyDissolve"):
    """Masked, temporal-dithered, lit stand-in for a character surface, used ONLY for the
    recall/portal mesh dissolve. The mirror swaps the PLAYER's mesh materials to per-slot MIDs of
    this during a dissolve, copying each slot's BaseColorTexture, and fades AcDissolve 0->1 so the
    body crossfades to invisible and back on reform. Masked (not translucent) so the pass writes
    depth and the mesh self-occludes -- a true-alpha twin let AC's single-quad shells bleed the face
    through the back of the head. Scoped to the player at runtime: the shared world surface MICs are
    deliberately NOT re-parented, which would change the whole world.

    The AC character surfaces (surface_0x MICs -> engine MI_Default_Mask_DS) carry only one
    per-surface param, BaseColorTexture (the base supplies the rest). The dissolve twin composes the
    same weather graph, then dithers coverage = tex.A * (1 - AcDissolve) to an opacity mask, so
    proximity and script fades do not erase wetness or accumulated snow. glTF/Interchange meshes
    carry their own UVs sampled directly (no V-flip, unlike other builders' static-mesh samplers)."""
    mat, obj = _fresh_material(tools, mat_name, mat_path)
    # One batch: the graph compiles once, complete, when it ends (#2547).
    with batch(mat):
        MEL = unreal.MaterialEditingLibrary
        MP = unreal.MaterialProperty

        tex = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -520, 0)
        tex.set_editor_property("parameter_name", "BaseColorTexture")
        mf_obj = f"{RUNTIME_CONTENT_ROOT}/MF_AcSurfaceWeather.MF_AcSurfaceWeather"
        world_mpc_obj = f"{RUNTIME_CONTENT_ROOT}/MPC_AcWorld.MPC_AcWorld"
        coverage_default_obj = f"{RUNTIME_CONTENT_ROOT}/T_AcCoverageDefault.T_AcCoverageDefault"
        if (unreal.EditorAssetLibrary.does_asset_exist(mf_obj)
                and unreal.EditorAssetLibrary.does_asset_exist(world_mpc_obj)
                and unreal.EditorAssetLibrary.does_asset_exist(coverage_default_obj)):
            import surface_weather_graph as swg
            swg.compose_wet_only(mat, tex, "RGB", mf_obj, world_mpc_obj, coverage_default_obj,
                                 x=260, y=0, allow_snow=True)
        else:
            MEL.connect_material_property(tex, "RGB", MP.MP_BASE_COLOR)

        # Coverage = tex.A * (1 - AcDissolve) drives a NaN-safe golden-ratio temporal dither (see
        # surface_weather_graph.build_dissolve_dither) on a MASKED material, so the fade pass WRITES
        # DEPTH and the mesh self-occludes. A translucent twin could not, so AC's single-quad shells bled
        # the face through the back of the head mid-fade; the dither the temporal upscaler resolves is
        # the trade for a solid, correctly occluded body. Keeps the surface's cutout alpha.
        diss = _expr(mat, unreal.MaterialExpressionScalarParameter, -520, 300)
        diss.set_editor_property("parameter_name", "AcDissolve")
        diss.set_editor_property("default_value", 0.0)
        dinv = _expr(mat, unreal.MaterialExpressionOneMinus, -320, 300)
        MEL.connect_material_expressions(diss, "", dinv, "")
        omul = _expr(mat, unreal.MaterialExpressionMultiply, -140, 160)
        MEL.connect_material_expressions(tex, "A", omul, "A")
        MEL.connect_material_expressions(dinv, "", omul, "B")
        import surface_weather_graph as swg
        dither = swg.build_dissolve_dither(mat, omul)
        MEL.connect_material_property(dither, "", MP.MP_OPACITY_MASK)
        # Two-sided (matches the opaque surface_0x -> MI_Default_Mask_DS): emit a world-space shading
        # normal flipped toward the camera, whichever way the triangle is wound (see the helper). Runs
        # for BOTH the weather-composed and the fallback paths (the helper starts from the vertex normal
        # when compose drove none).
        swg.apply_two_sided_normal(mat)

        quiet(mat, "blend_mode", unreal.BlendMode.BLEND_MASKED)
        quiet(mat, "opacity_mask_clip_value", 0.333)
        quiet(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
        # Two-sided to match the opaque character (surface_0x -> engine MI_Default_Mask_DS is double-
        # sided), so its back-facing shell triangles are not culled mid-fade; masked writes depth so the
        # mesh still self-occludes, and apply_two_sided_normal (above) keeps every face lit for the viewer.
        quiet(mat, "two_sided", True)
        quiet(mat, "used_with_skeletal_mesh", True)
        quiet(mat, "used_with_static_mesh", True)
    unreal.EditorAssetLibrary.save_asset(obj)
    unreal.log(f"[import_assets] built body dissolve material -> {obj}")
    # Its front-surface translucent twin, for steady translucency and the close-camera fade (#4750).
    import front_surface_twin
    front_surface_twin.build(obj)
    return obj
