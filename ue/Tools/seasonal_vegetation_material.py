"""Seasonal response of the placed temperate trees, flowering bushes and ferns (ADR 0062).

Spring uses the growth stage at each tree root. The same rest-space leaf masks and boughs control the opening crown
in both the colour and shadow passes. Only the new shoots on the outside of the fir catch the brighter green.

The winter response is the season weight MPC_AcWorld.SeasonWinter times the instance's winter cover (scenery HISM
custom float 2, the terrain's season cover at the plant's root, written by the streamer for the models in
AcSeasonVegetation::IsWinterResponsiveScenery). Broadleaf trees also read a static placement's winter affinity
(custom primitive data 12), and the fern a biome clump's cover (float 4). Default writes 0 to both season weights
and keeps the original plant. The responses sit outside the surface tier gates, independent of Weather Effects
and Surface Detail.

The responses:
- conifers take a fine needle dusting on their sky-exposed boughs;
- broadleaf trees go bare: frosted twigs and a few dead leaves, with a snow line on the bark. Trees whose leaves
  hang from real boughs squeeze each bough's leaves onto its axis and fold a share of boughs away (TWIG_CODE);
  the leaf-atlas trees drop their cards and the wind broadleaf spreads its limbs (LIFT_CODE);
- the flowering bushes drop their blooms and mute their leaves;
- the tall fern dies back: most clumps disappear, the rest turn pale and frosted.

Each step is idempotent: it finds its own nodes by description and refreshes or rebuilds them, so an importer and
apply_winter_vegetation.py can both run it.
"""
import unreal

import precision_field
from snow_glint_graph import SNOW_SHADING_INCLUDE, apply_surface_glints

WORLD_MPC = '/Game/Mattekar/RuntimeContent/MPC_AcWorld'
SPRING_INCLUDE = '/Plugin/AcBridge/Private/AcSpringCrown.ush'
SPRING_GROWTH = 'Spring growth at tree root'
FIR_TIP = 'Spring outer fir sprays'
COVER_INDEX = 2

# Needles classify by vertex colour (green above red) and carry baked sky visibility in UV3.x.
DUSTED_CONIFERS = (
    'temperate-perky-tiered-fir', 'temperate-perky-green-fir', 'temperate-perky-sapling',
    'temperate-perky-large-sapling', 'temperate-perky-blue-fir', 'temperate-weathered-ochre-fir',
    'temperate-hanging-great-fir', 'temperate-perky-tall-fir', 'temperate-perky-giant-fir')
# Leaf-only masters without a sky bake: exposure from the card's world normal.
NORMAL_DUSTED_CONIFERS = ('temperate-bent-evergreen-leaves',)
# Broadleaf crowns whose leaves classify by vertex colour (green above red).
VERTEX_LEAF_BROADLEAF = (
    'temperate-wind-broadleaf', 'temperate-woodland-broadleaf-tree', 'temperate-open-broadleaf-tree',
    'temperate-wide-broadleaf-tree', 'temperate-round-broadleaf-tree', 'temperate-columnar-broadleaf-tree',
    'academy-upright-broadleaf-tree', 'yaraq-apple-tree')
# The twin-trunk, weeping, birch and wetland family: leaf texels by UV role (UV.x < 1.5, 0 <= UV.y <= 1.01),
# the texels that transmit light (autumn_birch_material).
UV_LEAF_BROADLEAF = (
    'temperate-twin-trunk-broadleaf', 'temperate-small-twin-broadleaf', 'temperate-forked-weeping-tree',
    'temperate-green-birch', 'temperate-autumn-birch')
# Leaf-only broadleaf masters: every texel is a leaf (the wetland leaves, worn by the yellow and large green
# wetland trees).
LEAF_ONLY_BROADLEAF = ('temperate-wetland-leaves',)
# The flowering bushes (0x020007A2/A3/A4).
BLOOM_BUSHES = ('temperate-low-bush', 'temperate-violet-bush', 'temperate-gold-bush')
# The tall fern (M_ForestTallFern), worn by the biome fern clumps and the scenery world fern.
FERNS = ('forest-tall-fern',)

DUSTING = 'Winter needle dusting'
FERN_DIEBACK = 'Winter fern dieback'
FERN_HELPER = 'Winter fern helper'
BARE_CROWN = 'Winter bare crown'
BLOOM_CULL = 'Winter bloom cull'
BUSH_DORMANCY = 'Winter bush dormancy'
# The first-pass thinning on the wind broadleaf (68% of boughs), replaced by the even thinning.
LEGACY_THINNING = 'Winter crown thinning'

LEAF_MASKS = {
    'vertex': 'step(Mask.r+0.001,Mask.g)',
    'uv': '(1-step(1.5,Mask.x))*step(0,Mask.y)*step(Mask.y,1.01)',
    # A leaf-only master (the wetland leaves): every texel is a leaf. The large green wetland tree's leaf UVs
    # fall outside the uv role's range, so it stayed summer green under the uv mask.
    'all': '1.0',
}

# Needles open to the sky take a fine, cool dusting. Ordinary firs carry no UV3.y snow weights, so this never
# reads the resting-snow path. Each bough's pivot varies the load so the crown stays broken.
DUSTING_WEIGHT = '''
float Winter=saturate(Season)*saturate(Cover);
float Needle=NEEDLE;
float Exposed=EXPOSED;
float Bough=frac(sin(dot(floor(Pivot.xy*10.0),float2(12.9898,78.233)))*43758.5453);
float W=Winter*Needle*Exposed*min(0.78,lerp(0.45,0.78,Bough)*max(1.0,Cover));
'''
DUSTING_CODE = '''
[branch] if (Tip.x>0.0)
{
    float Flush=Tip.y*lerp(0.30,1.0,Exposed)*lerp(0.66,1.0,Bough);
    return AcSpringNeedle(Surface,Tip.x*Needle,Flush,Transmission);
}
float3 Snow=AcSnowShadeAlbedo(AcSnowAlbedo*1.15,Parameters.TangentToWorld[2],0.6,Parameters.CameraVector);
return lerp(Surface,Snow*Gain,W);
'''
# The dusting is the shared settled snow (AcSnowShading.ush, #7939), a little brighter on the needle tips, with a
# softer sky tint: a card's normal is only roughly the bough's.
SKY_EXPOSURE = 'smoothstep(0.12,0.55,Sky.x)'
NORMAL_EXPOSURE = 'smoothstep(0.15,0.75,abs(normalize(Sky).z))'

