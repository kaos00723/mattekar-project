"""Opaque, rough barn bedding with a tangled surface and tinted loose stalks."""
import unreal
from material_graph_edit import surface_node


def build(source, textures, exterior_weather=None):
    mat = unreal.new_object(unreal.Material)
    mat.set_editor_property('two_sided', True)
    mat.set_editor_property('tangent_space_normal', False)
    mat.set_editor_property('used_with_instanced_static_meshes', True)
    mel = unreal.MaterialEditingLibrary
    def node(cls):return mel.create_material_expression(mat, cls)
    bindings = {
        'UV': (node(unreal.MaterialExpressionTextureCoordinate), ''),
        'P': (node(unreal.MaterialExpressionWorldPosition), ''),
        'Camera': (node(unreal.MaterialExpressionCameraVectorWS), ''),
    }
    local = node(unreal.MaterialExpressionVertexInterpolator)
    if not mel.connect_material_expressions(node(unreal.MaterialExpressionPreSkinnedPosition), '', local, 'VS'):
        raise RuntimeError('Straw local position')
    bedding = node(unreal.MaterialExpressionScalarParameter)
    bedding.set_editor_property('parameter_name', 'ChamberStraw')
    bedding.set_editor_property('default_value', 0.)
    bedding.set_editor_property('use_custom_primitive_data', True)
    bedding.set_editor_property('primitive_data_index', 0)
    bindings['LocalPosition'] = (local, '')
    bindings['ChamberStraw'] = (bedding, '')
    for channel in ('Base', 'Normal'):
        obj = node(unreal.MaterialExpressionTextureObject)
        obj.set_editor_property('texture', textures[channel.lower()])
        bindings['Straw'+channel] = (obj, '')
    code = (source/'straw.hlsl').read_text(encoding='ascii')
    # AcHoltburgTradeProps sets slot zero to 1..2 only on dark earth bedding.
    # Vary the damp edge in mesh space so it follows each pile through origin shifts.
    code += """
if (ChamberStraw >= 1.) {
    float2 p = LocalPosition.xy;
    float stain = sin(dot(p,float2(.08,.13))+ChamberStraw*17.) + sin(dot(p,float2(.23,-.17)));
    float dry = smoothstep(2.,15.,LocalPosition.z + 2.4*stain);
    float grey = dot(Colour,float3(.21,.72,.07));
    float3 earth = lerp(float3(.17,.18,.19),float3(.52,.47,.43),dry);
    Colour = lerp(grey.xxx,Colour,.28+.52*dry)*earth*(.8+.4*(ChamberStraw-1.));
    if (kind >= 20.) Colour *= 1.32;
}
"""
    channels = surface_node(mat, code, bindings, (('Colour', 3), ('Normal', 3)))
    for output, prop in (('Colour', unreal.MaterialProperty.MP_BASE_COLOR),
                         ('Normal', unreal.MaterialProperty.MP_NORMAL)):
        if not mel.connect_material_property(channels[output], '', prop):raise RuntimeError(output)
    for value, prop in ((.96, unreal.MaterialProperty.MP_ROUGHNESS),
                        (.18, unreal.MaterialProperty.MP_SPECULAR)):
        scalar = node(unreal.MaterialExpressionConstant)
        scalar.set_editor_property('r', value)
        mel.connect_material_property(scalar, '', prop)
    if exterior_weather is not None:
        from authored_roof_weather import compose_exterior
        compose_exterior(mat, exterior_weather)
    mel.recompile_material(mat)
    errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(mat)
    if errors:raise RuntimeError('Straw shader: '+'; '.join(errors))
    return mat
