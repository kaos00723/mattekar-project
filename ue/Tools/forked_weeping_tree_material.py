"""Build both wetland and green finishes on the same fork and wind frames."""
from pathlib import Path

import unreal

from material_graph_edit import batch, quiet


# The first three levels have a full diamond UV chart. The last two have
# cluster cards with corner u = .08, .20, .34. Classify at vertices only.
BLADE_VERTEX = """
float u=UV.x;
return (u<=1 && abs(2*u-round(2*u))<.01) ? 1.0 : 0.0;
"""

# A signed transverse coordinate, length, half-width and role. Keep the stem
# anchor, then drift the tip and the widest point independently. The chart is
# shared by the outline, raised rib, normals, tissue and transmission.
BLADE_CHART = """
if (Full<.5) {
    if (UV.x>=1.5) return float4(0,0,1,0);
    // Distant sprays are tall diamonds. Break up their solid faces with
    // tapered gaps between hanging strands. Keep the attachment along x=0.
    float x=(UV.x-.2)*(UV.x<.2 ? 8.33333 : 7.14286);
    float y=(UV.y-.1)*1.25;
    float sweep=abs(x)/max(.025,1-abs(2*y-1));
    float notch=abs(frac(4.7*y+.31*x+17*Color.g)-.5);
    float width=.31+.49*smoothstep(.05,.28,notch);
    float strand=abs(frac(3.6*x+.35*y+4*Color.r)-.5);
    width*=.51+.49*smoothstep(.015,.157,strand);
    return float4(sweep,0,width,0);
}
float t=1-UV.y;
float a=sin(93*Color.r+42*Color.g);
float b=sin(114*Color.g-99*Color.r+1.5);
float y=t/(.938+.058*b);
float x=UV.x-.5-a*t*(.035+.073*(1-b))*(.3+.7*t);
float arch=saturate(4*y*(1-y));
float w=arch*(.313+.018*b-.038*a*(y-.5));
w*=1-.18*(2*y-1)*(2*y-1)+.018*sin(38*y+a*3+sign(x));
return float4(x,y,w,1);
"""

RELIEF = """
float3 N=normalize(Normal);
float3 X=ddx(P),Y=ddy(P);
float3 A=ddx(Local),B=ddy(Local);
float scale=sqrt((dot(X,X)+dot(Y,Y))/max(1e-7,dot(A,A)+dot(B,B)));
// Soften the change of slope from the trunk cap to the leader.
float roll=(1-smoothstep(38.,95.,abs(Local.x+12.)))*
           (1-smoothstep(11.,57.,abs(Local.z-410.)))*smoothstep(4.,31.,-Local.y);
N.z=lerp(N.z,.34*length(N.xy),.78*roll);
N=normalize(N);
float3 S=cross(Y,N),T=cross(N,X);
float D=dot(X,S);
float3 G=(S*ddx(Field.a)+T*ddy(Field.a))*scale*sign(D)/max(abs(D),.0001);
if (Blade.w>.5) {
    // Orient the roll along the moving blade. Its amplitude is independent
    // of placement scale, including the large hanging leaves on 12FF.
    float3 across=S*ddx(Blade.x)+T*ddy(Blade.x);
    across*=sign(D)*rsqrt(max(1e-12,dot(across,across)));
    float x=clamp(Blade.x/max(.045,Blade.z),-1.,1.);
    float curl=.50*x+.21*x*x*x+.12*sin(8*Blade.y+2*x);
    N=normalize(N+across*curl);
}
return normalize(N-G*(1-.44*roll)*rsqrt(1+dot(G,G)));
"""