# A bare broadleaf crown (#7943). Trees go bare with the climate, not with the snow at their own root: a tree on
# a marsh edge or a cleared yard beside winter land is still a winter tree. The weight is the season times the
# larger of the scenery instance's root cover (HISM float 2) and a static placement's winter affinity (custom
# primitive data 12, AcWinterCap::AffinityDataIndex, written for every outdoor static), reaching full winter from
# 40% cover. Clamp the climate first so even a fully covered tree follows the entire toggle ease.
TREE_WEIGHT_CODE = 'return saturate(Season)*saturate(max(Instance,Static)*2.5);'
STATIC_AFFINITY_INDEX = 12
# Spring pigment on the scenery component, independent of the season and the instance's cover.
SPRING_PALETTE_INDEX = 13
# Inner leaves, outer sprays, optional flecks and a mottled base. On the
# twins, dark ochre extends the olive tips into patches across the crown.
RUSSET = ((0.76, 0.052, 0.068), (1.08, 0.22, 0.048), (0.74, 0.72, 0.08), (0.46, 0.385, 0.054))
SPRING_PALETTES = {
    'temperate-twin-trunk-broadleaf': RUSSET,
    'temperate-small-twin-broadleaf': RUSSET,
    'temperate-autumn-birch': ((1.17, 0.055, 0.13), (2.53, 0.19, 0.18)),
    'temperate-green-birch': ((1.58, 0.30, 0.035), (2.51, 1.67, 0.07), (2.74, 2.57, 0.085)),
}
# The UV and leaf-only families share the bough frame the wind already reads. Fold foliage
# onto that axis and drop entire sprays by pivot. Scale is the fraction of wind motion to keep.
TWIG_CODE = '''
float Leaf=LEAF*saturate(Winter);
float H=frac(sin(dot(floor(Pivot*0.5),float3(12.9898,78.233,37.719))+Random*97.0)*43758.5453);
float Fold=Leaf*(H<DROP?1.0:0.0);
float3 A=normalize(End-Pivot+float3(0.0,0.0,0.001));
float3 Axis=Pivot+A*dot(Local-Pivot,A);
float3 Twig=lerp(Local,Axis+(Local-Axis)*THIN,Leaf);
Scale=1.0-Fold;
return lerp(Twig,Pivot,Fold);
'''
# A masked material clips all leaves at once if we multiply opacity by 1-Winter. Stagger the fall
# by the authored red tint (constant across a card) or small sprays on each wind bough. Use
# stable gates so reversing the ease restores the same sprays, including in the shadow pass.
CROWN_MASK = 'Winter bare crown mask'
LEGACY_LACE = 'Winter bare crown lace'
CARD_MASK_CODE = '''
float Gate=frac(round(Mask.r*255.0)*0.618034+Random);
return Winter>Gate && LEAF>0.5 ? 0.0 : Surface;
'''
ORCHARD_MASK_CODE = '''
if (LEAF<0.5 && (Flags.y>0.5 || Mask.r<0.12))
{
    // Fruit and stalks go together even on a fully leafed-out spring tree.
    float FruitGate=0.6*frac(Pivot.z*0.137+Random);
    return max(Winter,Growth.x)>FruitGate ? 0.0 : Surface;
}
'''

