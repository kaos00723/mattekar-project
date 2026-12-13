"""Standing water in the joints and low bevels of the physical road paving (#8064).

The raised paving stones hide the terrain whose puddles would otherwise show a depression. Each
stone instance carries the terrain's pooling eligibility at its centre (custom data 1, written by
AcRoadPaving: the vertex collection times the flat-ground gate, interpolated like the terrain mesh).
This layer floods a stone from its base upward where that eligibility, the shared puddle field and
the wetness allow it, so a real depression reads as a shallow pool with sky in the low joints while
the stone tops stay distinct. Flat paving (the 0.02 micro-pooling floor) and dry ground receive
nothing, the Low tier keeps its damp-only response, and the layer is independent of season.
"""
import unreal

import precision_field
import surface_weather_graph as swg

WEATHER_MPC = '/Game/Mattekar/RuntimeContent/MPC_AcWeather.MPC_AcWeather'
POOL_DESCRIPTION = 'Paving joint pooling'

# Road puddle thresholds (PuddleAffinity 1) and the shared puddle field mirror MF_AcSurfaceWeather,
# so pooled stones line up with the terrain puddles in their joints. A real depression lowers the
# threshold as the ground hydrates: water gathers there before it stands on open ground.
POOL_CODE = '''
float Depression = saturate((Collection - 0.02) / 0.98);
float H = saturate(Hydration);
float Threshold = lerp(0.94, 0.62, H) - 0.25 * Depression * H;
// Water stands once the ground is soaked, well before the wetness peak of an ordinary shower.
float Film = smoothstep(0.10, 0.45, H) * smoothstep(0.0, 0.15, Presentation);
float Fill = smoothstep(Threshold, Threshold + 0.12, Noise) * Depression * Film;
// Stone bases sit near z = 0 and tops between 3.1 and 4.9 cm: full water drowns the lowest stones
// of a depression and leaves the taller tops standing out of it.
float Level = lerp(-0.5, 3.8, Fill);
return (1.0 - smoothstep(Level - 0.35, Level + 0.35, LocalZ)) * step(0.02, Fill);
'''

# Surface debug mode 7 (the terrain's puddle mask) shows the standing water in magenta.
DEBUG_CODE = '''
return abs(Mode - 7.0) < 0.5 ? float3(Water, 0.0, Water) : Color;
'''


def compose(mat, world_mpc, coverage_default):
    """Insert the pooling layer between a composed paving master's tier gates and its outputs."""
    mel = unreal.MaterialEditingLibrary
    mp = unreal.MaterialProperty

    def node(cls, x=6400, y=0):
        return mel.create_material_expression(mat, cls, x, y)

    def link(source, target, pin='', output=''):
        if not mel.connect_material_expressions(source, output, target, pin):
            raise RuntimeError('Paving pool connection failed: ' + pin)

    def constant(value):
        n = node(unreal.MaterialExpressionConstant)
        n.set_editor_property('r', value)
        return n

    def custom(description, code, bindings, output_type):
        n = node(unreal.MaterialExpressionCustom)
        n.set_editor_property('description', description)
        n.set_editor_property('code', code)
        n.set_editor_property('output_type', output_type)
        inputs = []
        for name in bindings:
            entry = unreal.CustomInput()
            entry.set_editor_property('input_name', name)
            inputs.append(entry)
        n.set_editor_property('inputs', inputs)
        for name, source in bindings.items():
            link(source, n, name)
        return n

    def collection_parameter(name):
        n = node(unreal.MaterialExpressionCollectionParameter)
        n.set_editor_property('collection', unreal.load_asset(WEATHER_MPC))
        n.set_editor_property('parameter_name', name)
        return n

    composed = {prop: mel.get_material_property_input_node(mat, prop)
                for prop in (mp.MP_BASE_COLOR, mp.MP_ROUGHNESS, mp.MP_SPECULAR, mp.MP_NORMAL)}
    if not all(composed.values()):
        raise RuntimeError('Paving pools need the composed weather outputs')

    absolute = precision_field.add_world_position_cm(
        lambda cls, x, y: node(cls, x, y), world_mpc, 5600, 900)
    noise = node(unreal.MaterialExpressionNoise)
    noise.set_editor_property('scale', 0.0025)
    noise.set_editor_property('noise_function', unreal.NoiseFunction.NOISEFUNCTION_SIMPLEX_TEX)
    noise.set_editor_property('quality', 2)
    noise.set_editor_property('levels', 3)
    noise.set_editor_property('turbulence', True)
    noise.set_editor_property('output_min', 0.0)
    noise.set_editor_property('output_max', 1.0)
    link(absolute, noise, 'World Position')
    sky_open = swg.build_sky_open(mat, world_mpc, coverage_default, x=4800, y=1400)
    hydration = node(unreal.MaterialExpressionMultiply)
    link(collection_parameter('Wetness'), hydration, 'A')
    link(sky_open, hydration, 'B')
    eligibility = node(unreal.MaterialExpressionPerInstanceCustomData)
    eligibility.set_editor_property('data_index', 1)
    # The stone's own mesh height, carried from its vertices: on the paving's instanced components
    # a pixel-shader world-to-instance transform resolves to the landblock component frame instead.
    local = node(unreal.MaterialExpressionVertexInterpolator)
    link(node(unreal.MaterialExpressionPreSkinnedPosition), local)
    local_z = node(unreal.MaterialExpressionComponentMask)
    for channel, enabled in (('r', False), ('g', False), ('b', True), ('a', False)):
        local_z.set_editor_property(channel, enabled)
    link(local, local_z)
    water = custom(POOL_DESCRIPTION, POOL_CODE, dict(
        Collection=eligibility, Hydration=hydration, Presentation=collection_parameter('WetPresentationScale'),
        Noise=noise, LocalZ=local_z), unreal.CustomMaterialOutputType.CMOT_FLOAT1)

    # Standing water: the stone colour seen through a thin dark film, a smooth dielectric surface
    # and a level normal, so it mirrors the sky instead of the bevel it covers.
    water_color = node(unreal.MaterialExpressionMultiply)
    link(composed[mp.MP_BASE_COLOR], water_color, 'A')
    link(constant(0.38), water_color, 'B')
    up = node(unreal.MaterialExpressionConstant3Vector)
    up.set_editor_property('constant', unreal.LinearColor(0.0, 0.0, 1.0, 1.0))
    level = up
    if mat.get_editor_property('tangent_space_normal'):
        level = node(unreal.MaterialExpressionTransform)
        level.set_editor_property('transform_source_type',
                                  unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
        level.set_editor_property('transform_type',
                                  unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
        link(up, level)
    targets = {mp.MP_BASE_COLOR: water_color, mp.MP_ROUGHNESS: constant(0.04),
               mp.MP_SPECULAR: constant(0.6), mp.MP_NORMAL: level}
    debug_mode = collection_parameter('SurfaceDebugMode')
    for prop, original in composed.items():
        pooled = node(unreal.MaterialExpressionLinearInterpolate)
        link(original, pooled, 'A')
        link(targets[prop], pooled, 'B')
        link(water, pooled, 'Alpha')
        if prop == mp.MP_BASE_COLOR:
            pooled = custom('Paving pool diagnostic', DEBUG_CODE, dict(
                Color=pooled, Water=water, Mode=debug_mode), unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        high = swg._static_switch(mat, 'SurfaceTierHigh', pooled, original, 6600, 0)
        gated = swg._static_switch(mat, 'SurfaceTierEnabled', high, original, 6800, 0)
        if not mel.connect_material_property(gated, '', prop):
            raise RuntimeError('Paving pool output failed')
