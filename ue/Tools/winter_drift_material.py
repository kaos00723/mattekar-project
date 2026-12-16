"""Build the ground drift master with PIE stopped. The patch stores depth in UV1.x in cm."""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from material_graph_edit import batch, clear_expressions, quiet, require_no_play_session  # noqa: E402
from material_weather_intent import exempt  # noqa: E402
import precision_field  # noqa: E402
from import_assets_materials import _coverage_default_texture  # noqa: E402
from snow_glint_graph import SNOW_SHADING_INCLUDE, apply_glints  # noqa: E402
from spell_scour_material import MF_OBJ as SPELL_SCOUR_MF, build_spell_scour_mf  # noqa: E402
from terrain_splat_season import SEASON_THAW_INCLUDE, WORLD_MPC, TRACKS_HLSL  # noqa: E402

ROOT = '/Game/Mattekar/RuntimeContent/Seasons'
NAME = 'M_WinterDrift'

# G is the journaled contact strength. Let the existing snow simulation decay it.
# A zero transform means there is no window. Sample explicitly at mip 0 in WPO.
COMPACTION = """
float2 UV = AbsXY * WindowScale.xy + WindowOffset.xy;
if (WindowScale.x > 0 && all(UV >= 0) && all(UV <= 1))
{
    return saturate(Texture2DSampleLevel(Window, WindowSampler, UV, 0).g);
}
return 0;
"""

# The same node runs at vertices for height and at pixels for the islands of
# exposed ground smaller than a 40 cm triangle. UV2.x is bare terrain height.
THAW = """
float SiteScale = AcSeasonSiteScale(-AbsXY.y * 0.01, GroundHeight.x);
return AcSeasonThawRetention(LWCAbsXY, SiteScale, PixelDepth) * (1.0 - smoothstep(0.28, 0.72, saturate(Scour)));
"""

PRESS = """
// Leave a thin packed layer where the loose bank reached over bare ground; spell scour flattens drifts down
// and piles a thin raised lip of displaced snow ahead of the outward-moving blast front.
float Scoured = saturate(Scour);
float RimLift = saturate(ScourRim) * Winter * Retention * 6.5;
float Remaining = Winter * Retention * (1.0 - Scoured);
float Drop = (1 - Remaining) * (Depth.x + 3) + Remaining * Compaction * max(Depth.x - 0.8, 0.0);
return float3(0, 0, RimLift - Drop);
"""

# Use the same grain and facets at the same world coordinates as the ground.
COLOUR = """
Roughness = AC_SNOW_ROUGHNESS;
float Near = 1.0 - saturate(PixelDepth / 6000.0);
float Grain = (AcWorldValueNoise2(LWCAbsXY, 21.0, 53.0) - 0.5) * Near +
    (AcWorldValueNoise2(LWCAbsXY, 640.0, 59.0) - 0.5) * 0.9;
float3 Snow = AcSnowAlbedo * (1.0 + 0.21 * Grain);
// Map palette swatches are brighter than the terrain splat diffuse at ground level.
float3 Underlay = Ground.rgb * 0.23;
float GroundLum = dot(Underlay, float3(0.2126, 0.7152, 0.0722));
Snow *= lerp(0.90, 1.04, saturate(GroundLum * 4.0));
// At the skirt, match the packed terrain. Only a full crest gets the loose snow tint.
Snow *= lerp(0.90, 1.0, smoothstep(0.0, 11.0, Depth.x));
Glint = AcSnowGlint(float3(AcWorldCell2(LWCAbsXY, AC_SNOW_GLINT_CELL_CM), 0.0), PixelDepth);
Glint.x *= Winter * saturate(Depth.y * 2.0 - 1.0);
Snow = AcSnowShadeAlbedo(Snow, NormalWS, 1.0, Parameters.CameraVector);
float RimBoost = saturate(ScourRim) * Winter;
Snow *= 1.0 + RimBoost * 0.20;
Roughness = lerp(Roughness, 0.28, RimBoost * 0.50);
float Cover = saturate(Winter) * (1.0 - saturate(Scour) * 0.85);
Snow = lerp(Snow, Underlay, 0.35 * saturate(1.0 - Depth.y));
float3 Color = lerp(Underlay, Snow, Cover);
""" + TRACKS_HLSL


