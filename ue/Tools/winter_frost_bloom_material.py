"""Build the Winter frost bloom a frost strike leaves on the snow (#8207) with PIE stopped.

One small deferred decal per bloom (UAcSpellGroundDomain). FrostCenter is the bloom's
centre in absolute cm with its radius in w, FrostAge its life from 0 to 1, FrostCover
the snow cover it fell on. The bloom flashes outward as glazed crystalline frost, holds
briefly, then sublimates inward and fades back into the snow.
"""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from material_graph_edit import batch, clear_expressions, quiet, require_no_play_session  # noqa: E402
from terrain_splat_season import SEASON_THAW_INCLUDE, WORLD_MPC  # noqa: E402
import precision_field  # noqa: E402

ROOT = '/Game/Mattekar/RuntimeContent/Seasons'
NAME = 'M_WinterFrostBloom'

FROST = """
Strength = 0;
Roughness = 0.25;
Specular = 0.7;
float3 P = AbsoluteCm - Center.xyz;
float D = length(P.xy);
if (D > Center.w * 1.35) return 0;
// Only the ground the strike fell on, up a slope of about 40 degrees: not a wall, a step or a creature in it.
if (abs(P.z) > 30 + D * 0.85) return 0;
// Organic crystalline frost edge fixed to the ground, broken by world grain so no two blooms look stamped.
float Seed = frac(dot(frac(Center.xy / 997.0), float2(53.7, 37.1)));
float Angle = atan2(P.y, P.x);
float Grain = AcSeasonFineGrain(WSPromote(AbsoluteCm.xy));
float Lobes = 0.13 * sin(Angle * 5 + Seed * 37) + 0.10 * cos(Angle * 7 - Seed * 29)
            + 0.08 * sin(Angle * 13 + Seed * 19) + 0.05 * cos(Angle * 23 - Seed * 11) + 0.14 * Grain;
float Edge = Center.w * (1.0 + Lobes);
float X = D / max(Edge, 1.0);
// Flash-freeze outward quickly on impact, hold briefly, then sublimate inward back into the snow.
float Bloom = smoothstep(0.0, 0.015, Age);
float Reach = lerp(1.0, 0.45, smoothstep(0.35, 1.0, Age)) * lerp(0.35, 1.0, Bloom);
float Fade = (1.0 - smoothstep(0.45, 1.0, Age)) * smoothstep(0.0, 0.004, Age);
// Glazed ice core with irregular frost fractures and a crisp hoarfrost fringe.
float RidgeA = pow(saturate(0.5 + 0.5 * cos(Angle * 5 + Seed * 37 + 1.8 * X + 1.4 * Grain)), 3.0);
float RidgeB = pow(saturate(0.5 + 0.5 * sin(Angle * 11 - Seed * 23 - 2.4 * X - 1.2 * Grain)), 4.0);
float Veins = saturate(RidgeA * 0.65 + RidgeB * 0.55) * smoothstep(0.06, 0.40, X)
            * (1.0 - smoothstep(Reach * 0.72, Reach * 1.04, X));
float Core = 1.0 - smoothstep(Reach * 0.22, Reach * 0.62, X);
float Glaze = 1.0 - smoothstep(Reach * 0.58, Reach * 1.02, X);
float Rim = smoothstep(Reach * 0.46, Reach * 0.80, X) * (1.0 - smoothstep(Reach * 0.80, Reach * 1.05, X));
float Site = AcSeasonSiteScale(-AbsoluteCm.y * 0.01, Center.z * 0.01);
float Snow = AcSeasonThawRetention(WSPromote(AbsoluteCm.xy), Site, ViewDepth);
// Bright sun on snow clips near white, so glazed glacier-blue ice with pale frost veins reads cleanly against it.
float3 Color = lerp(float3(0.30, 0.52, 0.74), float3(0.13, 0.31, 0.52), Core);
Color = lerp(Color, float3(0.74, 0.89, 0.99), saturate(Veins * 0.78 + Rim * 0.35 + max(0.0, Grain) * 0.25));
Roughness = lerp(0.24, 0.08, saturate(Core + Veins * 0.5));
Specular = lerp(0.65, 0.95, saturate(Core + Veins * 0.5));
Strength = saturate(Glaze * (0.72 + 0.28 * saturate(Core + Veins))) * Fade * saturate(Cover) * Winter * Snow;
return Color;
"""


def build():
    require_no_play_session('Building the winter frost bloom')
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
            Center=make(unreal.MaterialExpressionVectorParameter, parameter_name='FrostCenter'),
            Age=make(unreal.MaterialExpressionScalarParameter, parameter_name='FrostAge'),
            Cover=make(unreal.MaterialExpressionScalarParameter, parameter_name='FrostCover', default_value=1.0),
            Winter=winter)
        node = make(unreal.MaterialExpressionCustom, code=FROST,
                    output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        node.set_editor_property('include_file_paths', [SEASON_THAW_INCLUDE])
        extra = []
        for name in ('Strength', 'Roughness', 'Specular'):
            output = unreal.CustomOutput()
            output.set_editor_property('output_name', name)
            output.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
            extra.append(output)
        node.set_editor_property('additional_outputs', extra)
        pins = []
        for name in inputs:
            pin = unreal.CustomInput()
            quiet(pin, 'input_name', name)
            pins.append(pin)
        node.set_editor_property('inputs', pins)
        # The vector parameter's RGBA output carries the radius in alpha.
        for name, source in inputs.items():
            if not edit.connect_material_expressions(source, 'RGBA' if name == 'Center' else '', node, name):
                raise RuntimeError('Cannot connect ' + name)
        for output, channel in [('', unreal.MaterialProperty.MP_BASE_COLOR),
                                ('Strength', unreal.MaterialProperty.MP_OPACITY),
                                ('Roughness', unreal.MaterialProperty.MP_ROUGHNESS),
                                ('Specular', unreal.MaterialProperty.MP_SPECULAR)]:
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
    print('WINTER_FROST_BLOOM_SAVED', path)


if __name__ == '__main__':
    build()
