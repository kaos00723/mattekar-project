"""Breaker spray and underwater materials for the AC->UE importer (split out of import_assets_water).
Verbatim code motion; shares helpers/constants via import_assets_materials."""
import os
import sys
_TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
if _TOOLS_DIR not in sys.path:
    sys.path.insert(0, _TOOLS_DIR)
import unreal
import precision_field
from import_assets_materials import (
    RUNTIME_CONTENT_ROOT,
    _coverage_default_texture,
    _expr,
    _fresh_material,
    _shore_default_texture,
    build_sea_exposure,
)

# ADR 0031 P5B reviewed underwater bodies. The underwater base-boundary pass (section 8) enables
# only over bodies listed here, reviewed bridge/building-free. P5B's live per-body art review
# provisioned dedicated water over production landblocks and reviewed the eligible surfaces; the
# Ocean/Lake/Pond reference bodies (the only classes the pass admits -- River/Wetland are
# class-disabled) were clear of overhead structures at the reviewed vantage, and the runtime
# overlap+ray gate is the per-frame backstop. Body ids are the P5A whole-world reconstruction
# FMattekarWaterBodyId digests, stable while the P5A classifier config is frozen; a classifier
# re-key regenerates these ids and this list must be regenerated with them.
WATER_UNDERWATER_REVIEWED_BODIES = (
    ("5a68f9933a9f22710cd0933a6f1297e284e048387002b152dbe96f5678aafc71",
     "Ocean/coastal (P5A component 0)"),
    ("9f7fb7524aaa0b0ca1fbc8637a5c5dc6ac550867b3efdca3da4a19401f858596",
     "Lake (P5A component 1)"),
    ("9336657439557b1c7c70885013cdcbd5265510e0a5d69139b5f54d8768d2b3ad",
     "Pond/pool (P5A component 5)"),
)


