"""Import the silk chains with PIE stopped. Animated panels follow their native rig."""
import hashlib
import json
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from autumn_birch_material import custom
import authored_roof_weather
import authored_surface_tiers
from material_graph_edit import clear_expressions
import material_weather_intent
import precision_field
from biome_motion_material import world_art_pins
from terrain_splat_season import WORLD_MPC
from temperate_conifer_authored_lods import install
from tree_mesh_import import import_mesh


ROOT = '/Game/Mattekar/Rendition/WorldArt/'
SOURCE = Path(unreal.Paths.project_dir())/'SourceArt'/ROOT.removeprefix('/Game/')


def check(record, path):
    if hashlib.sha256(path.read_bytes()).hexdigest() != record['sha256']:
        raise ValueError('Silk source mismatch ' + str(path))
    return path


def surface(tools, root, name, *, dungeon=False):
    library = unreal.EditorAssetLibrary
    asset = name+'Dungeon' if dungeon else name
    mat = (unreal.load_asset(root+'/'+asset) if library.does_asset_exist(root+'/'+asset)
           else tools.create_asset(asset, root, unreal.Material, unreal.MaterialFactoryNew()))
    clear_expressions(mat)
    screen = name in ('M_SilkScreen', 'M_SilkPassage')
    blend = unreal.BlendMode
    mat.set_editor_property('blend_mode', blend.BLEND_TRANSLUCENT if screen else blend.BLEND_OPAQUE)
    mat.set_editor_property('two_sided', screen)
    if screen:
        # The coarse light volume leaks sunlight onto ceiling veils through stone.
        # In sunless dungeons it preserves the flat fill without the forward pass.
        lighting = unreal.TranslucencyLightingMode
        mat.set_editor_property('translucency_lighting_mode',
                                lighting.TLM_VOLUMETRIC_PER_VERTEX_DIRECTIONAL if dungeon
                                else lighting.TLM_SURFACE_PER_PIXEL_LIGHTING)
        mat.set_editor_property('translucency_pass', unreal.MaterialTranslucencyPass.MTP_BEFORE_DOF)
    mat.set_editor_property('used_with_instanced_static_meshes', True)
    # A dithered fade on the translucent mesh discards entire spans.
    mat.set_editor_property('dithered_lod_transition', not screen)
    mel = unreal.MaterialEditingLibrary
    prop = unreal.MaterialProperty
    scalar = unreal.CustomMaterialOutputType.CMOT_FLOAT1

    def expr(cls, x=0, y=0):
        return mel.create_material_expression(mat, cls, x, y)

    def weather(key):
        param = expr(unreal.MaterialExpressionCollectionParameter)
        param.set_editor_property('collection', unreal.load_asset('/Game/Mattekar/RuntimeContent/MPC_AcWeather'))
        param.set_editor_property('parameter_name', key)
        return param

    def output(node, channel):
        if not mel.connect_material_property(node, '', channel):
            raise RuntimeError('Cannot wire '+str(channel))

    paint = expr(unreal.MaterialExpressionVertexColor)
    uv = expr(unreal.MaterialExpressionTextureCoordinate)
    inputs = [('Silk', paint, ''), ('Thread', uv, '')]
    yarn = """
struct Fibres {
    float hash(float2 p) {
        float3 a = frac(p.xyx*float3(.1031,.1030,.0973));
        a += dot(a,a.yzx+33.33);
        return frac((a.x+a.y)*a.z);
    }
    float noise(float2 p) {
        float2 o = floor(p);
        float2 f = frac(p);
        f = f*f*(3.-2.*f);
        return lerp(lerp(hash(o),hash(o+float2(1,0)),f.x),
                    lerp(hash(o+float2(0,1)),hash(o+1.),f.x),f.y);
    }
    float grain(float2 p) {
        return (noise(p)-.5)*(1.-smoothstep(.38,1.4,max(fwidth(p.x),fwidth(p.y))));
    }
};
Fibres tex;
float Dust = tex.grain(float2(Thread.x*34,Silk.r*17));
float Lint = tex.grain(Thread*float2(143,5));
float3 Strand = float3(.40,.414,.42)*(.41+.53*Silk.r+.31*Dust+.21*Lint);
float3 Tint = lerp(Strand,float3(.45,.51,.55),Silk.g);
float2 Gradient = float2(.05*Lint,.039*Dust)*(1.-Silk.g);
"""
    if name == 'M_SilkPod':
        yarn += """
if (Silk.b > .5) {
    float u = Thread.x;
    float a = Thread.y*6.2831853;
    float2 ring = float2(sin(a),cos(a));
    float2 plane = float2(u*2.,.39*ring.x);
    float2 other = float2(u*2.,.39*ring.y);
    float Wisp = tex.grain(plane*10.+ring.y*3.);
    float Fold = tex.grain(other*float2(14.,8.)+ring.x*3.);
    float Slub = tex.grain(plane*24.+ring.y*11.);
    float Drift = .24*ring.y+.041*ring.x+.038*Wisp+.009*Slub;
    float2 LayerA = float2(plane.x+.47*plane.y+Drift,plane.y+.55*other.y);
    float2 LayerB = float2(plane.x-.24*plane.y+.057*ring.y+.031*Fold,other.y-.46*plane.y);
    float Mat = smoothstep(-.24,.27,Wisp+.48*Fold+.29*Slub);
    float Wrap = lerp(tex.grain(LayerA*float2(111,12)),tex.grain(LayerB*float2(152,9)),Mat);
    float Nap = lerp(tex.grain(LayerB*float2(478,32)),tex.grain(LayerA*float2(714,29)),Mat);
    float Fine = tex.grain(plane*1073.+other*344.);
    float2 Flake = float2(1.73*plane.x+plane.y, .81*other.y-plane.y);
    float Flecks = tex.grain(Flake*float2(84.,89.));
    float Grit = tex.grain((plane+.44*other)*354.);
    float Sheen = tex.grain(float2(plane.x+ring.x*.059-.085*ring.y,plane.y)*float2(243.,26.));
    float Rim = pow(abs(2*u-1),4.);
    float Scale = saturate(.57+.215*Wisp+.16*Fold+.16*Wrap+.24*Nap+.24*Fine-.31*Rim+
                           .15*Slub+.18*Flecks+.23*Grit+.18*Sheen);
    Tint = lerp(float3(.133,.095,.061),float3(.74,.696,.57),Scale);
    Gradient = float2(.16*Wrap+.18*Nap+.19*Grit+.16*Sheen,.16*Fine+.11*Slub+.19*Flecks);
}
"""
    if screen:
        yarn += """
if (Silk.b > .5) {
    float Dirt = tex.grain(Thread*float2(7,3)+Silk.r*17);
    Tint = float3(.32,.33,.34)*(.91+.38*Dirt+.15*Lint);
}
"""
        opacity = yarn.split('float Dust =')[0]+"""
if (Silk.b < .5) return .77;
float2 p = Thread;
float Along = p.x;
float Across = p.y-.5;
float Grain = tex.grain(float2(Along*6,Across*4)+Silk.r*27);
float Fuzz = tex.grain(float2(Along*13,Across*23)+Silk.r*53);
float Warp = Across+.117*Grain+.028*Fuzz;
float Lines = tex.grain(float2(Along*3,Warp*83)+Silk.r*14);
float Threads = tex.grain(float2(Along*7,Warp*187)+Silk.r*69);
float Edge = 1.-smoothstep(.06,.465,abs(Warp));
float Fringe = smoothstep(-.245,.32,Grain+.54*Fuzz);
float Core = 1.-smoothstep(.004,.048,abs(Warp));
return saturate(Edge*(.073+.24*Fringe+.39*Lines+.51*Threads)+.46*Core);
"""
        if name == 'M_SilkPassage':
            # The broad scraps need several independent fibre directions.
            # Vary the separation across each fan, not the entire fan in step.
            opacity = yarn.split('float Dust =')[0]+"""
if (Silk.b < .5) return .77*(1.-smoothstep(.76,1.,Thread.x));
float U = Thread.x;
// Match the continuous taper in Shell.gauze. Let some fibres cross
// the taper instead of gathering them all at the scrap's point.
float Width = (.035+3.86*U*(1.-U))*(.78+.19*sin(6.*U+Silk.r*20.));
float V = (Thread.y-.5)/max(.024,Width);
float Cross = Thread.y-.5;
float Seed = Silk.r*43.;
float Fan = tex.grain(float2(U*4.2,V*5.)+Seed);
float Lint = tex.grain(float2(U*18.,V*31.)-Seed);
float Spread = .31*sin(U*21.+V*41.+Seed*2.+2.*Fan);
float A = .45*V+.79*Cross+.043*Fan+.025*Spread+.044*(U-.5)*(Silk.r-.45);
float B = .68*V+.45*Cross-.057*Spread+.017*Lint+.032*sin(U*6.+Seed+V*5.);
float First = tex.grain(float2(U*7.,A*(73.+17.*Silk.r))+Seed*3.);
float Second = tex.grain(float2(U*12.,B*141.)-Seed);
float Edge = 1.-smoothstep(.035,.46,abs(V+.045*Fan+.033*Lint));
float Fringe = smoothstep(-.31,.33,Fan+.55*Lint+.35*Spread);
float Wisp = 1.-smoothstep(.0,.085,abs(A-.026*Spread));
float Tension = .91+.17*Spread+.08*Fan;
float Fill = .082+.222*Fringe+.15*First+.19*Second;
return saturate(Edge*Fill+.224*Wisp*Tension)*smoothstep(0.,.07,min(U,1.-U));
"""
            # The layered scraps get their fine variation from opacity.
            # Keep just one low-frequency dye field for the whole screen.
            yarn = yarn.split('float Dust =')[0]+"""
float Dye = tex.grain(Thread*float2(7,3)+Silk.r*17);
float3 Tint = Silk.b > .5 ? float3(.32,.33,.34)*(.91+.38*Dye)
                          : float3(.40,.414,.42)*(.41+.53*Silk.r+.24*Dye);
float2 Gradient = 0.;
"""
        output(custom(mat, 'Torn selvedge', opacity, inputs, scalar), prop.MP_OPACITY)
        if dungeon:
            # Preserve the former linear Rec.709 luminance without its blue cast.
            # Scraps and spun threads had different pigments.
            yarn += 'Tint *= (Silk.b > .5 ? 1.56 : 1.67);\n'
    output(custom(mat, 'Spun fibres', yarn+'return Tint;', inputs), prop.MP_BASE_COLOR)
    output(custom(mat, 'Silk fibres', yarn+'return normalize(float3(Gradient,1));', inputs), prop.MP_NORMAL)
    output(custom(mat, 'Dew', 'return lerp(.64+.14*Silk.b,.085,Silk.g);', inputs, scalar), prop.MP_ROUGHNESS)
    output(custom(mat, 'Water glints', 'return .38+.43*Silk.g;', inputs, scalar), prop.MP_SPECULAR)
    if screen or name == 'M_SilkWeb':
        # Fitted arches hang below their pivot and ceiling webs have no
        # vertical rise. The second UV replaces the plant height envelope.
        pins = world_art_pins('M_SilkWeb')
        pin = expr(unreal.MaterialExpressionTextureCoordinate)
        pin.set_editor_property('coordinate_index', 1)
        absolute = precision_field.add_world_position_cm(expr, WORLD_MPC, -900, 0)
        values = []
        for key in ('SpringHz', 'MotionStrength'):
            value = expr(unreal.MaterialExpressionConstant)
            value.set_editor_property('r', pins[key])
            values.append((key, value, ''))
        # A web hung from a building's ceiling (#9010) drifts in still air instead of the weather's wind.
        # UAcVegetationWindDomain::AddCeilingArt finds the primitive data by this parameter's name; every
        # other placement leaves it at 0 and keeps the wind.
        idle, idle_pins = '', []
        if name == 'M_SilkScreen' and not dungeon:
            drift = expr(unreal.MaterialExpressionScalarParameter)
            for key, value in dict(parameter_name='CeilingIdleCm', default_value=0.0,
                                   use_custom_primitive_data=True, primitive_data_index=21).items():
                drift.set_editor_property(key, value)
            idle_pins = [('IdleCm', drift, '')]
            idle = """
[branch] if (IdleCm > 0) {
    float Place = dot(Position.xy, float2(.004,.003));
    return IdleCm*(1-saturate(Reduced))*saturate(Pin.x)*
        float3(AcSilkIdleX(Time,Place),AcSilkIdleY(Time,Place),AcSilkIdleZ(Time,Place));
}"""
        wind = custom(mat, 'Pinned silk spans', idle+"""
float Strength = saturate(length(Wind.xy))*(1-saturate(Reduced))*MotionStrength;
if (Strength < .0001 || Pin.x <= 0) return float3(0,0,0);
float2 Direction = Wind.xy/max(.0001,length(Wind.xy));
float Along = dot(Position.xy,Direction)+PhaseOffset.x;
float Across = dot(Position.xy,float2(-Direction.y,Direction.x))+PhaseOffset.y;
float Storm = smoothstep(.9,1,Strength);
float Phase = AcWindGustFieldPhase(Along,Across,Time,Storm);
float Spring = AcWindSpringGust(Phase,SpringHz,AcWindSpringDamping(SpringHz),.06,
                               AcWindStrongFronts(smoothstep(.2,.9,Strength),Storm));
float Ripple = sin(Time*6.7+.017*Along+.008*Across+1.7*Pin.y);
float Billow = 1.5+3.7*Spring+1.21*sin(Phase)+.77*Ripple;
return Strength*Pin.x*float3(Direction*clamp(Billow,-6.,6.),.64*Ripple+.46*Spring);
""", [('Pin',pin,''), ('Position',absolute,''), ('Time',expr(unreal.MaterialExpressionTime),''),
      ('Wind',weather('BiomeWind'),''), ('PhaseOffset',weather('WindPhaseOffset'),''),
      ('Reduced',weather('BiomeReducedMotion'),''), *values, *idle_pins])
        wind.set_editor_property('include_file_paths', ['/Plugin/AcBridge/Private/AcWindField.ush'] +
                                 (['/Plugin/AcBridge/Private/AcSilkIdle.ush'] if idle else []))
        output(wind, prop.MP_WORLD_POSITION_OFFSET)
    material_weather_intent.clear(mat)
    response = dict(authored_roof_weather.OAK, SurfacePorosity=.59,
                    SurfaceWetDarkeningTarget=.82, SurfaceWetRoughnessTarget=.29)
    authored_roof_weather.compose_exterior(mat, dict(response=response, allow_snow=True))
    mel.recompile_material(mat)
    assert library.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat


