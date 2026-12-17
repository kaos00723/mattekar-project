"""Generate the leaf and forest floor material for the seasonal drift window outside PIE."""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from material_graph_edit import batch, clear_expressions, quiet, require_no_play_session
from spell_scour_material import MF_OBJ as SPELL_SCOUR_MF, build_spell_scour_mf
from surface_weather_graph import compose_wet_only

RUNTIME = '/Game/Mattekar/RuntimeContent'
FOLDER = RUNTIME + '/Seasons'
NAME = 'M_AutumnLeaves'

# UV1.x bands match AcAutumnLeafMesh. Vertex alpha (Pigment.a) is 1.0 on ground litter/beds,
# 0.0 on airborne blown leaves (immune to ground scour), and 0.12..0.96 on floating river-bend snags
# (carrying their per-card scour reveal gate without rebuilding UV1 each frame).
# The small details share the leaf pass and fade early, before the fine stems break up in the distance.
# Loose leaves fade by 32 m; the compressed beds last to 80 m (#8636).
MASK = """
float GroundScour = PigmentA < 0.02 ? 0.0 : saturate(Scour);
float RevealGate = (PigmentA >= 0.02 && PigmentA < 0.98) ? PigmentA : Shape.y;
float Show = Autumn * (1.0 - smoothstep(1850.0, 3200.0, Depth));
// UV1 band 8 is solid orchard fruit. Stagger the harvest with the
// seasonal ease, independently of leaf scour and the twig silhouettes.
if (Shape.x > 7.5) return step(Shape.y, Autumn * (1.0 - smoothstep(3500.0, 4700.0, Depth)));
float X = UV.x * 2.0 - 1.0;
[branch] if (Shape.x > 3.5)
{
    float TwigClear = Shape.x > 5.5 ? GroundScour * 0.45 : 0.0;
    float Visible = step(Shape.y, Autumn * (1.0 - smoothstep(1250.0, 2250.0, Depth)) * (1.0 - TwigClear));
    float Y = UV.y;
    float S = frac(Shape.x);
    [branch] if (Shape.x > 5.5)
    {
        // Weathered twig with a crooked tip and two tapered forks.
        float Side = S < 0.5 ? -1.0 : 1.0;
        float Bend = Side * (0.11 * sin(7.0 * Y + 3.0 * S) + 0.27 * Y * Y);
        float Trunk = 0.096 - 0.067 * Y - abs(X - Bend);
        float Fork = saturate((Y - 0.38 - 0.13 * S) * 2.8);
        float Spur = saturate((Y - 0.21) * 4.1);
        float Branch = (1.0 - Fork) * 0.078 - abs(X - Bend + Side * Fork * 0.70);
        float Stub = (1.0 - Spur) * 0.065 - abs(X - Bend - Side * Spur * 0.62);
        return Visible * step(0.0001, max(Trunk, max(Branch, Stub)));
    }
    // A shorter pair of splayed blades below three bowed grain heads.
    float Blade = abs(X - (S - 0.5) * Y * 0.31) - (0.09 + Y * (0.55 + S * 0.25 + Y));
    float Mask = step(abs(Blade), 0.075 - Y * 0.122);
    [unroll] for (int I = -1; I <= 1; ++I)
    {
        float T = Y * (1.01 + abs(I) * (0.16 + 0.20 * S) + I * (S - 0.5) * 0.28);
        float Stem = I * (0.04 + T * (0.16 + 0.28 * S + 0.25 * T)) + (S - 0.5) * T * T * 0.51;
        float Head = saturate((T - 0.62) * 3.1);
        float Grain = Head * 5.0;
        float Width = 0.048 - T * 0.036 + (0.049 + 0.060 * abs(sin(Grain * 3.14159))) * (4.0 * Head * (1.0 - Head));
        Mask = max(Mask, step(abs(X - Stem), Width) * step(T, 1.0));
    }
    return Visible * Mask;
}
[branch] if (Shape.x > 1.5)
{
    float2 P = UV * 2.0 - 1.0;
    float2 Rough = sin(P.xy * 17.0 + Shape.x * 27.0) * cos(P.yx * 11.0);
    float2 Bits = sin(P.xy * 51.0 + Rough.yx * 2.3) * cos(P.yx * 39.0);
    float Ragged = dot(Rough, float2(0.33, 0.29)) + dot(Bits, float2(0.25, 0.24));
    // A crown's compressed bed reads from play distance (#8636): it outlasts the loose leaves and fades from
    // 55 to 80 m, card by card on the staggered gate. AcSeasonDrifts keeps beds-only cells out to that range.
    float BedShow = Autumn * (1.0 - smoothstep(5500.0, 8000.0, Depth)) * (1.0 - GroundScour * 0.92);
    float BedRadius = min(0.97, 0.42 + Ragged) * (1.0 - GroundScour * 0.96);
    return step(Shape.y, BedShow) * step(dot(P, P), BedRadius);
}
// Loose ground leaves gather in broken piles outside the blast. Keep river snags
// and airborne cards on their own reveal gates.
float Deposit = PigmentA >= 0.98 ? saturate(ScourRim) * Autumn : 0.0;
float T = saturate((UV.y - 0.115) * 1.13);
float Blade = 4.0 * T * (1.0 - T);
float Edge = sqrt(Blade) * (1.0 - 0.6 * T * T);
float Lobes = 0.77 + 0.22 * cos(19.0 * T + X * Shape.x) + 0.035 * sin(79.0 * T);
Edge *= lerp(0.88, Lobes, Shape.x);
float Stem = 0.034 * (1.0 - step(0.23, UV.y));
return step(RevealGate, Show * (1.0 - GroundScour * 0.98 + 0.6 * Deposit))
    * step(abs(X), max(Stem, Edge) * (1.0 + 0.45 * Deposit));
"""

