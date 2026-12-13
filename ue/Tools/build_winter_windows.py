"""Build the additive leaded-glass overlay. Run build() in the editor with PIE stopped."""
import unreal

from glow_gain_graph import lighting_collection
from material_graph_edit import batch, clear_expressions, quiet
from material_weather_intent import exempt


# The exterior slot still draws its own glass. Add light between the lead strips,
# filtering the lattice to its mean at distance so it never breaks into sparkles.
GLASS = """
float2 p = UV * float2(5, 3);
float2 diagonal = float2(p.x+p.y, p.x-p.y);
float2 lead = abs(frac(diagonal + .5) - .5);
float2 filterWidth = max(fwidth(diagonal), .001);
float2 glass = smoothstep(.055 - .5*filterWidth, .055 + .5*filterWidth, lead);
glass = lerp(glass, .89, saturate(filterWidth));
float2 diamond = floor(diagonal);
float seed = frac(52.982 * frac(dot(diamond, float2(.0671,.00584))));
float light = lerp(.66, 1.0, seed);
float2 edge = abs(frac(UV) - .5) * 2;
float vignette = 1.0 - .53 * dot(edge,edge) * .5;
return Gain * float3(1,.32,.053) * light * vignette * glass.x * glass.y * 1.85;
"""

# Paper diffuses the light. Keep the actual timber lattice visible and vary
# the strength across each screen as if a lamp stood behind one end.
PAPER = """
float2 p = frac(UV);
float diffuse = exp(-dot((p-.5)*float2(3.8,2.2), (p-.5)*float2(3.8,2.2)));
float light = .05 + .27 * diffuse + .035 * sin(12.56*p.x);
return Gain * float3(1,.29,.051) * light;
"""


def build():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError("Stop PIE before building winter windows")
    collection = lighting_collection()
    name = 'WinterWindowGlow'
    scalars = list(collection.get_editor_property('scalar_parameters'))
    if name not in {str(p.get_editor_property('parameter_name')) for p in scalars}:
        parameter = unreal.CollectionScalarParameter()
        parameter.set_editor_property('parameter_name', name)
        parameter.set_editor_property('default_value', 0.0)
        collection.set_editor_property('scalar_parameters', scalars + [parameter])
        if not unreal.EditorAssetLibrary.save_loaded_asset(collection):
            raise RuntimeError('Cannot save lighting collection')

    _overlay(collection, name, 'M_WinterWindowGlow', GLASS)
    _overlay(collection, name, 'M_WinterScreenGlow', PAPER)


def _overlay(collection, name, asset, code):
    folder = '/Game/Mattekar/RuntimeContent'
    path = f'{folder}/{asset}'
    material = (unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path)
                else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
                    asset, folder, unreal.Material, unreal.MaterialFactoryNew()))
    edit = unreal.MaterialEditingLibrary
    with batch(material) as compiled:
        clear_expressions(material)
        quiet(material, 'blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
        quiet(material, 'shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
        quiet(material, 'two_sided', True)
        shader = edit.create_material_expression(material, unreal.MaterialExpressionCustom)
        quiet(shader, 'output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        quiet(shader, 'code', code)
        uv = edit.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate)
        gain = edit.create_material_expression(material, unreal.MaterialExpressionCollectionParameter)
        gain.set_editor_property('collection', collection)
        gain.set_editor_property('parameter_name', name)
        pins = [unreal.CustomInput(), unreal.CustomInput()]
        for pin, label in zip(pins, ('UV', 'Gain')):
            quiet(pin, 'input_name', label)
        shader.set_editor_property('inputs', pins)
        edit.connect_material_expressions(uv, '', shader, 'UV')
        edit.connect_material_expressions(gain, '', shader, 'Gain')
        edit.connect_material_property(shader, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        edit.layout_material_expressions(material)
    if compiled.errors:
        raise RuntimeError(str(compiled.errors))
    exempt(material, 'emissive')
    if not unreal.EditorAssetLibrary.save_loaded_asset(material):
        raise RuntimeError('Cannot save ' + path)