# On the wind tree keep a few dry leaves along selected outer shoots. Only the authored wood takes frost.
WIND_MASK_CODE = '''
[branch] if (Loss<=0.0 || (Growth.x<=0.0 && LEAF<0.5))
{
    return Surface;
}
float2 Axis=normalize(End.xy-Pivot.xy+float2(0.0001,0.0));
float3 V=Local-Pivot;
float Along=dot(V.xy,Axis);
float Across=dot(V.xy,float2(-Axis.y,Axis.x));
float H=frac(sin(dot(floor(Pivot),float3(31.1,19.9,73.5)))*43758.5453);
float Bough=frac(H*31.0+Random);
[branch] if (Growth.x>0.0)
{
    if (Pivot.z<30.0) return Surface;
    // The leaf gate below keeps a fraction saturate(1+Bough-2*sqrt(Loss))
    // of this limb's sprays. Trim bare ends back inside the crown while
    // keeping the central fork and the wood supporting dense fans.
    float Fans=saturate(1.0+Bough-2.0*sqrt(Loss));
    float Reach=lerp(200.0,115.0,smoothstep(515.0,660.0,Pivot.z));
    float Limit=lerp(1.60,lerp(0.34,0.94,smoothstep(0.0,0.36,Fans)),smoothstep(0.0,0.32,Loss));
    // Cut stray cards along with the wood, leaving a leaf length past the tip.
    float Overhang=14.0*LEAF;
    if (length(V.xy)>Reach*Limit+Overhang || abs(Across)>52.0*Limit+Overhang) return 0.0;
    if (LEAF<0.5) return Surface;
}
else
{
    float Tip=lerp(100.0,155.0,frac(H*17.0));
    float3 D=float3(Along-Tip,Across,V.z-0.13*Along);
    float Keep=(H<0.18 && dot(D,D)<100.0)?1.0:0.0;
    if (Loss>=1.0 || Keep>0.0) return Surface*Keep;
}
// Hundreds of leaves overlap on a wind bough. Thin its sprays progressively in rest space
// so the last boughs lose density too, even when their wood is still moving with the ease.
float Spray=frac(52.982*frac(dot(floor(V/14.0),float3(0.06711,0.00584,0.03371))+Bough));
float Gate=0.5*(Bough+Spray);
return Loss>Gate*Gate ? 0.0 : Surface;
'''
# The wind tree carries 84 almost horizontal spokes up a straight leader. Lower the leader and bend it
# off centre above the first fork. Move the roots of the limbs with it, then raise the lower scaffolds
# and spread the higher ones out into a rounded crown. All vertices on a limb share its authored frame.
LIFT_CODE = '''
Scale=1.0;
// As thinning exposes the spokes, lift the sprays into the same branching
// habit as the winter tree. Open crowns need less lift. Keep live limbs.
bool Spring=Growth.x>0.0;
float Lift=saturate(Spring?Loss*1.6:Loss);
float3 A=End-Pivot; A.z=0.0;
bool Trunk=Pivot.z<30.0||dot(A,A)<1e-4;
float3 Root=Trunk?Local:Pivot;
float Height=saturate((Root.z-175.0)/530.0);
float Fork=smoothstep(0.0,0.65,Height);
float3 Bend=float3(85.0*Fork-36.0*Height,38.0*sin(Height*5.0)*Fork,-150.0*Height);
if (Spring) Bend.z*=0.50;
float3 Target=Root+Bend;
[branch] if (!Trunk)
{
    float H=frac(sin(dot(floor(End*0.5),float3(12.9898,78.233,37.719))+Random*97.0)*43758.5453);
    float Reach=frac(H*23.0);
    float Angle=lerp(0.40,0.98,H)-0.24*Height;
    float3 K=normalize(cross(A,float3(0.0,0.0,1.0)));
    float3 V=Local-Pivot;
    // Crimp the few surviving leaf fans around the shoot and turn down their edges.
    float Side=dot(V,K);
    if (!Spring) V-=LEAF*(K*Side*0.48+float3(0,0,0.055*min(Side*Side,100.0)));
    float C=cos(Angle); float S=sin(Angle);
    float3 Raised=V*C+cross(K,V)*S+K*dot(K,V)*(1.0-C);
    float Span=saturate(length(V.xy)/180.0);
    Raised.xy*=lerp(1.45,1.95,Reach);
    Raised+=K*(Span*Span*lerp(-52.0,52.0,frac(H*7.0)));
    Raised.z=Raised.z*lerp(1.42,1.0,Height)+Span*Span*48.0;
    // Turn the tips back toward the sky as they leave the limb. The centreline stays put.
    float Shoot=saturate(abs(Side)/65.0);
    Raised.z+=Shoot*Shoot*lerp(9.0,16.0,Reach);
    // Prune entire spokes, including their wind motion, to let the main forks show through.
    float Retain=Spring?1.0:step(0.52,frac(H*41.0));
    Scale=lerp(1.0,Retain,Lift);
    Target+=Raised*Retain;
}
return lerp(Local,Target,Lift);
'''
# The orchard mesh ends in a single taper above its six scaffolds. Bend that leader into the
# crown and open the outer shoots above the crotch. The lowest 260 cm stay at their rest positions.
ORCHARD_CODE = '''
Scale=1.0;
float T=saturate((Local.z-260.0)/420.0);
float3 Bend=float3(90.0*T*T,48.0*sin(5.0*T)*T,-136.0*T);
[branch] if (Pivot.z>30.0)
{
    // The bare orchard exposes a gap. Twig roots lie on the straight chord of each curved limb.
    // Match its authored azimuth to the six tip offsets (cm) in yaraq-apple-tree and seat the
    // root rings (4.2 cm radius) on the arc, leaving the limb and the outer shoots in place.
    float2 A=(End.xy-Pivot.xy)*0.01;
    float3 Tip=A.x>0.0 ?
        (A.y<0.0 ? float3(89.5,-221.5,313.5) : A.y<0.5 ? float3(258.6,48.7,274.7) : float3(146.5,223.5,349.2)) :
        (A.y<0.0 ? float3(-99.4,-260.0,383.8) : A.y<0.5 ? float3(-256.7,28.0,304.2) : float3(-168.0,205.6,385.7));
    float3 V=Local-Pivot;
    float U=dot(V,Tip)/dot(Tip,Tip);
    float3 Radial=V-U*Tip;
    float Root=(U>0.34 && U<0.92 && dot(Radial,Radial)<36.0)?1.0:0.0;
    float3 Seat=float3(A.y*17.5,-A.x*17.5,-24.0)*(4.0*U*(1.0-U)*Root);
    Bend=Seat+float3(V.xy+Seat.xy,0.0)*0.18*saturate((Local.z+Seat.z-260.0)/420.0);
    // Roll the outer shoots up and a little across the limb, clear of the seated roots.
    float Shoot=saturate((length(Radial)-35.0)/80.0);
    Bend+=float3(-A.y*9.0,A.x*9.0,16.0)*Shoot*Shoot;
}
return Local+Bend*saturate(Winter);
'''
BOUGH_LIFT_TARGET = 'Winter bough lift'
LIFTED_BROADLEAF = ('temperate-wind-broadleaf',)
BARE_OFFSET_CODE = 'return Winter>0.0?Target-Position+Offset*Scale:Offset;'
SPRING_COLOUR = '''
[branch] if (Growth.x>0.0)
{
    return AcSpringLeaf(Surface,Growth,Local,LEAF,TRANSMISSION);
}
'''
# Blossom opens over the apple's pale leaf cards. Suppress transmitted lime
# in the sheltered interior, keeping the tips sunlit and the wood visible.
SPRING_ORCHARD = '''
[branch] if (Growth.x>0.0)
{
    if (LEAF < 0.5)
    {
        float3 Wood=Surface*1.35+float3(0.042,0.024,0.012);
        return lerp(Surface,Wood,Growth.x*(1.0-TRANSMISSION));
    }
    float3 Young=AcSpringLeaf(Surface,Growth,Local,1.0,TRANSMISSION);
    float3 Radius=(Local-float3(0,26.6,564))/float3(413,413,245);
    float Exposed=smoothstep(0.35,0.99,length(Radius));
    float Shade=lerp(0.48,0.93,Exposed)*lerp(1.0,0.58,TRANSMISSION);
    return Young*lerp(1.0,float3(0.78,0.93,1.12)*Shade,Growth.x);
}
'''
# Upper edges of the limbs take a narrow line of frost. The residual leaves stay dark on both sides.
BARE_CODE = '''\
float3 N=normalize(Normal);
float V=frac(sin(dot(floor(Local/24.0),float3(12.9898,78.233,37.719)))*43758.5453);
float3 Dead=float3(0.095,0.045,0.018)*lerp(0.68,1.24,V);
float Snow=smoothstep(0.24,0.60,N.z)*smoothstep(45.0,110.0,Local.z);
float3 Bark=lerp(Surface,float3(0.82,0.88,0.94),Snow*lerp(0.83,1.0,V));
return lerp(Surface,lerp(Bark,Dead,LEAF),saturate(Winter));
'''
BARE_TRANSMISSION_CODE = '''\
return lerp(Surface,float3(0.018,0.008,0.003),saturate(Winter)*LEAF);
'''
TWIG_THIN = '0.16'
BOUGH_DROP = '0.68'
# The authored bough frame each tree family's wind reads (local centimetres).
BOUGH_FRAMES = (('Branch pivot in centimetres', 'Branch rest direction endpoint'),
                ('Authored bough root in centimetres', 'Authored bough rest direction'))
