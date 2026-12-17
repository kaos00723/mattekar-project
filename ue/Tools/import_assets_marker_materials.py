"""Particle and marker material builders for the AC->UE importer (split out of import_assets_portal).
Verbatim code motion; uses only the import_assets_materials foundation plus unreal."""

import os
import sys

_TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
if _TOOLS_DIR not in sys.path:
    sys.path.insert(0, _TOOLS_DIR)


import unreal
from import_assets_materials import RUNTIME_CONTENT_ROOT, _expr


def build_particle_material(tools, mat_path=RUNTIME_CONTENT_ROOT, mat_name="M_AcParticle",
                            translucent=False):
    """Master materials for DAT particle emitters. datpipe records each particle GfxObj's
    surface blend (Particles.MeshRecord): surfaces with the ADDITIVE SurfaceType flag
    (portal swirls, campfire flames) the client draws additively; the rest (snowflakes,
    leaves, blood -- ClipMap cutout art, often on a WHITE background) it alpha-blends.
    Rendering the second class additively ignores the cutout and shows the whole quad (the
    "frost bolt snowflakes are squares" bug); rendering the first class alpha-blended caps
    the stacked brightness at the texture color (the "portal center is not hot white" bug).
    So we build BOTH:

    - M_AcParticle (translucent=False): UNLIT + ADDITIVE, emissive = tex.RGB * tex.A *
      per-instance custom data float 0 (the emitter's translucency ramp, written as opacity
      by UAcParticleComponent). tex.A is a no-op for the luminous art (fully opaque) but
      keeps any alpha-keyed texture safe on this path.
    - M_AcParticleTranslucent (translucent=True): UNLIT + TRANSLUCENT, emissive = tex.RGB,
      opacity = tex.A * instance ramp * (1 - "Translucency" scalar param, the surface's
      baked constant translucency).

    Same static-mesh V-flip as M_AcOverride (hand-built sampler vs Interchange convention);
    both divide the scene's fixed exposure back out of the emissive (see below).

    These are project-authored Base masters (mat_path defaults to RUNTIME_CONTENT_ROOT -> chunk0)
    so a cookless set with no pakchunk1 can still bind them; unlike every other family, particles
    shade through this MID rather than a Base M_RuntimeContent* master. They carry NO default
    BaseColor texture on purpose: the runtime MID always sets "BaseColor" per gfx
    (AcAssetLibrary::ResolveParticleMID), so a baked default would only add a chunk1 texture
    reference that breaks Base's chunk0 self-containment (matches the M_RuntimeContent* masters)."""
    obj = f"{mat_path}/{mat_name}.{mat_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(obj):
        unreal.EditorAssetLibrary.delete_asset(obj)
    mat = tools.create_asset(mat_name, mat_path, unreal.Material, unreal.MaterialFactoryNew())
    MEL = unreal.MaterialEditingLibrary
    MP = unreal.MaterialProperty

    tex = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -520, 0)
    tex.set_editor_property("parameter_name", "BaseColor")
    # No default texture: the runtime MID always binds "BaseColor", and a baked default would
    # pull a chunk1 particle texture into this Base (chunk0) master. See the docstring.
    # V-flip (static-mesh convention; see build_override_material).
    uv = _expr(mat, unreal.MaterialExpressionTextureCoordinate, -980, 0)
    umask = _expr(mat, unreal.MaterialExpressionComponentMask, -820, -60)
    umask.set_editor_property("r", True); umask.set_editor_property("g", False)
    umask.set_editor_property("b", False); umask.set_editor_property("a", False)
    vmask = _expr(mat, unreal.MaterialExpressionComponentMask, -820, 80)
    vmask.set_editor_property("r", False); vmask.set_editor_property("g", True)
    vmask.set_editor_property("b", False); vmask.set_editor_property("a", False)
    vflip = _expr(mat, unreal.MaterialExpressionOneMinus, -660, 80)
    flipped = _expr(mat, unreal.MaterialExpressionAppendVector, -600, 0)
    MEL.connect_material_expressions(uv, "", umask, "")
    MEL.connect_material_expressions(uv, "", vmask, "")
    MEL.connect_material_expressions(vmask, "", vflip, "")
    MEL.connect_material_expressions(umask, "", flipped, "A")
    MEL.connect_material_expressions(vflip, "", flipped, "B")
    MEL.connect_material_expressions(flipped, "", tex, "UVs")

    # Life-ramp opacity: instance custom data 0 (default 1 when no instance data bound).
    picd = _expr(mat, unreal.MaterialExpressionPerInstanceCustomData, -520, 220)
    picd.set_editor_property("const_default_value", 1.0)
    # x EyeAdaptationInverse: the scene runs a fixed manual exposure (ac.ExposureEV) calibrated
    # for the physically-lit world, which crushes a <=1 unlit emissive to near-black -- the
    # "particles are far more transparent than acclient" symptom. The client draws these sprites
    # in LDR with no exposure at all, so dividing the exposure back out reproduces its
    # brightness exactly, at ANY EV (unlike M_AcMarker's fixed HUD-style overdrive constant).
    eai = _expr(mat, unreal.MaterialExpressionEyeAdaptationInverse, -260, 220)
    if translucent:
        # Emissive = tex.rgb / exposure; opacity = tex.a * ramp * (1 - surface translucency).
        expmul = _expr(mat, unreal.MaterialExpressionMultiply, -100, 0)
        MEL.connect_material_expressions(tex, "RGB", expmul, "A")
        MEL.connect_material_expressions(eai, "", expmul, "B")
        MEL.connect_material_property(expmul, "", MP.MP_EMISSIVE_COLOR)
        trans = _expr(mat, unreal.MaterialExpressionScalarParameter, -520, 340)
        trans.set_editor_property("parameter_name", "Translucency")
        trans.set_editor_property("default_value", 0.0)
        tinv = _expr(mat, unreal.MaterialExpressionOneMinus, -360, 340)
        MEL.connect_material_expressions(trans, "", tinv, "")
        amul = _expr(mat, unreal.MaterialExpressionMultiply, -260, 120)
        MEL.connect_material_expressions(tex, "A", amul, "A")
        MEL.connect_material_expressions(picd, "", amul, "B")
        omul = _expr(mat, unreal.MaterialExpressionMultiply, -100, 200)
        MEL.connect_material_expressions(amul, "", omul, "A")
        MEL.connect_material_expressions(tinv, "", omul, "B")
        MEL.connect_material_property(omul, "", MP.MP_OPACITY)
    else:
        # emissive = tex.rgb * tex.a * ramp^2.2 * Boost / exposure (additive: black texels
        # vanish; the alpha multiply blanks any keyed background that isn't already black).
        #
        # The client ADDS these sprites in LDR sRGB space with a hard clamp: N stacked quads
        # saturate to white far faster than a linear-HDR sum fed through the filmic
        # tonemapper, and no uniform gain can fix it (matching the hot portal core washes
        # out the arms -- concave tonemapper vs linear-until-clip). Offline sim of the
        # classic portal emitter (12 quads, real texture, both blend models; see PR #226)
        # found the achievable transfer family: per-quad emissive =
        # (srgb_texel * tex_alpha * ramp)^Shape * Boost. The sRGB sample already contributes ^2.2 and
        # the ramp is pre-raised to ^2.2 to match it, so the material's Shape param is the
        # residual exponent (total/2.2). The corrected live calibration is total gamma 1.3,
        # boost 0.9: it preserves the client's cloudy midtones while keeping the white core
        # localized and individual streaks separated. The former 3/30 calibration produced a
        # harsh color-burn response; the interim 1/3 calibration overexposed the whole stack.
        # This legacy master is no longer driven at runtime; classic particles render through
        # M_RuntimeParticleAdditive (display-referred, after the tone curve) (build_runtime_content_base.py).
        amul = _expr(mat, unreal.MaterialExpressionMultiply, -400, 0)
        MEL.connect_material_expressions(tex, "RGB", amul, "A")
        MEL.connect_material_expressions(tex, "A", amul, "B")
        rpow = _expr(mat, unreal.MaterialExpressionPower, -400, 220)
        rexp = _expr(mat, unreal.MaterialExpressionConstant, -500, 300)
        rexp.set_editor_property("r", 2.2)
        MEL.connect_material_expressions(picd, "", rpow, "Base")
        MEL.connect_material_expressions(rexp, "", rpow, "Exp")
        mul = _expr(mat, unreal.MaterialExpressionMultiply, -320, 60)
        MEL.connect_material_expressions(amul, "", mul, "A")
        MEL.connect_material_expressions(rpow, "", mul, "B")
        shape = _expr(mat, unreal.MaterialExpressionPower, -240, 60)
        sexp = _expr(mat, unreal.MaterialExpressionScalarParameter, -320, 160)
        sexp.set_editor_property("parameter_name", "Shape")
        sexp.set_editor_property("default_value", 1.3/2.2)
        MEL.connect_material_expressions(mul, "", shape, "Base")
        MEL.connect_material_expressions(sexp, "", shape, "Exp")
        boost = _expr(mat, unreal.MaterialExpressionScalarParameter, -240, 300)
        boost.set_editor_property("parameter_name", "Boost")
        boost.set_editor_property("default_value", 0.9)
        bmul = _expr(mat, unreal.MaterialExpressionMultiply, -160, 120)
        MEL.connect_material_expressions(shape, "", bmul, "A")
        MEL.connect_material_expressions(boost, "", bmul, "B")
        expmul = _expr(mat, unreal.MaterialExpressionMultiply, -80, 60)
        MEL.connect_material_expressions(bmul, "", expmul, "A")
        MEL.connect_material_expressions(eai, "", expmul, "B")
        MEL.connect_material_property(expmul, "", MP.MP_EMISSIVE_COLOR)

    mat.set_editor_property("blend_mode",
        unreal.BlendMode.BLEND_TRANSLUCENT if translucent else unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    MEL.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(obj)
    unreal.log(f"[import_assets] built particle material -> {obj}")
    return obj


def build_marker_material(tools, mat_path=RUNTIME_CONTENT_ROOT, mat_name="M_AcMarker"):
    """Master material for D3DService world markers (ADR 0008 B2c) -- Decal's radar arrows /
    pointers / shapes, re-emitted by the bridge and re-anchored to the mirrored actors. DEFAULT
    LIT + MASKED + backface-culled, base color = "Color" vector param, opacity mask = "Alpha"
    scalar param. The depth-writing masked pass makes a closed marker self-occlude as well as
    occlude against the world like Decal's original geometry. The runtime makes a MID per marker
    and sets Color/Alpha from the marker's ARGB;
    static-mesh usage for the engine basic-shape meshes it lands on. No external inputs -- purely
    code-defined (gated on its own source in main)."""
    obj = f"{mat_path}/{mat_name}.{mat_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(obj):
        unreal.EditorAssetLibrary.delete_asset(obj)
    mat = tools.create_asset(mat_name, mat_path, unreal.Material, unreal.MaterialFactoryNew())
    MEL = unreal.MaterialEditingLibrary
    MP = unreal.MaterialProperty

    color = _expr(mat, unreal.MaterialExpressionVectorParameter, -520, 0)
    color.set_editor_property("parameter_name", "Color")
    color.set_editor_property("default_value", unreal.LinearColor(1.0, 0.5, 0.0, 1.0))
    alpha = _expr(mat, unreal.MaterialExpressionScalarParameter, -520, 240)
    alpha.set_editor_property("parameter_name", "Alpha")
    alpha.set_editor_property("default_value", 1.0)
    roughness = _expr(mat, unreal.MaterialExpressionConstant, -260, 120)
    roughness.set_editor_property("r", 1.0)
    specular = _expr(mat, unreal.MaterialExpressionConstant, -260, 240)
    specular.set_editor_property("r", 0.0)
    MEL.connect_material_property(color, "RGB", MP.MP_BASE_COLOR)
    MEL.connect_material_property(alpha, "", MP.MP_OPACITY_MASK)
    MEL.connect_material_property(roughness, "", MP.MP_ROUGHNESS)
    MEL.connect_material_property(specular, "", MP.MP_SPECULAR)

    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("opacity_mask_clip_value", 0.01)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("translucency_lighting_mode",
                            unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    mat.set_editor_property("two_sided", False)
    mat.set_editor_property("disable_depth_test", False)
    mat.set_editor_property("used_with_static_mesh", True)
    MEL.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(obj)
    unreal.log(f"[import_assets] built marker material -> {obj}")
    return obj
