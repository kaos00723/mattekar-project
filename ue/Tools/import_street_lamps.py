"""Import the Viamontian street lamp, whose pole and lantern the game hangs on Setup 02001239. Run with PIE stopped."""
import hashlib
import json
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rigid_world_art as art
from import_rail_furnishings import import_map
from material_graph_edit import quiet, require_no_play_session

ROOT = '/Game/Mattekar/Rendition/WorldArt/StreetLamps'
SOURCE = art.trees.SOURCE.with_name('StreetLamps')
PARTS = ('viamontian-lamp-pole', 'viamontian-lamp-lantern')
# The gold leaf of the Sanamar banner's pole, field 4 of the rail furnishings' sheet.
LEAF_SHEET = '/Game/Mattekar/Rendition/WorldArt/RailFurnishings/T_Devices'
LEAF = 4
# How much of the housing glow the panes and the gold take. The game writes that glow on the lantern alone, as it does
# on every part under 1.5 m that owns a light (AcApplyFixtureHousingTreatment), and lets it follow the light.
PANE_GLOW = .25
HOUSING_GLOW = .04
# Old mottled gold. The vertex colour says where: dark in the hollows, middling on broad rounds, full on rubbed edges.
OLD_GOLD = '''if (Metallic > 0)
{
    float2 Along = UV*float2(.35,9);
    float Streak = Grain.noise(float3(Along,3.5),length(fwidth(Along)));
    float2 Drawn = UV*float2(2.2,46);
    float Scratch = Grain.noise(float3(Drawn,8.5),length(fwidth(Drawn)));
    float Fine = Grain.noise(230*Q,230*Span);
    float Broad = Grain.noise(6.5*Q+3.7,6.5*Span);
    float Hollow = smoothstep(.30,.66,Color.r+.10*Patch);
    float Worn = saturate(smoothstep(.70,.90,Color.r)*(1+1.1*Patch+.7*Grit));
    // The pole between foot and collar is nearly black.
    float Shaft = smoothstep(1.355,1.375,Q.z)*(1-smoothstep(2.735,2.75,Q.z))*(1-smoothstep(.07,.09,length(Q.xy)));
    // Mottled from umber tarnish through brown and gold to pale rubbed leaf: grime in every hollow, leaf on every bead.
    float Print = clamp(dot(Colour,Luma)/max(dot(float3(.767,.455,.0955)*Color.rgb,Luma),.001),.5,1.8);
    float Speck = Grain.noise(430*Q,430*Span);
    float Leafed = .50+.58*Broad+.44*Blotch+.30*Patch+.28*Grit+.38*Fine+.36*Speck+.50*Scratch+.40*Streak+.20*(Print-1);
    Leafed = max(0,Leafed-.38*(1-Hollow)+.32*Worn);
    Colour = lerp(float3(.030,.0145,.0042),float3(.092,.046,.0105),saturate(Leafed/.34));
    Colour = lerp(Colour,float3(.245,.133,.029),saturate((Leafed-.30)/.36));
    Colour = lerp(Colour,float3(.620,.420,.130),smoothstep(.62,1.20,Leafed));
    Colour *= lerp(.55,1.,Hollow);
    float Rub = smoothstep(.60,1.10,Leafed);
    Colour = lerp(Colour,float3(.0300,.0165,.0060)*(1+.5*Patch+.5*Fine+.4*Scratch),Shaft);
    Rub *= 1-Shaft;
    Metallic = .35*Rub;
    Specular = .28+.20*max(Rub,Shaft);
    Roughness = clamp(.70-.08*saturate(Leafed)-.20*Rub-.30*Shaft+.10*Fine-.10*Streak,.34,.88);
    // Shallow hammer marks. At a grazing edge a deeper relief would tear the outline.
    float Beaten = Grain.noise(58*Q,58*Span);
    float Dent = (Q.z > 2.796 && abs(Q.y) > .47 ? .15 : .10)*Beaten+.012*Scratch;
    Dent *= 1-.92*Shaft; // the drawn pole is smooth: marks would break its long highlight into beads
    float3 Smooth = normalize(NormalWS);
    float DentArea = dot(DX,cross(DY,Smooth));
    float3 DentBend = (cross(DY,Smooth)*ddx(Dent)+cross(Smooth,DX)*ddy(Dent))*(abs(DentArea) > 1e-8 ? rcp(DentArea) : 0);
    Normal = normalize(Smooth-DentBend*min(1,.22/max(length(DentBend),1e-4)));
    Emission = HousingGlow*FixtureGlow*Colour;
}'''


def check_sources():
    for part in PARTS:
        for level in ('', '-lod1', '-lod2', '-lod3'):
            name = part + level
            record = json.loads((SOURCE / (name + '.provenance.json')).read_text(encoding='ascii'))
            files = {name + '.glb': record['export']['sha256'], name + '.mesh.json': record['promotion']['sha256']}
            surface = record['surface']
            files.update((surface[key], surface[key + '_sha256']) for key in ('shader', 'rod', 'stone', 'scales', 'relief', 'glass'))
            for file, digest in files.items():
                if hashlib.sha256((SOURCE / file).read_bytes()).hexdigest() != digest:
                    raise RuntimeError(file + ' does not match the provenance of ' + name)


def lamp_material():
    leaf = unreal.load_asset(LEAF_SHEET)
    if not leaf:
        raise RuntimeError('Import the rail furnishings first: the lamp wears their gold leaf')
    color = unreal.TextureCompressionSettings.TC_BC7
    maps = {'Stone': import_map(ROOT, SOURCE, 'T_LampStone', color, True),
            'Scales': import_map(ROOT, SOURCE, 'T_LampScales', color, True),
            'Relief': import_map(ROOT, SOURCE, 'T_LampScalesRelief', color, False),
            'Glass': import_map(ROOT, SOURCE, 'T_LampGlass', color, True)}

    def gild(node, bindings):
        for name, texture in maps.items():
            sheet = node(unreal.MaterialExpressionTextureObject)
            quiet(sheet, 'texture', texture)
            if name == 'Relief':
                quiet(sheet, 'sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
            bindings[name] = sheet
        for name, value in (('PaneGlow', PANE_GLOW), ('HousingGlow', HOUSING_GLOW), ('FixtureGlow', 0)):
            glow = node(unreal.MaterialExpressionScalarParameter)
            quiet(glow, 'parameter_name', name)
            quiet(glow, 'default_value', value)
            bindings[name] = glow
        quiet(bindings['FixtureGlow'], 'use_custom_primitive_data', True)
        quiet(bindings['FixtureGlow'], 'primitive_data_index', 0)
        gilt = (SOURCE / 'gilt.hlsl').read_text(encoding='ascii')
        return 'const float GiltField = %d;\n%s\n%s' % (LEAF, gilt, OLD_GOLD)
    return art.material(ROOT, SOURCE / 'lamp.hlsl', devices=leaf, finish=gild, metal=True, glow=True,
                        winter_cap='fixture')


def build():
    require_no_play_session('Importing street lamps')
    check_sources()
    finish = lamp_material()
    for part in PARTS:
        art.install(part, finish, ROOT, SOURCE)


if __name__ == '__main__':
    build()
