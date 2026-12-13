"""Build the single Ultra Winter track projection with PIE stopped."""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from material_graph_edit import batch, clear_expressions, quiet, require_no_play_session  # noqa: E402
from import_assets_materials import _coverage_default_texture  # noqa: E402
from terrain_splat_season import SEASON_THAW_INCLUDE, WORLD_MPC  # noqa: E402
import precision_field  # noqa: E402

ROOT = '/Game/Mattekar/RuntimeContent/Seasons'
NAME = 'M_WinterFootprints'

# One point-filtered grid, two texels per cell. The local offset keeps a half
# precise even far from the world origin. Evaluate the sole in cm per pixel.
PRINT = """
Strength = 0;
float3 P = AbsoluteCm - Anchor.xyz;
float2 UV = P.xy * Scale + 0.5;
if (any(UV < 0) || any(UV >= 1)) return 0;
UV.x *= 0.5;
float4 Stamp = Texture2DSampleLevel(Grid, GridSampler, UV, 0);
[branch] if (Stamp.w <= 0 || abs(P.z - Stamp.z - 5) > 20) return 0;
float4 Axis = Texture2DSampleLevel(Grid, GridSampler, UV + float2(0.5,0), 0);
float2 Delta = P.xy - Stamp.xy;
if (dot(Delta, Delta) > 21 * 21) return 0;
// Use the world-space heel, never the moving tile coordinate, as the seed.
float2 Seed = frac((Anchor.xy + Stamp.xy) / 1024.0);
float Variation = frac(dot(Seed, float2(77.32, 95.56)));
float Twist = (Variation - 0.5) * 0.20 + Axis.z * 0.05;
Axis.xy = normalize(Axis.xy + Twist * float2(-Axis.y, Axis.x));
float2 Q = float2(dot(Delta, float2(-Axis.y, Axis.x)), dot(Delta, Axis.xy));
Q.x *= Axis.z;
// A soft 29 cm impression, pinched on the instep, with a round heel.
float Instep = 1 - smoothstep(0, 7, abs(Q.y + 3));
float Width = 5.6 + 1.1 * smoothstep(-7,5,Q.y) - 1.35 * Instep;
float Sole = Axis.w > 0 ? length(Q * float2(1, 0.82)) - 6 :
    (length(float2((Q.x - 0.8 * Instep) / Width, Q.y / 14.5)) - 1) * Width;
// A few loose grains break the edge, fixed to the snow through camera motion.
Sole += 0.42 * sin(2.2 * Q.x + Variation * 32) * sin(1.6 * Q.y) + 0.36 * (Variation - 0.5);
if (Sole > 3) return 0;
float Site = AcSeasonSiteScale(-AbsoluteCm.y * 0.01, (Anchor.z + Stamp.z) * 0.01);
float Snow = AcSeasonThawRetention(WSPromote(AbsoluteCm.xy), Site, ViewDepth);
// Relight the inner wall and narrow rolled lip in opposite directions.
float2 Sun = View.AtmosphereLightDirection[0].xy;
float2 Rim = Delta - Axis.xy * clamp(Q.y, -8, 8);
float Facing = dot(Sun, Rim) * rsqrt(max(0.05, dot(Sun,Sun)) * max(1, dot(Rim,Rim)));
float Light = saturate(0.5 + 0.5 * Facing);
float Floor = 1 - smoothstep(-1.0, 1.0, Sole);
float Wall = smoothstep(-3.5, -0.5, Sole);
float Lip = smoothstep(-0.4, 1.0, Sole) * (1 - smoothstep(1.0, 3, Sole));
float3 PackedSnow = float3(0.060,0.073,0.102) * lerp(1.0, lerp(1.8,0.13,Light), Wall);
Strength = saturate((0.91 + 0.10 * Variation) * Floor + (0.19 + 0.63 * Light) * Lip) * Stamp.w * Winter * Snow;
return lerp(float3(0.92,0.96,1.0), PackedSnow, Floor);
"""


def build():
    require_no_play_session('Building winter footprints')
    path = ROOT + '/' + NAME
    material = (unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path)
                else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
                    NAME, ROOT, unreal.Material, unreal.MaterialFactoryNew()))
    edit = unreal.MaterialEditingLibrary

    def make(cls, x=0, y=0, **fields):
        node = edit.create_material_expression(material, cls, x, y)
        for key, value in fields.items():
            quiet(node, key, value)
        return node

    with batch(material) as compiled:
        clear_expressions(material)
        material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        material.set_editor_property('material_domain', unreal.MaterialDomain.MD_DEFERRED_DECAL)
        winter = make(unreal.MaterialExpressionCollectionParameter)
        winter.set_editor_property('collection', unreal.load_asset(WORLD_MPC))
        winter.set_editor_property('parameter_name', 'SeasonWinter')
        inputs = dict(
            AbsoluteCm=precision_field.add_world_position_cm(make, WORLD_MPC, -900, 0),
            ViewDepth=make(unreal.MaterialExpressionPixelDepth),
            Grid=make(unreal.MaterialExpressionTextureObjectParameter, parameter_name='PrintGrid',
                      texture=unreal.load_asset(_coverage_default_texture(unreal.AssetToolsHelpers.get_asset_tools())),
                      sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR),
            Anchor=make(unreal.MaterialExpressionVectorParameter, parameter_name='PrintAnchor'),
            Scale=make(unreal.MaterialExpressionScalarParameter, parameter_name='PrintScale'),
            Winter=winter)
        node = make(unreal.MaterialExpressionCustom, code=PRINT,
                    output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        node.set_editor_property('include_file_paths', [SEASON_THAW_INCLUDE])
        strength = unreal.CustomOutput()
        strength.set_editor_property('output_name', 'Strength')
        strength.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        node.set_editor_property('additional_outputs', [strength])
        pins = []
        for name in inputs:
            pin = unreal.CustomInput()
            quiet(pin, 'input_name', name)
            pins.append(pin)
        node.set_editor_property('inputs', pins)
        for name, source in inputs.items():
            if not edit.connect_material_expressions(source, '', node, name):
                raise RuntimeError('Cannot connect ' + name)
        for output, channel in [('', unreal.MaterialProperty.MP_BASE_COLOR),
                                ('Strength', unreal.MaterialProperty.MP_OPACITY)]:
            if not edit.connect_material_property(node, output, channel):
                raise RuntimeError('Cannot connect ' + str(channel))
        edit.layout_material_expressions(material)
    if compiled.errors:
        raise RuntimeError(str(compiled.errors))
    errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(material)
    if errors:
        raise RuntimeError(str(errors))
    if not unreal.EditorAssetLibrary.save_loaded_asset(material, False):
        raise RuntimeError('Cannot save ' + path)
    print('WINTER_FOOTPRINTS_SAVED', path)


if __name__ == '__main__':
    build()