def build_breaker_spray_material(tools, world_mpc_obj, weather_mpc_obj,
                                 mat_path=f"{RUNTIME_CONTENT_ROOT}/Water"):
    """Shoreline mesh section 1 carries the spray's rest positions and quad corners."""
    mat, obj = _fresh_material(tools, "M_AcBreakerSpray", mat_path)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("translucency_lighting_mode",
                            unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
    mat.set_editor_property("has_pixel_animation", True)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("max_world_position_offset_displacement", 1000.0)
    MEL = unreal.MaterialEditingLibrary
    MP = unreal.MaterialProperty
    output = unreal.CustomMaterialOutputType
    weather = unreal.load_asset(weather_mpc_obj)

    def connect(source, pin, dest, name):
        if not MEL.connect_material_expressions(source, pin, dest, name):
            raise RuntimeError(f"Cannot connect breaker spray {pin} to {name}")

    def create(cls, x, y):
        node = _expr(mat, cls, x, y)
        if cls == unreal.MaterialExpressionWorldPosition:
            node.set_editor_property("world_position_shader_offset",
                                     unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
        return node

    def coord(index):
        node = create(unreal.MaterialExpressionTextureCoordinate, -780, index * 140)
        node.set_editor_property("coordinate_index", index)
        return node

    def collection(name, y):
        node = create(unreal.MaterialExpressionCollectionParameter, -780, y)
        node.set_editor_property("collection", weather)
        node.set_editor_property("parameter_name", name)
        return node

    def texture(name, path, y):
        node = create(unreal.MaterialExpressionTextureObjectParameter, -780, y)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("texture", unreal.load_asset(path))
        return node

    def custom(description, inputs, code, kind, x, y, extra=None):
        node = create(unreal.MaterialExpressionCustom, x, y)
        node.set_editor_property("description", description)
        node.set_editor_property("output_type", kind)
        node.set_editor_property("include_file_paths", ["/Plugin/AcBridge/Private/AcBreakerSpray.ush"])
        if extra:
            parcel = unreal.CustomOutput()
            parcel.set_editor_property("output_name", extra)
            parcel.set_editor_property("output_type", output.CMOT_FLOAT4)
            node.set_editor_property("additional_outputs", [parcel])
        pins = []
        for name in inputs:
            pin = unreal.CustomInput()
            pin.set_editor_property("input_name", name)
            pins.append(pin)
        node.set_editor_property("inputs", pins)
        node.set_editor_property("code", code)
        for name, source in inputs.items():
            connect(source, "", node, name)
        return node

    position = precision_field.add_world_position_cm(create, world_mpc_obj, -1000, -360)
    xy = create(unreal.MaterialExpressionComponentMask, -780, -160)
    for channel in "rgba":
        xy.set_editor_property(channel, channel in "rg")
    connect(position, "", xy, "")
    corner = coord(0)
    launch = custom("Break and release", {
        "AbsXY": xy, "Corner": corner, "SiteUV": coord(1), "Inward": coord(2),
        "Clock": collection("WaterWeatherClock", 420),
        "Wind": collection("WaterSurfaceWind", 560),
        "Reduced": collection("BiomeReducedMotion", 700),
        "ShoreTex": texture("WaterShoreDistance", _shore_default_texture(tools), 840),
        "CovTex": texture("WaterCoverageValidity", _coverage_default_texture(tools), 1080),
        "Exposure": build_sea_exposure(mat, xy, unreal.load_asset(_shore_default_texture(tools)), -1020, 1300),
    }, """
float3 Shore = Texture2DSampleLevel(ShoreTex, ShoreTexSampler, SiteUV, 0).rgb;
float2 Coverage = Texture2DSampleLevel(CovTex, CovTexSampler, SiteUV, 0).rg;
float Gate = smoothstep(0.32, 0.42, Shore.b) * smoothstep(0.75, 0.95, Coverage.r * Coverage.g);
float3 FromCamera = GetTranslatedWorldPosition(Parameters) - ResolvedView.TranslatedWorldCameraOrigin;
return AcBreakerSpray(LWCAbsXY, SiteUV, Corner, Inward, Shore.g, Gate * (1.0 - saturate(Reduced)),
    Exposure.r, Clock, Wind.xy, FromCamera, Parcel);
""", output.CMOT_FLOAT3, -470, 250, extra="Parcel")
    parcel = create(unreal.MaterialExpressionVertexInterpolator, -230, 0)
    connect(launch, "Parcel", parcel, "")
    opacity = custom("Spray and mist", {"Corner": corner, "Parcel": parcel},
                     "return AcSprayOpacity(Corner, Parcel);", output.CMOT_FLOAT1, 0, 30)
    soft = create(unreal.MaterialExpressionDepthFade, 230, 30)
    soft.set_editor_property("fade_distance_default", 9.0)
    connect(opacity, "", soft, "Opacity")
    tint = create(unreal.MaterialExpressionConstant3Vector, 0, -220)
    tint.set_editor_property("constant", unreal.LinearColor(0.90, 0.96, 1.0, 1.0))
    for node, prop in ((launch, MP.MP_WORLD_POSITION_OFFSET), (soft, MP.MP_OPACITY),
                       (tint, MP.MP_BASE_COLOR)):
        if not MEL.connect_material_property(node, "", prop):
            raise RuntimeError(f"Cannot connect spray material property {prop}")
    MEL.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(obj)
    return obj


def build_water_underwater_material(tools, mat_path=f"{RUNTIME_CONTENT_ROOT}/Water",
                                    mat_name="M_AcWaterUnderwater"):
    """Build the ADR 0031 P4A underwater post-process material (section 8).

    A bounded MD_PostProcess material the Water domain drives as a weighted blendable on a
    Water-owned unbound PostProcessVolume. It tints the scene toward a body-class water colour by
    depth-driven absorption, adds a mild desaturation, and a slow caustic-like luminance ripple
    (capped by WaterUnderwaterReduced). It changes fog/colour/caustic presentation only and never
    moves the camera, alters input, or drives gameplay/HUD/audio state. The blend weight (0..1) is
    the volume's per-blendable weight, set each frame by the domain; WaterUnderwaterDepth scales
    absorption within that.
    """
    obj = f"{mat_path}/{mat_name}.{mat_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(obj):
        unreal.EditorAssetLibrary.delete_asset(obj)
    mat = tools.create_asset(mat_name, mat_path, unreal.Material, unreal.MaterialFactoryNew())
    MEL = unreal.MaterialEditingLibrary
    MP = unreal.MaterialProperty
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)

    def _scalar(name, default, y):
        node = _expr(mat, unreal.MaterialExpressionScalarParameter, -420, y)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("default_value", default)
        return node

    depth = _scalar("WaterUnderwaterDepth", 0.0, -120)
    quality = _scalar("WaterUnderwaterQuality", 2.0, -60)
    reduced = _scalar("WaterUnderwaterReduced", 0.0, 0)

    scene = _expr(mat, unreal.MaterialExpressionSceneTexture, -420, 120)
    scene.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)

    tint = _expr(mat, unreal.MaterialExpressionCustom, 40, 0)
    tint.set_editor_property("description", "ADR 0031 P4A underwater absorption tint")
    tint.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    tint_inputs = []
    for input_name in ("Scene", "Depth", "Quality", "Reduced", "Time"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", input_name)
        tint_inputs.append(ci)
    tint.set_editor_property("inputs", tint_inputs)
    tint.set_editor_property("code",
        "float3 water = Quality >= 2.5 ? float3(0.02,0.11,0.16) : float3(0.05,0.16,0.20);\n"
        "float absorb = saturate(Depth);\n"
        "float3 col = lerp(Scene, water, absorb * 0.85);\n"
        "float lum = dot(col, float3(0.299,0.587,0.114));\n"
        "col = lerp(col, lum.xxx, absorb * 0.35);\n"
        "float caustic = sin(Time * lerp(1.2, 0.35, saturate(Reduced))) * 0.5 + 0.5;\n"
        "col *= 1.0 + caustic * absorb * lerp(0.06, 0.0, saturate(Reduced));\n"
        "return col;")
    MEL.connect_material_expressions(scene, "", tint, "Scene")
    MEL.connect_material_expressions(depth, "", tint, "Depth")
    MEL.connect_material_expressions(quality, "", tint, "Quality")
    MEL.connect_material_expressions(reduced, "", tint, "Reduced")
    time_node = _expr(mat, unreal.MaterialExpressionTime, -420, 200)
    MEL.connect_material_expressions(time_node, "", tint, "Time")
    MEL.connect_material_property(tint, "", MP.MP_EMISSIVE_COLOR)

    MEL.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(obj)
    unreal.log(f"[import_assets] built underwater post-process -> {obj}")
    return obj

def build_water_underwater_reviewed_bodies(tools, mat_path=f"{RUNTIME_CONTENT_ROOT}/Water",
                                           asset_name="DA_AcWaterUnderwaterReviewedBodies"):
    """Author the ADR 0031 underwater reviewed-body allowlist data asset (fail-closed).

    The underwater pass enables only over bodies listed here (reviewed bridge/building-free,
    section 8). ADR 0031 P5B's live per-body art review seeds the Ocean/Lake/Pond reference bodies
    (WATER_UNDERWATER_REVIEWED_BODIES); River/Wetland are class-disabled and never listed. An
    absent asset or an unexposed class keeps the allowlist empty (the pass never enables).
    """
    obj = f"{mat_path}/{asset_name}.{asset_name}"
    # Delete any prior generation FIRST, before the class guard, so the allowlist is never left in
    # a stale populated state: if the reflected class is unavailable in a later build we must end
    # with the asset ABSENT (fail-closed -> pass never enables), not with an old list on disk.
    if unreal.EditorAssetLibrary.does_asset_exist(obj):
        if not unreal.EditorAssetLibrary.delete_asset(obj):
            raise RuntimeError(
                f"[import_assets] could not delete stale underwater allowlist {obj}; "
                "refusing to leave a possibly stale list on disk")
    reviewed_class = getattr(unreal, "AcWaterUnderwaterReviewed", None)
    row_class = getattr(unreal, "AcWaterUnderwaterReviewedBody", None)
    if reviewed_class is None or row_class is None:
        # Fail-closed: the asset is now absent, so the underwater pass never enables.
        unreal.log_warning(
            "[import_assets] AcWaterUnderwaterReviewed not exposed; underwater allowlist left absent")
        return None
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", reviewed_class)
    asset = tools.create_asset(asset_name, mat_path, reviewed_class, factory)
    if asset is None:
        asset = unreal.load_asset(obj)
    reviewed = []
    for body_id_hex, label in WATER_UNDERWATER_REVIEWED_BODIES:
        row = row_class()
        row.set_editor_property("body_id_hex", body_id_hex)
        row.set_editor_property("reviewer", "ADR 0031 P5B live per-body art review")
        row.set_editor_property(
            "reason",
            f"{label}: clear of overhead structures at the reviewed vantage; "
            "runtime overlap+ray gate is the per-frame backstop")
        row.set_editor_property("revision", "p5b-v1")
        reviewed.append(row)
    asset.set_editor_property("reviewed_bodies", reviewed)
    if not unreal.EditorAssetLibrary.save_asset(obj):
        raise RuntimeError(f"[import_assets] failed to save underwater allowlist {obj}")
    # Reload and validate the persisted rows so a silent empty/partial save fails the build rather
    # than shipping a wrong allowlist.
    saved = unreal.load_asset(obj)
    saved_rows = saved.get_editor_property("reviewed_bodies") if saved is not None else None
    saved_ids = {r.get_editor_property("body_id_hex") for r in saved_rows} if saved_rows else set()
    expected_ids = {body_id_hex for body_id_hex, _ in WATER_UNDERWATER_REVIEWED_BODIES}
    if saved_ids != expected_ids:
        raise RuntimeError(
            f"[import_assets] underwater allowlist persisted {sorted(saved_ids)}, "
            f"expected {sorted(expected_ids)}")
    unreal.log(
        f"[import_assets] authored underwater reviewed-body allowlist "
        f"({len(reviewed)} bodies) -> {obj}")
    return obj