TREE_WEIGHT = 'Winter tree weight'
TWIG_TARGET = 'Winter twig target'
BARE_OFFSET = 'Winter bare crown offset'
BARE_HELPER = 'Winter bare crown helper'
# Earlier passes, removed on a rebuild: the even thinning (55% of 30 cm cells folded onto their centre) and the
# first wind-broadleaf thinning (68% of boughs).
THINNING = 'Winter even crown thinning'
THINNING_CELL = 'Winter thinning cell centre'

# The bloom colours temperate_flower_lods.py classifies (violet petals, gold petals), as ratios so they hold
# whether the vertex colour reads linear or sRGB. Bark and leaves fail both. Each bough's blooms go once the
# season's eased weight passes that bough's own gate, so a bush sheds them across the toggle rather than all at its
# midpoint (ADR 0062 section 8); at weight 1 every gate is passed, the same blooms as on ground over half cover.
BLOOM_CODE = '''
float3 C=Color.rgb;
float Violet=step(0.08,C.b)*step(C.g*1.5,C.r)*step(C.g*1.5,C.b);
float Gold=step(0.25,C.r)*step(C.g,C.r)*step(C.b,C.r*0.5)*step(C.b*1.5,C.g);
float Gate=frac(sin(dot(floor(Pivot.xy*10.0),float2(12.9898,78.233)))*43758.5453);
float Cull=saturate(Violet+Gold)*(Cover>0.5?1.0:0.0)*(saturate(Season)>Gate?1.0:0.0);
return lerp(Offset,Pivot-Position,Cull);
'''

DORMANCY_CODE = '''
float Winter=saturate(Season*Cover);
float Leaf=step(Color.r+0.001,Color.g);
float L=dot(Surface,float3(0.2126,0.7152,0.0722));
return lerp(Surface,L*float3(1.20,0.98,0.66),Winter*Leaf*0.6);
'''


# Ferns die back in winter. A biome clump carries its winter cover in HISM float 4 and its role in custom primitive
# data 1 (ACBD-HISM-v3, EAcBiomeWinterRole, a fern is a herb); the scenery world fern carries it in float 2 like the
# trees, and reads no role. Cull in the mask because hill ferns have wind offsets disabled. The remaining
# fronds take frost on their upper parts and settle to 60% height where the wind budget allows offsets.
FERN_WEIGHT_CODE = 'return saturate(Season*(Role>0.5?Clump:Scenery));'
FERN_COLOR_CODE = '''
float W=saturate(Winter);
float L=dot(Surface,float3(0.2126,0.7152,0.0722));
float3 Dead=lerp(L*float3(1.55,1.18,0.70),float3(0.20,0.15,0.09),0.45);
float Height=dot(Position-Origin,normalize(UpPoint-Origin));
float Frost=smoothstep(5.0,26.0,Height)*0.72;
return lerp(Surface,lerp(Dead,float3(0.74,0.77,0.82),Frost),W*0.92);
'''
FERN_OFFSET_CODE = '''
float W=saturate(Winter);
float3 Axis=normalize(UpPoint-Origin);
float Height=dot(Position-Origin,Axis);
return Offset*(1.0-W)-Axis*(Height*0.4*W);
'''


def strip_winter_fern(material):
    """Remove any earlier fern dieback, restoring the colour and offset it wrapped."""
    mel = unreal.MaterialEditingLibrary
    mask = find_custom(material, FERN_DIEBACK + ' mask')
    if mask is not None:
        mel.delete_material_expression(material, mask)
        material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_OPAQUE)
    for prop, description in ((unreal.MaterialProperty.MP_BASE_COLOR, FERN_DIEBACK),
                              (unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET, FERN_DIEBACK + ' offset')):
        node = find_custom(material, description)
        if node is None:
            continue
        if mel.get_material_property_input_node(material, prop) != node:
            raise RuntimeError('%s has a detached %s; rebuild it' % (material.get_name(), description))
        inputs = pins(material, node)
        key = 'Surface' if prop == unreal.MaterialProperty.MP_BASE_COLOR else 'Offset'
        found = mel.get_input_node_output_name_for_material_expression(node, inputs[key])
        if isinstance(found, tuple):
            ok, output = found if isinstance(found[0], bool) else (found[1], found[0])
            output = output if ok else ''
        else:
            output = found or ''
        assert mel.connect_material_property(inputs[key], str(output), prop)
        mel.delete_material_expression(material, node)
    for node in list(mel.get_material_expressions(material)):
        if node.get_editor_property('desc') == FERN_HELPER or (
                isinstance(node, unreal.MaterialExpressionCustom)
                and node.get_editor_property('description') == FERN_DIEBACK + ' weight'):
            mel.delete_material_expression(material, node)