COLOUR = """
if (Shape.x > 7.5) return Pigment.rgb;
[branch] if (Shape.x > 3.5)
{
    [branch] if (Shape.x > 5.5)
    {
        float Bark = 0.64 + 0.29 * UV.x + 0.16 * sin(67.0 * UV.y + 12.0 * UV.x);
        return Pigment.rgb * Bark;
    }
    float3 Base = Pigment.rgb * float3(0.24, 0.34, 0.20);
    return lerp(Base, Pigment.rgb, smoothstep(0.08, 0.80, UV.y));
}
[branch] if (Shape.x > 1.5)
{
    // Two overlapping layers of small curled leaves on dark brown humus.
    // Vary the fold direction and value within each clump.
    float Light = dot(Pigment.rgb, float3(0.21, 0.72, 0.07));
    float3 Dry = lerp(Pigment.rgb, Light.xxx, 0.36) * 0.52;
    float3 Litter = Dry * 0.52;
    float2 Grid = UV * float2(3.7, 5.3) + Shape.x * 12.7;
    [unroll] for (int Layer = 0; Layer < 2; ++Layer)
    {
        float2 Tile = floor(Grid);
        float3 N = frac(Tile.xyx * float3(0.1031, 0.1030, 0.0973));
        N += dot(N, N.yzx + 33.33);
        N = frac((N.xxy + N.yzz) * N.zyx);
        float2 P = frac(Grid) - 0.5;
        float2 Axis = normalize(N.xy - float2(0.501, 0.503));
        float Along = dot(P, Axis) * 2.05;
        float Fold = dot(P, float2(Axis.y, -Axis.x)) * (3.2 + N.z) + 0.23 * Along * Along;
        float Across = abs(Fold);
        float Rim = (1.0 - pow(abs(Along), 1.55)) * (0.87 - Along * 0.24);
        Rim *= 1.0 + 0.19 * cos(Along * 11.0 + N.x * 6.0) + 0.06 * sin(Along * 35.0);
        float Leaf = smoothstep(-0.05, 0.07, Rim - Across);
        float Rib = 1.0 - smoothstep(0.02, 0.11, Across);
        float Furrow = abs(frac(Along * 4.0 - Across) - 0.5);
        float Veins = 1.0 - smoothstep(0.0, 0.11, Furrow);
        float Value = 0.56 + N.z * 1.4 + Fold * 0.40 + Rib * 0.75 + Veins * 0.18;
        float3 Tint = Dry * float3(0.78 + 0.48 * N.y, 0.72 + 0.74 * N.x, 1.0) * Value;
        Litter = lerp(Litter, Tint, Leaf);
        Grid = float2(Grid.y, -Grid.x) * 1.24 + float2(0.36, 0.58);
    }
    float Grain = frac(52.982 * frac(dot(UV * 127.0, float2(0.06711, 0.00584))));
    return Litter * (0.71 + 0.58 * Grain);
}
float X = abs(2.0 * UV.x - 1.0);
float Rib = 1.0 - smoothstep(0.012, 0.043, X);
float Vein = abs(frac(6.0 * UV.y - X * 0.95) - 0.5);
float Detail = Rib + 0.32 * (1.0 - smoothstep(0.0, 0.065, Vein));
float3 Flesh = Pigment.rgb * (0.69 + 0.25 * UV.y + 0.24 * X);
return lerp(Flesh, float3(0.68, 0.38, 0.14), Detail * 0.26);
"""


