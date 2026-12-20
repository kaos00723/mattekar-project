"""Saved wetland tree surfaces: one-sample leaf detail and the accepted bark finish."""
import unreal
from material_graph_edit import batch, quiet


def golden_variant(material, role):
    """Static 009D shares 12FD's geometry and wind. CPD 13 selects its paler wood and golden leaf."""
    import seasonal_vegetation_material as seasons
    editing = unreal.MaterialEditingLibrary
    pigment = seasons.find_custom(material, 'Wetland '+role+' saved surface')
    code = pigment.get_editor_property('code')
    if 'GoldenTree' in code:
        return
    palette = editing.create_material_expression(material, unreal.MaterialExpressionScalarParameter)
    quiet(palette, 'parameter_name', 'GoldenSwampTree')
    quiet(palette, 'default_value', 0.)
    quiet(palette, 'use_custom_primitive_data', True)
    quiet(palette, 'primitive_data_index', seasons.SPRING_PALETTE_INDEX)
    seasons._ensure_custom_pin(material, editing, pigment, 'GoldenTree', palette)
    if role == 'Leaves':
        # Keep the vein mask and the darker leaves beneath each tier.
        code = code.replace('return Color.rgb', 'float3 Green=Color.rgb')
        code += """
float Value=saturate(2.5*dot(Green,float3(.48,.50,.02)));
float3 Gold=float3(.98,.85,.086)*(.21+.79*sqrt(Value));
return lerp(Green,Gold,GoldenTree);"""
        normal = seasons.find_custom(material, 'Wetland Leaves normal')
        seasons._ensure_custom_pin(material, editing, normal, 'GoldenTree', palette)
        # Bias the fine leaf normals toward the top of the spray.
        normal.set_editor_property('code', 'return normalize(Normal+float3(0,0,.54*GoldenTree));')
    else:
        code = code.replace('return float4(bark,height);', """
float3 Pale=saturate(pow(max(bark,.001),.67)*float3(2.91,2.66,1.84));
return float4(lerp(bark,Pale,GoldenTree),height);""")
    if 'GoldenTree' not in code:
        raise RuntimeError('Cannot find wetland pigment output')
    pigment.set_editor_property('code', code)


def build(material,role,bark_texture,leaf_texture,bark_code):
    from autumn_birch_material import build as build_tree
    if role not in ('Bark','Leaves'):
        raise ValueError('Unknown wetland tree surface: '+role)
    editing=unreal.MaterialEditingLibrary
    with batch(material) as graph:
        build_tree(material)
        if role=='Bark':quiet(material,'shading_model',unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
        for node in editing.get_material_expressions(material):
            if not isinstance(node,unreal.MaterialExpressionCustom):continue
            description=node.get_editor_property('description')
            if description=='Ivory bark with horizontal lenticels; autumn leaf veins':
                bindings={}
                texture=editing.create_material_expression(material,unreal.MaterialExpressionTextureObject)
                quiet(texture,'texture',leaf_texture if role=='Leaves' else bark_texture)
                quiet(texture,'sampler_type',unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
                      if role=='Leaves' else unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
                bindings['LeafDetail' if role=='Leaves' else 'BarkTex']=(texture,'')
                if role=='Leaves':
                    code=('float4 A=Texture2DSample(LeafDetail,LeafDetailSampler,UV); '
                          'return Color.rgb*A.r*1.125+A.g*float3(.014,.013,.001);')
                    output=unreal.CustomMaterialOutputType.CMOT_FLOAT3
                else:
                    position=editing.create_material_expression(material,unreal.MaterialExpressionWorldPosition)
                    local=editing.create_material_expression(material,unreal.MaterialExpressionTransformPosition)
                    quiet(local,'transform_source_type',unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
                    quiet(local,'transform_type',unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_INSTANCE)
                    assert editing.connect_material_expressions(position,'',local,'')
                    normal=editing.create_material_expression(material,unreal.MaterialExpressionVertexNormalWS)
                    normal_local=editing.create_material_expression(material,unreal.MaterialExpressionTransform)
                    quiet(normal_local,'transform_source_type',unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
                    quiet(normal_local,'transform_type',unreal.MaterialVectorCoordTransform.TRANSFORM_INSTANCE)
                    assert editing.connect_material_expressions(normal,'',normal_local,'')
                    vertex=next(n for n in editing.get_material_expressions(material)
                                if isinstance(n,unreal.MaterialExpressionVertexColor))
                    bindings.update(LocalPosition=(local,''),NormalInstance=(normal_local,''),MotionMask=(vertex,'A'))
                    code=bark_code
                    output=unreal.CustomMaterialOutputType.CMOT_FLOAT4
                inputs=list(node.get_editor_property('inputs'))
                for name in bindings:
                    pin=unreal.CustomInput();quiet(pin,'input_name',name);inputs.append(pin)
                quiet(node,'inputs',inputs)
                for name,(source,pin) in bindings.items():
                    assert editing.connect_material_expressions(source,pin,node,name)
                quiet(node,'code',code);quiet(node,'output_type',output)
                quiet(node,'description','Wetland '+role+' saved surface')
            elif description=='Rooted branch spring turn':
                quiet(node,'code',node.get_editor_property('code').replace('.20*tanh(A/45.0)','.30*tanh(A/28.0)'))
            elif description=='Fine bark relief follows pigment features':
                if role=='Leaves':
                    code='return normalize(Normal);'
                else:
                    code=('float3 N=normalize(Normal); float3 X=ddx(P),Y=ddy(P); '
                          'float3 S=cross(Y,N),T=cross(N,X); float D=dot(X,S); '
                          'float H=Pigment.a; '
                          'float3 G=(S*ddx(H)+T*ddy(H))*sign(D)/max(abs(D),.0001); '
                          'return normalize(N-G);')
                quiet(node,'code',code)
                quiet(node,'description','Wetland '+role+' normal')
            elif description=='Only leaves transmit light' and role=='Bark':
                quiet(node,'code','return float3(0,0,0);')
        golden_variant(material,role)
        # Last, over the finished colour and motion: the winter bare crown and its frosted limbs (ADR 0062).
        import seasonal_vegetation_material
        seasonal_vegetation_material.apply(material, 'temperate-wetland-leaves' if role=='Leaves'
                                           else 'temperate-wetland-bark')
    if graph.errors:raise RuntimeError('Wetland '+role+' shaders: '+str(graph.errors))
    return material
