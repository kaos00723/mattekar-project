"""Build the Winter melt ring a fire strike leaves in the snow (#8207) with PIE stopped.

One small deferred decal per ring (UAcSpellGroundDomain). MeltCenter is the ring's
centre in absolute cm with its radius in w, MeltAge its life from 0 to 1, MeltCover
the snow cover it fell on. The ring holds, then refreezes inward and fades.
"""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from material_graph_edit import batch, clear_expressions, quiet, require_no_play_session  # noqa: E402
from terrain_splat_season import SEASON_THAW_INCLUDE, WORLD_MPC  # noqa: E402
import precision_field  # noqa: E402

ROOT = '/Game/Mattekar/RuntimeContent/Seasons'
NAME = 'M_WinterMeltRing'

MELT = """
Strength = 0;
Roughness = 0.6;
float3 P = AbsoluteCm - Center.xyz;
float D = length(P.xy);
if (D > Center.w * 1.3) return 0;
// Only the ground the strike fell on, up a slope of about 40 degrees: not a wall, a step or a creature in it.
if (abs(P.z) > 30 + D * 0.85) return 0;
// A ragged edge fixed to the ground, different for every ring.
float Seed = frac(dot(frac(Center.xy / 997.0), float2(41.3, 57.9)));
float Angle = atan2(P.y, P.x);
float Edge = Center.w * (1 + 0.10 * sin(Angle * 5 + Seed * 31) + 0.06 * sin(Angle * 11 + Seed * 17));
float X = D / Edge;
// Refreezing draws the melt inward and then lets the snow close over it.
float Reach = lerp(1.0, 0.55, smoothstep(0.2, 1.0, Age));
float Fade = 1 - smoothstep(0.5, 1.0, Age);
// A core melted through to wet ground, inside a band of grey slush.
float Core = 1 - smoothstep(Reach * 0.35, Reach * 0.62, X);
float Damp = 1 - smoothstep(Reach * 0.78, Reach * 1.02, X);
// A soot film where the fire burst, gone within the first moments.
float Soot = (1 - smoothstep(0.0, 0.45, X)) * (1 - smoothstep(0.02, 0.15, Age));
float Site = AcSeasonSiteScale(-AbsoluteCm.y * 0.01, Center.z * 0.01);
float Snow = AcSeasonThawRetention(WSPromote(AbsoluteCm.xy), Site, ViewDepth);
// Bright sun on snow clips near white, so the wet band reads only well below it.
float3 Color = lerp(float3(0.36, 0.40, 0.46), float3(0.075, 0.062, 0.050), Core);
Color = lerp(Color, float3(0.03, 0.027, 0.025), Soot * 0.8);
Roughness = lerp(0.38, 0.22, Core);
Strength = saturate(Damp * (0.80 + 0.20 * Core)) * Fade * saturate(Cover) * Winter * Snow;
return Color;
"""


def build():
    require_no_play_session('Building the winter melt ring')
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
            Center=make(unreal.MaterialExpressionVectorParameter, parameter_name='MeltCenter'),
            Age=make(unreal.MaterialExpressionScalarParameter, parameter_name='MeltAge'),
            Cover=make(unreal.MaterialExpressionScalarParameter, parameter_name='MeltCover', default_value=1.0),
            Winter=winter)
        node = make(unreal.MaterialExpressionCustom, code=MELT,
                    output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        node.set_editor_property('include_file_paths', [SEASON_THAW_INCLUDE])
        extra = []
        for name in ('Strength', 'Roughness'):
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
                                ('Roughness', unreal.MaterialProperty.MP_ROUGHNESS)]:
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
    print('WINTER_MELT_RING_SAVED', path)


if __name__ == '__main__':
    build()