def winter_fern(material):
    """Fern dieback (FERN_*_CODE): rebuilt from scratch on every run."""
    mel = unreal.MaterialEditingLibrary
    strip_winter_fern(material)

    def helper(cls, x, y):
        node = mel.create_material_expression(material, cls, x, y)
        node.set_editor_property('desc', FERN_HELPER)
        return node

    season = helper(unreal.MaterialExpressionCollectionParameter, 2600, 1700)
    season.set_editor_property('collection', unreal.load_asset(WORLD_MPC))
    season.set_editor_property('parameter_name', 'SeasonWinter')
    clump = helper(unreal.MaterialExpressionPerInstanceCustomData, 2600, 1780)
    clump.set_editor_property('data_index', 4)
    clump.set_editor_property('const_default_value', 1.0)
    scenery = helper(unreal.MaterialExpressionPerInstanceCustomData, 2600, 1860)
    scenery.set_editor_property('data_index', COVER_INDEX)
    scenery.set_editor_property('const_default_value', 0.0)
    role = helper(unreal.MaterialExpressionScalarParameter, 2600, 1940)
    role.set_editor_property('parameter_name', 'BiomeWinterRole')
    role.set_editor_property('default_value', 0.0)
    role.set_editor_property('use_custom_primitive_data', True)
    role.set_editor_property('primitive_data_index', 1)
    weight = custom_node(material, FERN_DIEBACK + ' weight', FERN_WEIGHT_CODE,
                         [('Season', season, ''), ('Clump', clump, ''), ('Scenery', scenery, ''), ('Role', role, '')],
                         unreal.CustomMaterialOutputType.CMOT_FLOAT1, 2900, 1700)
    position = helper(unreal.MaterialExpressionWorldPosition, 2600, 2020)
    position.set_editor_property('world_position_shader_offset',
                                 unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    zero = helper(unreal.MaterialExpressionConstant3Vector, 2400, 2100)
    up = helper(unreal.MaterialExpressionConstant3Vector, 2400, 2180)
    up.set_editor_property('constant', unreal.LinearColor(0.0, 0.0, 100.0, 0.0))
    origin = instance_position(material, zero, True, 2600, 2100)
    origin.set_editor_property('desc', FERN_HELPER)
    up_point = instance_position(material, up, True, 2600, 2180)
    up_point.set_editor_property('desc', FERN_HELPER)
    random = helper(unreal.MaterialExpressionPerInstanceRandom, 2600, 2260)
    source, output = root_input(material, unreal.MaterialProperty.MP_BASE_COLOR)
    color = custom_node(material, FERN_DIEBACK, FERN_COLOR_CODE,
                        [('Surface', source, output), ('Winter', weight, ''), ('Position', position, ''),
                         ('Origin', origin, ''), ('UpPoint', up_point, '')],
                        unreal.CustomMaterialOutputType.CMOT_FLOAT3, 3300, 1500)
    assert mel.connect_material_property(color, '', unreal.MaterialProperty.MP_BASE_COLOR)
    source, output = root_input(material, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    offset = custom_node(material, FERN_DIEBACK + ' offset', FERN_OFFSET_CODE,
                         [('Offset', source, output), ('Winter', weight, ''), ('Position', position, ''),
                          ('Origin', origin, ''), ('UpPoint', up_point, '')],
                         unreal.CustomMaterialOutputType.CMOT_FLOAT3, 3300, 1900)
    assert mel.connect_material_property(offset, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    if material.get_editor_property('blend_mode') != unreal.BlendMode.BLEND_OPAQUE:
        raise RuntimeError('Expected an opaque fern before winter dieback')
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    mask = custom_node(material, FERN_DIEBACK + ' mask',
                        'return (Role>0.5?Clump:Scenery)>0.5 && Random<0.7*saturate(Season) ? 0.0 : 1.0;',
                        [('Season', season, ''), ('Clump', clump, ''), ('Scenery', scenery, ''),
                         ('Role', role, ''), ('Random', random, '')],
                       unreal.CustomMaterialOutputType.CMOT_FLOAT1, 3300, 2100)
    assert mel.connect_material_property(mask, '', unreal.MaterialProperty.MP_OPACITY_MASK)


def find_custom(material, description):
    for node in unreal.MaterialEditingLibrary.get_material_expressions(material):
        if (isinstance(node, unreal.MaterialExpressionCustom)
                and node.get_editor_property('description') == description):
            return node
    return None


def custom_node(material, description, code, bindings, kind, x, y):
    mel = unreal.MaterialEditingLibrary
    node = mel.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property('description', description)
    node.set_editor_property('output_type', kind)
    pins = []
    for name, _, _ in bindings:
        pin = unreal.CustomInput()
        pin.set_editor_property('input_name', name)
        pins.append(pin)
    node.set_editor_property('inputs', pins)
    node.set_editor_property('code', code)
    for name, source, output in bindings:
        if not mel.connect_material_expressions(source, output, node, name):
            raise RuntimeError('Cannot bind %s: %s' % (description, name))
    return node


def season_inputs(material, x, y):
    """The season weight and the instance's winter cover, shared by every response in the material."""
    mel = unreal.MaterialEditingLibrary
    season = cover = None
    for node in mel.get_material_expressions(material):
        if (isinstance(node, unreal.MaterialExpressionCollectionParameter)
                and str(node.get_editor_property('parameter_name')) == 'SeasonWinter'):
            season = node
        elif (isinstance(node, unreal.MaterialExpressionPerInstanceCustomData)
                and node.get_editor_property('data_index') == COVER_INDEX):
            cover = node
    if season is None:
        season = mel.create_material_expression(material, unreal.MaterialExpressionCollectionParameter, x, y)
        season.set_editor_property('collection', unreal.load_asset(WORLD_MPC))
        season.set_editor_property('parameter_name', 'SeasonWinter')
    if cover is None:
        cover = mel.create_material_expression(material, unreal.MaterialExpressionPerInstanceCustomData, x, y + 80)
        cover.set_editor_property('data_index', COVER_INDEX)
        cover.set_editor_property('const_default_value', 0.0)
    return season, cover


def root_input(material, prop):
    mel = unreal.MaterialEditingLibrary
    node = mel.get_material_property_input_node(material, prop)
    if node is None:
        raise RuntimeError('%s has no %s input' % (material.get_name(), prop))
    return node, mel.get_material_property_input_node_output_name(material, prop)


def offset_inputs(material):
    """The world pivot and position the tree or bush WPO node already reads."""
    mel = unreal.MaterialEditingLibrary
    offset, _ = root_input(material, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    inputs = dict(zip(mel.get_material_expression_input_names(offset),
                      mel.get_inputs_for_material_expression(material, offset)))
    if not inputs.get('Pivot') or not inputs.get('Position'):
        raise RuntimeError(material.get_name() + ' WPO does not read a branch pivot and position')
    return inputs['Pivot'], inputs['Position']


def instance_position(material, source, to_world, x, y):
    """source transformed between instance space and absolute world space."""
    space = unreal.MaterialPositionTransformSource
    node = unreal.MaterialEditingLibrary.create_material_expression(
        material, unreal.MaterialExpressionTransformPosition, x, y)
    node.set_editor_property('transform_source_type',
                             space.TRANSFORMPOSSOURCE_INSTANCE if to_world else space.TRANSFORMPOSSOURCE_WORLD)
    node.set_editor_property('transform_type',
                             space.TRANSFORMPOSSOURCE_WORLD if to_world else space.TRANSFORMPOSSOURCE_INSTANCE)
    if not unreal.MaterialEditingLibrary.connect_material_expressions(source, '', node, ''):
        raise RuntimeError('Cannot transform a position in ' + material.get_name())
    return node


def spring_growth(material, species):
    """One instance-space root per tree, also valid for a standalone placement."""
    code = f'return AcSpringCrown(Spring,Root+Origin,Variation,AC_SPRING_SPECIES_{species});'
    growth = find_custom(material, SPRING_GROWTH)
    if growth is None:
        def create(cls, x, y):
            return unreal.MaterialEditingLibrary.create_material_expression(material, cls, x, y)

        spring = create(unreal.MaterialExpressionCollectionParameter, 2200, 2600)
        spring.set_editor_property('collection', unreal.load_asset(WORLD_MPC))
        spring.set_editor_property('parameter_name', 'SeasonSpring')
        zero = create(unreal.MaterialExpressionConstant3Vector, 2000, 2700)
        zero.set_editor_property('constant', unreal.LinearColor(0.0, 0.0, 0.0, 0.0))
        root = instance_position(material, zero, True, 2200, 2700)
        origin = precision_field.add_world_origin_cm(create, WORLD_MPC, 2200, 2800)
        variation = create(unreal.MaterialExpressionPerInstanceRandom, 2200, 2900)
        growth = custom_node(material, SPRING_GROWTH, code,
                             [('Spring', spring, ''), ('Root', root, ''), ('Origin', origin, ''),
                              ('Variation', variation, '')], unreal.CustomMaterialOutputType.CMOT_FLOAT3, 2500, 2600)
    else:
        growth.set_editor_property('code', code)
    growth.set_editor_property('include_file_paths', [SPRING_INCLUDE])
    return growth


def _fir_tips(material):
    growth = spring_growth(material, 'CONIFER')
    code = 'return AcSpringFirTip(Growth,Spray.y);'
    tip = find_custom(material, FIR_TIP)
    if tip is None:
        spray = unreal.MaterialEditingLibrary.create_material_expression(
            material, unreal.MaterialExpressionTextureCoordinate, 2750, 2700)
        tip = custom_node(material, FIR_TIP, code, [('Growth', growth, ''), ('Spray', spray, '')],
                          unreal.CustomMaterialOutputType.CMOT_FLOAT2, 3000, 2600)
    else:
        tip.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT2)
        tip.set_editor_property('code', code)
    tip.set_editor_property('include_file_paths', [SPRING_INCLUDE])
    return tip


def dust_conifer(material, sky=True):
    """Sky-exposed needle dusting on base and transmission colour. Without a sky bake, the card's world normal
    stands in for its exposure and every texel of the (leaf-only) master is a needle."""
    weight = (DUSTING_WEIGHT.replace('NEEDLE', 'step(Color.r,Color.g)' if sky else '1.0')
              .replace('EXPOSED', SKY_EXPOSURE if sky else NORMAL_EXPOSURE))
    dust = _dusting_colour(material, sky, weight + DUSTING_CODE)
    mel = unreal.MaterialEditingLibrary
    # Share the exact mask with colour, without pulling the base colour graph into the normal path.
    inputs = {str(name): source for name, source in zip(mel.get_material_expression_input_names(dust),
                                                       mel.get_inputs_for_material_expression(material, dust))
              if str(name) not in ('Surface', 'Tip')}

    def rest_position():
        # Sample before wind displacement so the facets stay on the moving needles.
        def create(cls, x, y):
            node = mel.create_material_expression(material, cls, x, y)
            if cls == unreal.MaterialExpressionWorldPosition:
                node.set_editor_property('world_position_shader_offset',
                                         unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
            return node

        return precision_field.add_world_position_cm(create, WORLD_MPC, 2600, 1520)

    apply_surface_glints(material, rest_position, weight, inputs)


def _dusting_colour(material, sky, code):
    mel = unreal.MaterialEditingLibrary

    def shader(transmission):
        return code.replace('Gain', '0.55' if transmission else '1.0').replace(
            'Transmission', '1.0' if transmission else '0.0')

    tip = _fir_tips(material)
    existing = find_custom(material, DUSTING)
    if existing is not None:
        for transmission, node in enumerate((existing, find_custom(material, DUSTING + ' transmission'))):
            if 'Tip' not in pins(material, node):
                pin = unreal.CustomInput()
                pin.set_editor_property('input_name', 'Tip')
                node.set_editor_property('inputs', list(node.get_editor_property('inputs')) + [pin])
                if not mel.connect_material_expressions(tip, '', node, 'Tip'):
                    raise RuntimeError(material.get_name() + ' cannot bind fir tips')
            node.set_editor_property('include_file_paths', [SNOW_SHADING_INCLUDE, SPRING_INCLUDE])
            node.set_editor_property('code', shader(transmission))
        return existing
    season, cover = season_inputs(material, 2600, 900)
    color = mel.create_material_expression(material, unreal.MaterialExpressionVertexColor, 2600, 1060)
    if sky:
        exposure = mel.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate, 2600, 1140)
        exposure.set_editor_property('coordinate_index', 3)
    else:
        exposure = mel.create_material_expression(material, unreal.MaterialExpressionVertexNormalWS, 2600, 1140)
    pivot = mel.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate, 2600, 1220)
    pivot.set_editor_property('coordinate_index', 1)
    for prop, description, transmission, y in (
            (unreal.MaterialProperty.MP_BASE_COLOR, DUSTING, False, 700),
            (unreal.MaterialProperty.MP_SUBSURFACE_COLOR, DUSTING + ' transmission', True, 820)):
        source, output = root_input(material, prop)
        node = custom_node(material, description, shader(transmission),
                       [('Surface', source, output), ('Color', color, ''), ('Sky', exposure, ''),
                        ('Pivot', pivot, ''), ('Season', season, ''), ('Cover', cover, ''), ('Tip', tip, '')],
                       unreal.CustomMaterialOutputType.CMOT_FLOAT3, 2900, y)
        node.set_editor_property('include_file_paths', [SNOW_SHADING_INCLUDE, SPRING_INCLUDE])
        assert mel.connect_material_property(node, '', prop)
    return find_custom(material, DUSTING)


def unwrap_offset(material, descriptions):
    """The world position offset under our crown node (any of descriptions), removing that node."""
    mel = unreal.MaterialEditingLibrary
    offset, output = root_input(material, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    for description in descriptions:
        node = find_custom(material, description)
        if node is None:
            continue
        if node != offset:
            raise RuntimeError('%s has a detached %s; rebuild it' % (material.get_name(), description))
        inputs = pins(material, node)
        offset, output = inputs['Offset'], ''
        mel.delete_material_expression(material, node)
        if isinstance(inputs.get('Centre'), unreal.MaterialExpressionTransformPosition):
            mel.delete_material_expression(material, inputs['Centre'])
    cell = find_custom(material, THINNING_CELL)
    if cell is not None:
        mel.delete_material_expression(material, cell)
    return offset, output


def pins(material, node):
    mel = unreal.MaterialEditingLibrary
    return dict(zip([str(name) for name in mel.get_material_expression_input_names(node)],
                    mel.get_inputs_for_material_expression(material, node)))


def strip_bare_broadleaf(material):
    """Remove any earlier bare-crown response, restoring the colour, transmission and offset it wrapped."""
    mel = unreal.MaterialEditingLibrary
    deleted = set()

    def delete(node):
        if node is not None and node.get_name() not in deleted:
            deleted.add(node.get_name())
            mel.delete_material_expression(material, node)

    for prop, description in ((unreal.MaterialProperty.MP_BASE_COLOR, BARE_CROWN),
                              (unreal.MaterialProperty.MP_SUBSURFACE_COLOR, BARE_CROWN + ' transmission'),
                              (unreal.MaterialProperty.MP_OPACITY_MASK, LEGACY_LACE),
                              (unreal.MaterialProperty.MP_OPACITY_MASK, CROWN_MASK)):
        node = find_custom(material, description)
        if node is None:
            continue
        if mel.get_material_property_input_node(material, prop) != node:
            raise RuntimeError('%s has a detached %s; rebuild it' % (material.get_name(), description))
        inputs = pins(material, node)
        surface = inputs['Surface']
        if surface.get_editor_property('desc') == BARE_HELPER:
            # The mask's own full-opacity constant: the master was opaque before it.
            material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_OPAQUE)
            delete(node)
            continue
        found = mel.get_input_node_output_name_for_material_expression(node, surface)
        if isinstance(found, tuple):
            ok, output = found if isinstance(found[0], bool) else (found[1], found[0])
            output = output if ok else ''
        else:
            output = found or ''
        assert mel.connect_material_property(surface, str(output), prop)
        # The first pass made its own leaf mask and positions (untagged); this one tags its helpers.
        for name in ('Mask', 'Local'):
            helper = inputs.get(name)
            if helper is None or helper.get_name() in deleted or helper.get_editor_property('desc'):
                continue
            if name == 'Local':
                for source in mel.get_inputs_for_material_expression(material, helper):
                    if isinstance(source, unreal.MaterialExpressionWorldPosition):
                        delete(source)
            delete(helper)
        delete(node)
    offset, output = unwrap_offset(material, (LEGACY_THINNING, THINNING, BARE_OFFSET))
    assert mel.connect_material_property(offset, output, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    for node in list(mel.get_material_expressions(material)):
        if (node.get_editor_property('desc') == BARE_HELPER or
                (isinstance(node, unreal.MaterialExpressionCustom) and
                 node.get_editor_property('description') in (TWIG_TARGET, TREE_WEIGHT, BOUGH_LIFT_TARGET))):
            delete(node)


def bough_frame(material):
    """The local-centimetre pivot and rest-direction endpoint of the bough each vertex hangs from."""
    for pivot_name, end_name in BOUGH_FRAMES:
        pivot, end = find_custom(material, pivot_name), find_custom(material, end_name)
        if pivot is not None and end is not None:
            return pivot, end
    raise RuntimeError(material.get_name() + ' has no authored bough frame')


def bare_broadleaf(material, leaf, lift=False, orchard=False, palette=None):
    """Mask leaf cards or fold foliage onto its bough. Rebuild from the original graph on each run."""
    mel = unreal.MaterialEditingLibrary
    strip_bare_broadleaf(material)
    mask_code = LEAF_MASKS[leaf]
    season, cover = season_inputs(material, 2600, 1700)

    def helper(cls, x, y):
        node = mel.create_material_expression(material, cls, x, y)
        node.set_editor_property('desc', BARE_HELPER)
        return node

    static = helper(unreal.MaterialExpressionScalarParameter, 2600, 1780)
    static.set_editor_property('parameter_name', 'WinterAffinity')
    static.set_editor_property('default_value', 0.0)
    static.set_editor_property('use_custom_primitive_data', True)
    static.set_editor_property('primitive_data_index', STATIC_AFFINITY_INDEX)
    weight = custom_node(material, TREE_WEIGHT, TREE_WEIGHT_CODE,
                         [('Season', season, ''), ('Instance', cover, ''), ('Static', static, '')],
                         unreal.CustomMaterialOutputType.CMOT_FLOAT1, 2900, 1700)
    growth = spring_growth(material, 'APPLE' if orchard else 'BROADLEAF')
    # Only thinning and spray shape are shared. Bark, frost and orchard geometry stay separate.
    # The wind tree stacks hundreds of leaves per limb. Leave gaps between sprays.
    thinning = 'return max(Winter,1.14*Growth.z);' if lift else 'return max(Winter,Growth.z);'
    loss = custom_node(material, 'Seasonal leaf thinning', thinning,
                       [('Winter', weight, ''), ('Growth', growth, '')],
                       unreal.CustomMaterialOutputType.CMOT_FLOAT1, 3110, 1800)
    loss.set_editor_property('desc', BARE_HELPER)
    mask = helper(unreal.MaterialExpressionVertexColor if leaf == 'vertex'
                  else unreal.MaterialExpressionTextureCoordinate, 2600, 1860)
    position = helper(unreal.MaterialExpressionWorldPosition, 2600, 1940)
    position.set_editor_property('world_position_shader_offset',
                                 unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    local = instance_position(material, position, False, 2750, 1940)
    local.set_editor_property('desc', BARE_HELPER)
    normal = helper(unreal.MaterialExpressionVertexNormalWS, 2600, 2180)
    random = helper(unreal.MaterialExpressionPerInstanceRandom, 2600, 2020)

    def fill(code):
        return code.replace('LEAF', mask_code).replace('THIN', TWIG_THIN).replace('DROP', BOUGH_DROP)

    pigment = SPRING_ORCHARD if orchard else SPRING_COLOUR
    colour_inputs = []
    if palette:
        variant = helper(unreal.MaterialExpressionScalarParameter, 2850, 1490)
        variant.set_editor_property('parameter_name', 'SpringPalette')
        variant.set_editor_property('default_value', 0.0)
        variant.set_editor_property('use_custom_primitive_data', True)
        variant.set_editor_property('primitive_data_index', SPRING_PALETTE_INDEX)
        colour_inputs = [('Variant', variant, ''), ('Variation', random, '')]
        colours = ','.join(f'float3{colour}' for colour in palette)
        pigment = ('Surface=AcSpringPalette(Surface,Growth,Local,LEAF,TRANSMISSION,Variant,Variation,'
                   f'{colours});\n')
    for prop, description, code, transmission, y in (
            (unreal.MaterialProperty.MP_BASE_COLOR, BARE_CROWN, BARE_CODE, '0.0', 1500),
            (unreal.MaterialProperty.MP_SUBSURFACE_COLOR, BARE_CROWN + ' transmission',
             BARE_TRANSMISSION_CODE, '1.0', 1600)):
        source, output = root_input(material, prop)
        node = custom_node(material, description, fill(pigment.replace('TRANSMISSION', transmission) + code),
                           [('Surface', source, output), ('Mask', mask, ''), ('Local', local, ''),
                            ('Winter', weight, ''), ('Normal', normal, ''), ('Growth', growth, '')] + colour_inputs,
                           unreal.CustomMaterialOutputType.CMOT_FLOAT3, 3300, y)
        node.set_editor_property('include_file_paths', [SPRING_INCLUDE])
        assert mel.connect_material_property(node, '', prop)

    if leaf == 'vertex':
        if material.get_editor_property('blend_mode') == unreal.BlendMode.BLEND_OPAQUE:
            source, output = helper(unreal.MaterialExpressionConstant, 3100, 2300), ''
            source.set_editor_property('r', 1.0)
            material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
        else:
            source, output = root_input(material, unreal.MaterialProperty.MP_OPACITY_MASK)
        bindings = [('Surface', source, output), ('Mask', mask, ''), ('Loss' if lift else 'Winter', loss, ''),
                    ('Random', random, '')]
        code = fill(WIND_MASK_CODE if lift else CARD_MASK_CODE)
        if lift:
            pivot, end = bough_frame(material)
            bindings.extend([('Local', local, ''), ('Pivot', pivot, ''), ('End', end, ''), ('Growth', growth, '')])
        if orchard:
            # UV3.y marks fruit. The separate stalks use dark wood (red 0.085 vs 0.16 for bark).
            flags = helper(unreal.MaterialExpressionTextureCoordinate, 2600, 2340)
            flags.set_editor_property('coordinate_index', 3)
            bindings.extend([('Flags', flags, ''), ('Pivot', bough_frame(material)[0], ''), ('Growth', growth, '')])
            code = fill(ORCHARD_MASK_CODE) + code
        node = custom_node(material, CROWN_MASK, code, bindings,
                           unreal.CustomMaterialOutputType.CMOT_FLOAT1, 3300, 2300)
        assert mel.connect_material_property(node, '', unreal.MaterialProperty.MP_OPACITY_MASK)
        if not (lift or orchard):
            return
    pivot, end = bough_frame(material)
    target_code = ORCHARD_CODE if orchard else LIFT_CODE if lift else TWIG_CODE
    deformation = weight if orchard else loss
    inputs = [('Mask', mask, ''), ('Local', local, ''), ('Loss' if lift else 'Winter', deformation, ''),
              ('Random', random, ''), ('Pivot', pivot, ''), ('End', end, '')]
    if lift:
        inputs.append(('Growth', growth, ''))
    twig = custom_node(material, BOUGH_LIFT_TARGET if lift else TWIG_TARGET, fill(target_code),
                       inputs, unreal.CustomMaterialOutputType.CMOT_FLOAT3, 2900, 2100)
    scale = unreal.CustomOutput()
    scale.set_editor_property('output_name', 'Scale')
    scale.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    twig.set_editor_property('additional_outputs', [scale])
    target = instance_position(material, twig, True, 3100, 2100)
    target.set_editor_property('desc', BARE_HELPER)
    offset, output = root_input(material, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    crown = custom_node(material, BARE_OFFSET, BARE_OFFSET_CODE,
                        [('Offset', offset, output), ('Position', position, ''), ('Target', target, ''),
                         ('Scale', twig, 'Scale'), ('Winter', deformation, '')],
                        unreal.CustomMaterialOutputType.CMOT_FLOAT3, 3300, 1900)
    assert mel.connect_material_property(crown, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)


def cull_blooms(material):
    """Collapse bloom petals onto their bough pivot in winter, and mute the leaves."""
    mel = unreal.MaterialEditingLibrary
    cull = find_custom(material, BLOOM_CULL)
    dormancy = find_custom(material, BUSH_DORMANCY)
    if cull is not None and dormancy is not None:
        cull.set_editor_property('code', BLOOM_CODE)
        for node in mel.get_material_expressions(material):
            if (isinstance(node, unreal.MaterialExpressionCustom)
                    and node.get_editor_property('description').startswith(BUSH_DORMANCY)):
                node.set_editor_property('code', DORMANCY_CODE)
        return
    if cull is not None or dormancy is not None:
        raise RuntimeError(material.get_name() + ' has half a winter bloom response; rebuild it')
    season, cover = season_inputs(material, 2600, 1400)
    color = mel.create_material_expression(material, unreal.MaterialExpressionVertexColor, 2600, 1560)
    pivot, position = offset_inputs(material)
    offset, output = root_input(material, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    node = custom_node(material, BLOOM_CULL, BLOOM_CODE,
                   [('Offset', offset, output), ('Pivot', pivot, ''), ('Position', position, ''),
                    ('Color', color, ''), ('Season', season, ''), ('Cover', cover, '')],
                   unreal.CustomMaterialOutputType.CMOT_FLOAT3, 2900, 1400)
    assert mel.connect_material_property(node, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    for prop, y in ((unreal.MaterialProperty.MP_BASE_COLOR, 1200),
                    (unreal.MaterialProperty.MP_SUBSURFACE_COLOR, 1300)):
        source, output = root_input(material, prop)
        mute = custom_node(material, BUSH_DORMANCY if prop == unreal.MaterialProperty.MP_BASE_COLOR
                       else BUSH_DORMANCY + ' transmission', DORMANCY_CODE,
                       [('Surface', source, output), ('Color', color, ''), ('Season', season, ''),
                        ('Cover', cover, '')], unreal.CustomMaterialOutputType.CMOT_FLOAT3, 2900, y)
        assert mel.connect_material_property(mute, '', prop)


def apply(material, asset):
    """The seasonal response for asset (its catalog slug, or the shared wetland/bent-evergreen leaf master's
    key above), if it has one."""
    if asset in DUSTED_CONIFERS:
        dust_conifer(material)
    elif asset in NORMAL_DUSTED_CONIFERS:
        dust_conifer(material, sky=False)
    elif asset in VERTEX_LEAF_BROADLEAF:
        bare_broadleaf(material, 'vertex', lift=asset in LIFTED_BROADLEAF,
                       orchard=asset == 'yaraq-apple-tree')
    elif asset in UV_LEAF_BROADLEAF:
        bare_broadleaf(material, 'uv', palette=SPRING_PALETTES.get(asset))
    elif asset in LEAF_ONLY_BROADLEAF:
        bare_broadleaf(material, 'all')
    elif asset in BLOOM_BUSHES:
        cull_blooms(material)
    elif asset in FERNS:
        winter_fern(material)