def build():
    require_no_play_session('Building winter ground drifts')
    path = ROOT + '/' + NAME
    material = (unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path)
                else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
                    NAME, ROOT, unreal.Material, unreal.MaterialFactoryNew()))
    edit = unreal.MaterialEditingLibrary
    prop = unreal.MaterialProperty

    def make(cls, x=0, y=0, **fields):
        node = edit.create_material_expression(material, cls, x, y)
        for key, value in fields.items():
            quiet(node, key, value)
        return node

    def shader(channel, code, **inputs):
        outputs = unreal.CustomMaterialOutputType
        scalar = channel in (None, prop.MP_OPACITY_MASK)
        node = make(unreal.MaterialExpressionCustom, code=code,
                    output_type=outputs.CMOT_FLOAT1 if scalar else outputs.CMOT_FLOAT3)
        if channel == prop.MP_OPACITY_MASK:
            node.set_editor_property('include_file_paths', [SEASON_THAW_INCLUDE])
        if channel == prop.MP_BASE_COLOR:
            quiet(node, 'include_file_paths', [precision_field.INCLUDE, SNOW_SHADING_INCLUDE])
            glint = unreal.CustomOutput()
            glint.set_editor_property('output_name', 'Glint')
            glint.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
            roughness = unreal.CustomOutput()
            roughness.set_editor_property('output_name', 'Roughness')
            roughness.set_editor_property('output_type', outputs.CMOT_FLOAT1)
            node.set_editor_property('additional_outputs', [glint, roughness])
        pins = []
        for name in inputs:
            pin = unreal.CustomInput()
            quiet(pin, 'input_name', name)
            pins.append(pin)
        node.set_editor_property('inputs', pins)
        for name, source in inputs.items():
            if isinstance(source, tuple):
                src_node, src_pin = source
            else:
                src_node, src_pin = source, ''
            if not edit.connect_material_expressions(src_node, src_pin, node, name):
                raise RuntimeError('Cannot connect ' + name)
        if channel is not None and not edit.connect_material_property(node, '', channel):
            raise RuntimeError('Cannot connect ' + str(channel))
        return node

    with batch(material) as compiled:
        clear_expressions(material)
        material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
        # Let the terrain draw the partially thawed rim with its own straw blend.
        material.set_editor_property('opacity_mask_clip_value', 0.98)
        quiet(material, 'shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
        quiet(material, 'two_sided', False)
        winter = make(unreal.MaterialExpressionCollectionParameter)
        winter.set_editor_property('collection', unreal.load_asset(WORLD_MPC))
        winter.set_editor_property('parameter_name', 'SeasonWinter')
        absolute = precision_field.add_world_position_cm(make, WORLD_MPC, -900, 0)
        xy = make(unreal.MaterialExpressionComponentMask, r=True, g=True, b=False, a=False)
        edit.connect_material_expressions(absolute, '', xy, '')
        depth = make(unreal.MaterialExpressionTextureCoordinate, coordinate_index=1)
        view_depth = make(unreal.MaterialExpressionPixelDepth)
        scour_mf = unreal.load_asset(SPELL_SCOUR_MF)
        if scour_mf is None:
            build_spell_scour_mf()
            scour_mf = unreal.load_asset(SPELL_SCOUR_MF)
        if scour_mf is None:
            raise RuntimeError('Cannot load MF_AcSpellScour')
        scour = make(unreal.MaterialExpressionMaterialFunctionCall)
        if not scour.set_material_function(scour_mf):
            raise RuntimeError('Cannot bind MF_AcSpellScour')
        retention = shader(prop.MP_OPACITY_MASK, THAW, AbsXY=xy, PixelDepth=view_depth,
                           GroundHeight=make(unreal.MaterialExpressionTextureCoordinate, coordinate_index=2),
                           Scour=(scour, 'Scour'))
        window = make(unreal.MaterialExpressionTextureObjectParameter, parameter_name='SnowDepthBuffer',
                      texture=unreal.load_asset(_coverage_default_texture(unreal.AssetToolsHelpers.get_asset_tools())),
                      sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        contact = shader(None, COMPACTION, AbsXY=xy, Window=window,
                         WindowScale=make(unreal.MaterialExpressionVectorParameter, parameter_name='SnowBufferScale'),
                         WindowOffset=make(unreal.MaterialExpressionVectorParameter, parameter_name='SnowBufferOffset'))
        snow = shader(prop.MP_BASE_COLOR, COLOUR, AbsXY=xy, Winter=winter, PixelDepth=view_depth,
                      Ground=make(unreal.MaterialExpressionVertexColor), Depth=depth, Compaction=contact,
                      NormalWS=make(unreal.MaterialExpressionVertexNormalWS), Scour=(scour, 'Scour'),
                      ScourRim=(scour, 'Rim'))
        shader(prop.MP_WORLD_POSITION_OFFSET, PRESS, Depth=depth, Winter=winter, Retention=retention,
               Compaction=contact, Scour=(scour, 'Scour'), ScourRim=(scour, 'Rim'))
        if not edit.connect_material_property(snow, 'Roughness', prop.MP_ROUGHNESS):
            raise RuntimeError('Cannot connect snow roughness')
        # Match dry terrain specular (0.0) so drift edges never catch a glossy sky seam against
        # M_AcTerrainSplat under moonlight (#8380); apply_glints still lifts daytime sparkles.
        dry_specular = make(unreal.MaterialExpressionConstant, r=0.0)
        if not edit.connect_material_property(dry_specular, '', prop.MP_SPECULAR):
            raise RuntimeError('Cannot connect snow specular')
        apply_glints(material, snow)
        edit.layout_material_expressions(material)
        exempt(material, 'snow-shell')
    if compiled.errors:
        raise RuntimeError(str(compiled.errors))
    errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(material)
    if errors:
        raise RuntimeError(str(errors))
    if not unreal.EditorAssetLibrary.save_loaded_asset(material, False):
        raise RuntimeError('Cannot save ' + path)
    print('WINTER_DRIFT_SAVED', path)


if __name__ == '__main__':
    build()
