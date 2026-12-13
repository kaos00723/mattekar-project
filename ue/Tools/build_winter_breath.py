"""Save M_AcWinterBreath, the material of the winter breath puffs (#7944, UAcWinterBreathDomain).

The basic sphere bounds a curling plume that can be seen in profile or head-on.
Its opacity is the domain's per-instance fade (custom data 0) times
MPC_AcWorld.SeasonWinter, so breath eases in and out with the season (ADR 0062 section 8). Run in the editor with
PIE stopped.
"""
from pathlib import Path
import sys

import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
from material_graph_edit import batch, clear_expressions, quiet, require_no_play_session
from material_weather_intent import exempt

PATH = '/Game/Mattekar/RuntimeContent/Effects/Winter'
NAME = 'M_AcWinterBreath'

PUFF_CODE = r'''
// The sphere is only a raster bound. Follow the view ray through three
// curved filaments in a unit volume, with local X along the exhale.
float3 N = normalize(Normal);
float3 V = normalize(ToEye);
float HalfChord = saturate(dot(N, V));
float3 Centre = N - HalfChord * V;
float2 Forward = float2(cos(Heading), sin(Heading));
float2 Side = float2(-Forward.y, Forward.x);
float3 Local = float3(dot(Centre.xy, Forward), dot(Centre.xy, Side), Centre.z);
float3 Ray = float3(dot(V.xy, Forward), dot(V.xy, Side), V.z);
float Roll = Phase + Life * 4.0;
float Rise = smoothstep(0.04, 0.74, Life);
float Dispersion = 0.95 + 0.42 * Life;
float Bend = 0.30 + 0.14 * cos(Phase);
float Density = 0.0;
const int Steps = 10;
[unroll] for (int I = 0; I < Steps; ++I)
{
    float3 P = Local + Ray * (HalfChord * (1.0 - 2.0 * (I + 0.5) / Steps));
    // A narrow tail by the lips, a billowing tip that rolls up and
    // drifts sideways. The tail evaporates first.
    float U = saturate(0.5 + P.x * 0.55);
    float Envelope = smoothstep(0.0, 0.34, U - Life * 0.42) * (1.0 - smoothstep(0.66, 1.0, U));
    float Twist = U * 8.0 - Life * 5.0 + sin(Phase);
    float2 Curl = float2(sin(Twist + Roll), cos(Twist + 0.6 * sin(Roll)));
    float2 Axis = float2(U * sin(Roll) * 0.13, U * ((Bend + Rise * 0.50) * U - 0.27) - 0.16);
    float2 Q = P.yz - Axis - (0.04 + 0.11 * Rise) * Curl;
    float Width = (0.095 + 0.20 * U) * Dispersion;
    float2 Spill = Q + float2(Curl.y, -Curl.x) * U * 0.35;
    float2 Lift = Q - float2(-0.15 * Curl.x, U * 0.44 + 0.13 * Curl.y);
    float3 D = float3(dot(Q,Q), dot(Spill,Spill), dot(Lift,Lift)) / (Width * Width);
    float3 Veils = exp2(-D * float3(1.8, 3.8, 5.6));
    float Eddy = sin(dot(P, float3(9, 5, -13)) - Life * 6.0 + 2.0 * Curl.x);
    float Breakup = sin(dot(P, float3(4, -9, 17)) + Phase - Life * 9.0 + 1.6 * Eddy);
    Density += Envelope * dot(Veils, float3(1.0, 0.60, 0.49)) *
        saturate(0.69 + 0.38 * Eddy + (0.35 + Life * 0.32) * Breakup);
}
float Contact = saturate((SceneDepth - PixelDepth) / 12.0);
float Mist = 1.0 - exp2(-Density * (2.0 * HalfChord / Steps) * 2.2);
return saturate(Fade * saturate(Winter) * Mist * Contact);
'''


def make_material(m):
    quiet(m, 'blend_mode', u.BlendMode.BLEND_TRANSLUCENT)
    quiet(m, 'translucency_lighting_mode', u.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
    quiet(m, 'used_with_instanced_static_meshes', True)
    edit = u.MaterialEditingLibrary

    def node(kind):
        return edit.create_material_expression(m, kind)

    def wire(src, dst, pin, out=''):
        if not edit.connect_material_expressions(src, out, dst, pin):
            raise RuntimeError('Cannot wire ' + pin)

    def instance(index):
        value = node(u.MaterialExpressionPerInstanceCustomData)
        value.set_editor_property('data_index', index)
        return value

    winter = node(u.MaterialExpressionCollectionParameter)
    winter.set_editor_property('collection', u.load_asset('/Game/Mattekar/RuntimeContent/MPC_AcWorld'))
    winter.set_editor_property('parameter_name', 'SeasonWinter')
    bindings = dict(
        Normal=node(u.MaterialExpressionVertexNormalWS), ToEye=node(u.MaterialExpressionCameraVectorWS),
        Fade=instance(0), Life=instance(1), Heading=instance(2), Phase=instance(3), Winter=winter,
        SceneDepth=node(u.MaterialExpressionSceneDepth), PixelDepth=node(u.MaterialExpressionPixelDepth))
    shader = node(u.MaterialExpressionCustom)
    shader.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT1)
    shader.set_editor_property('code', PUFF_CODE)
    pins = []
    for name in bindings:
        pin = u.CustomInput()
        pin.set_editor_property('input_name', name)
        pins.append(pin)
    shader.set_editor_property('inputs', pins)
    for name, value in bindings.items():
        wire(value, shader, name)
    color = node(u.MaterialExpressionConstant3Vector)
    color.set_editor_property('constant', u.LinearColor(.80, .82, .85, 1))
    if not (edit.connect_material_property(shader, '', u.MaterialProperty.MP_OPACITY)
            and edit.connect_material_property(color, '', u.MaterialProperty.MP_BASE_COLOR)):
        raise RuntimeError('Cannot wire the breath surface')
    return m


def build():
    require_no_play_session('Building the winter breath material')
    asset = PATH + '/' + NAME
    material = u.EditorAssetLibrary.load_asset(asset) if u.EditorAssetLibrary.does_asset_exist(asset) else None
    if not material:
        material = u.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, u.Material, u.MaterialFactoryNew())
    with batch(material) as graph:
        clear_expressions(material)
        make_material(material)
    if graph.errors:
        raise RuntimeError(f'Cannot compile {NAME}: {graph.errors}')
    exempt(material, 'particle')
    errors = u.AcHoltburgPreviewLibrary.verify_material_shader_maps(material)
    if errors or not u.EditorAssetLibrary.save_loaded_asset(material, only_if_is_dirty=False):
        raise RuntimeError(f'Cannot save {NAME}: {errors}')


if __name__ == '__main__':
    build()