def build():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing')
    materials = {}
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    for family in ('SilkWebs', 'SilkPods'):
        source = SOURCE/family
        for path in sorted(source.glob('*.provenance.json')):
            asset = path.name.split('.')[0]
            if '-lod' in asset:
                continue
            record = json.loads(path.read_bytes())
            glb = check(record['export'], source/(asset+'.glb'))
            check(record['promotion'], source/(asset+'.mesh.json'))
            name = 'M_SilkPod' if family == 'SilkPods' else ('M_SilkPanel' if 'Part' in asset else 'M_SilkWeb')
            if asset == 'silk-screen':
                name = 'M_SilkPassage'
            elif asset in ('silk-veil','silk-fork','silk-net',
                         'silk-bank','silk-left','silk-right','silk-rise'):
                name = 'M_SilkScreen'
            if name not in materials:
                materials[name] = surface(tools, ROOT+family, name)
                if name in ('M_SilkScreen', 'M_SilkPassage'):
                    surface(tools, ROOT+family, name, dungeon=True)
            mesh = import_mesh(ROOT+family, asset, glb)
            editor.remove_collisions(mesh)
            mesh.set_editor_property('static_materials', [unreal.StaticMaterial(
                material_interface=materials[name], material_slot_name='Silk')])
            install(mesh)
            if family == 'SilkWebs':
                # Hair-thin threads receive the prop lighting directly. Their
                # subpixel occluders are expensive in overlapping passages.
                mesh.set_editor_property('support_ray_tracing', False)
            for level in range(len(record['lod']['screen_sizes'])):
                settings = editor.get_lod_build_settings(mesh, level)
                settings.use_full_precision_u_vs = False
                if family == 'SilkWebs':
                    settings.distance_field_resolution_scale = 0.0
                    editor.enable_section_cast_shadow(mesh, False, level, 0)
                editor.set_lod_build_settings(mesh, level, settings)
                if editor.get_num_uv_channels(mesh, level) != 2 or not mesh.get_num_triangles(level):
                    raise RuntimeError('Lost topology or fibre UVs in '+asset)
            assert unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False)
            unreal.log('SILK_SAVED '+mesh.get_path_name())
    # The save hook authors tier sets for opaque and masked masters only, so the
    # translucent ones would draw the top tier at every surface quality (#9185).
    screens = [ROOT+'SilkWebs/'+name+mode for name in ('M_SilkScreen', 'M_SilkPassage') for mode in ('', 'Dungeon')]
    authored_surface_tiers.refresh_saved(screens)
    missing = [path for path in screens if not authored_surface_tiers.has_saved_tiers(path)]
    if missing:
        raise RuntimeError('No surface tier set for '+', '.join(missing))


build()