def finish(material, source, vertex, uv, turn, moved, position):
    """Connect the dry surface before the wet film wraps its roughness."""
    from autumn_birch_material import custom
    from seasonal_vegetation_material import SPRING_PALETTE_INDEX, instance_position

    editing = unreal.MaterialEditingLibrary
    output = unreal.CustomMaterialOutputType
    prop = unreal.MaterialProperty

    def node(kind):
        return editing.create_material_expression(material, kind)

    def connect(expression, target):
        if not editing.connect_material_property(expression, '', target):
            raise RuntimeError(f'Cannot connect forked tree {target}')

    code = turn.get_editor_property('code')
    original = '.20*tanh(A/45.0)'
    if original not in code:
        raise RuntimeError('Base tree spring expression changed')
    quiet(turn, 'code', code.replace(original, '.30*tanh(A/28.0)'))

    # CPD 13 is free here. The Dark Destiny spring palette is on other meshes.
    olive = node(unreal.MaterialExpressionScalarParameter)
    quiet(olive, 'parameter_name', 'OliveFork')
    quiet(olive, 'use_custom_primitive_data', True)
    quiet(olive, 'primitive_data_index', SPRING_PALETTE_INDEX)
    rest = node(unreal.MaterialExpressionWorldPosition)
    quiet(rest, 'world_position_shader_offset',
          unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    local = instance_position(material, rest, False, -1400, 680)
    full = custom(material, 'Individual willow blades', BLADE_VERTEX, [('UV', uv, '')], output.CMOT_FLOAT1)
    interpolator = node(unreal.MaterialExpressionVertexInterpolator)
    if not editing.connect_material_expressions(full, '', interpolator, ''):
        raise RuntimeError('Cannot interpolate willow leaf role')
    blade = custom(material, 'Weeping blade contour', BLADE_CHART,
                   [('Full', interpolator, ''), ('UV', uv, ''), ('Color', vertex, '')], output.CMOT_FLOAT4)
    mask = custom(material, 'Blade edge within the whole leaf',
                  'return step(abs(Blade.x),Blade.z)*step(Blade.y,1.0);',
                  [('Blade', blade, '')], output.CMOT_FLOAT1)
    quiet(material, 'blend_mode', unreal.BlendMode.BLEND_MASKED)
    connect(mask, prop.MP_OPACITY_MASK)

    field = custom(material, 'Forked bark and pendant leaf pigment and relief',
                   source.read_text(encoding='ascii'),
                   [('UV', uv, ''), ('Color', vertex, ''), ('MotionMask', vertex, 'A'),
                    ('LocalPosition', local, ''), ('Blade', blade, ''), ('Olive', olive, '')],
                   output.CMOT_FLOAT4)
    connect(custom(material, 'Forked tree pigment', 'return Field.rgb;', [('Field', field, '')]),
            prop.MP_BASE_COLOR)
    connect(custom(material, 'Light through the tissue between veins', """
        float strength=lerp(.44,.31,Olive)*(1-.58*saturate(Field.a*7));
        return UV.x<1.5 ? Field.rgb*strength : float3(0,0,0);
    """, [('UV', uv, ''), ('Field', field, ''), ('Olive', olive, '')]), prop.MP_SUBSURFACE_COLOR)
    # The east curtain ends below the tall leader. Keep the outer tips open
    # to the sky, and leave the green form and the bare wood unchanged.
    connect(custom(material, 'Olive curtain shelter', """
        float top=lerp(1520.,1120.,smoothstep(140.,430.,Local.x));
        float rim=smoothstep(480.,740.,length(Local.xy));
        float openSky=max(rim,smoothstep(top-540.,top,Local.z));
        return lerp(1.,lerp(.38,.91,openSky),Olive*step(UV.x,1.5));
    """, [('UV', uv, ''), ('Local', local, ''), ('Olive', olive, '')], output.CMOT_FLOAT1),
            prop.MP_AMBIENT_OCCLUSION)
    connect(custom(material, 'Rough fissures and smoother ridges', """
        return UV.x<1.5 ? .69+.10*saturate(Field.a*7) : clamp(.96-.065*Field.a,.90,.99);
    """, [('UV', uv, ''), ('Field', field, '')], output.CMOT_FLOAT1), prop.MP_ROUGHNESS)
    connect(custom(material, 'Dry bark has a matte finish',
                   'return UV.x<1.5 ? .20 : .055;', [('UV', uv, '')], output.CMOT_FLOAT1),
            prop.MP_SPECULAR)
    connect(custom(material, 'Rest-space grain and cambered blades', RELIEF,
                   [('Normal', moved, ''), ('P', position, ''), ('Local', local, ''),
                    ('Field', field, ''), ('Blade', blade, '')]), prop.MP_NORMAL)


def build(material, source=None):
    from autumn_birch_material import build as build_base
    import seasonal_vegetation_material

    source = source or Path(__file__).with_name('forked_weeping_tree_fields.hlsl')
    with batch(material) as graph:
        build_base(material, finish=lambda *args: finish(material, source, *args))
        seasonal_vegetation_material.apply(material, 'temperate-forked-weeping-tree')
    if graph.errors:
        raise RuntimeError('Forked tree shaders: ' + str(graph.errors))