def build():
    require_no_play_session('Building autumn leaves')
    path = FOLDER + '/' + NAME
    material = (unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path)
                else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
                    NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew()))
    edit = unreal.MaterialEditingLibrary

    def make(cls, **fields):
        node = edit.create_material_expression(material, cls)
        for key, value in fields.items():
            quiet(node, key, value)
        return node

    def shader(code, output, **inputs):
        node = make(unreal.MaterialExpressionCustom, code=code, output_type=output)
        pins = []
        for name in inputs:
            pin = unreal.CustomInput()
            quiet(pin, 'input_name', name)
            pins.append(pin)
        node.set_editor_property('inputs', pins)
        for name, source in inputs.items():
            pin = {'PigmentA': 'A', 'Scour': 'Scour', 'ScourRim': 'Rim'}.get(name, '')
            if not edit.connect_material_expressions(source, pin, node, name):
                raise RuntimeError('Cannot connect ' + name)
        return node

    with batch(material) as compiled:
        clear_expressions(material)
        material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
        quiet(material, 'shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
        quiet(material, 'two_sided', True)
        season = make(unreal.MaterialExpressionCollectionParameter)
        season.set_editor_property('collection', unreal.load_asset(RUNTIME + '/MPC_AcWorld'))
        season.set_editor_property('parameter_name', 'SeasonAutumn')
        uv = make(unreal.MaterialExpressionTextureCoordinate)
        shape = make(unreal.MaterialExpressionTextureCoordinate, coordinate_index=1)
        scour_mf = unreal.load_asset(SPELL_SCOUR_MF)
        if scour_mf is None:
            build_spell_scour_mf()
            scour_mf = unreal.load_asset(SPELL_SCOUR_MF)
        if scour_mf is None:
            raise RuntimeError('Cannot load MF_AcSpellScour')
        scour = make(unreal.MaterialExpressionMaterialFunctionCall)
        if not scour.set_material_function(scour_mf):
            raise RuntimeError('Cannot bind MF_AcSpellScour')
        pigment = make(unreal.MaterialExpressionVertexColor)
        outputs = unreal.CustomMaterialOutputType
        mask = shader(MASK, outputs.CMOT_FLOAT1, UV=uv, Shape=shape, Autumn=season,
                      Depth=make(unreal.MaterialExpressionPixelDepth), Scour=scour, ScourRim=scour, PigmentA=pigment)
        if not edit.connect_material_property(mask, '', unreal.MaterialProperty.MP_OPACITY_MASK):
            raise RuntimeError('Cannot connect leaf silhouette')
        lift = shader('return float3(0, 0, Shape.x < 1.5 && PigmentA >= 0.98 ? '
                      'ScourRim * (3.0 + 8.0 * Shape.y + 4.0 * UV.y) : 0.0);',
                      outputs.CMOT_FLOAT3, Shape=shape, UV=uv, PigmentA=pigment, ScourRim=scour)
        if not edit.connect_material_property(lift, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET):
            raise RuntimeError('Cannot connect displaced leaves')
        colour = shader(COLOUR, outputs.CMOT_FLOAT3, UV=uv, Shape=shape, Pigment=pigment)
        compose_wet_only(material, colour, '', RUNTIME + '/MF_AcSurfaceWeather',
                         RUNTIME + '/MPC_AcWorld', RUNTIME + '/T_AcCoverageDefault', allow_snow=False)
        # A seed spray represents a round tuft. Keep its authored upward tilt
        # on both sides, including when the engine flips the back face.
        normal = unreal.MaterialProperty.MP_NORMAL
        tuft = shader('return (Shape.x > 3.5 && Shape.x < 5.5) ? N * FaceSign : N;',
                      outputs.CMOT_FLOAT3, Shape=shape, FaceSign=make(unreal.MaterialExpressionTwoSidedSign),
                      N=edit.get_material_property_input_node(material, normal))
        if not edit.connect_material_property(tuft, '', normal):
            raise RuntimeError('Cannot connect seed head normal')
        edit.layout_material_expressions(material)
    errors = compiled.errors or unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(material)
    if errors:
        raise RuntimeError(str(errors))
    if not unreal.EditorAssetLibrary.save_loaded_asset(material, False):
        raise RuntimeError('Cannot save ' + path)
    print('AUTUMN_LEAVES_SAVED', path)


if __name__ == '__main__':
    build()
