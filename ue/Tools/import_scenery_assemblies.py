"""Import setup-specific dressing and install authored levels with PIE stopped.

    py <checkout>/ue/Tools/import_scenery_assemblies.py [asset-name-part ...]

Name parts limit the mesh installs, so reworking one family leaves the other meshes
unsaved. The finishes and pictures those meshes wear are rebuilt with them.
"""
from pathlib import Path
import sys

import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rigid_world_art
import authored_roof_weather
import material_weather_intent
import precision_field
from material_graph_edit import (batch, clear_expressions, interpolated, mesh_position, quiet,
                                 require_no_play_session, surface_node)
from tools.world_art import temperate_tree_catalog as trees
from volcanic_conifer_material import custom

ROOT = '/Game/Mattekar/Rendition/WorldArt/SceneryAssemblies'
SOURCE = trees.SOURCE.with_name('SceneryAssemblies')
FORGED = '/Game/Mattekar/Rendition/WorldArt/Dungeons/DrudgeCitadel/Textures/T_iron_r10_'
SHADED = 'assembly_finish.hlsl'
# Master: its shader, whether it sways, and the authored pictures it reads (binding: texture).
MASTERS = {
    'M_SuspendedDetails': (SHADED, True, {}),
    'M_WeddingFlowers': (SHADED, False, {'Streak': 'T_StreakedStone', 'Mottle': 'T_MottledStone'}),
    'M_BoundMonument': ('monument_finish.hlsl', True, {
        'Stone': 'T_MonumentStone', 'Plank': 'T_MonumentPlank', 'Silver': 'T_MonumentSilver',
        'Shell': 'T_MonumentShell', 'Sawn': 'T_SawnLog'}),
    'M_FelledLogs': ('felled_finish.hlsl', False, {'Bark': 'T_FelledBark', 'Scar': 'T_ScarredBark', 'Sawn': 'T_SawnLog'}),
}
WEARS = {0x0200091D: 'M_SuspendedDetails', 0x02000707: 'M_SuspendedDetails', 0x02001760: 'M_BoundMonument',
         0x02000BBE: 'M_FelledLogs'}


def hanging_motion(mat, node):
    def weather(name):
        param = node(u.MaterialExpressionCollectionParameter)
        param.set_editor_property('collection', u.load_asset('/Game/Mattekar/RuntimeContent/MPC_AcWeather'))
        param.set_editor_property('parameter_name', name)
        return param

    pin = node(u.MaterialExpressionTextureCoordinate)
    quiet(pin, 'coordinate_index', 1)
    position = precision_field.add_world_position_cm(node, '/Game/Mattekar/RuntimeContent/MPC_AcWorld', -900, 0)
    # The wind domain enables the material in dungeons and outside, keeping it
    # still in surface rooms. UV1 pins all of the supporting structure.
    wind = custom(mat, 'Suspended links and ivy', """
float Strength=saturate(length(Wind.xy))*(1-saturate(Reduced));
if (Strength < .0001 || Pin.x <= .0001) return float3(0,0,0);
float2 Dir=Wind.xy/max(.0001,length(Wind.xy));
float Along=dot(Position.xy,Dir)+PhaseOffset.x;
float Across=dot(Position.xy,float2(-Dir.y,Dir.x))+PhaseOffset.y;
float Phase=AcWindGustFieldPhase(Along,Across,Time,smoothstep(.9,1,Strength));
float Leaf=step(5.5,Kind*16);
float Swing=sin(Time*lerp(4.2,2.23,Leaf)+Pin.y+.23*sin(Phase));
float Lean=Strength*Pin.x*(1.5+1.25*sin(Phase)+Swing*2.4)*lerp(1.,2.55,Leaf);
return float3(Dir*Lean,.01*Lean*Lean);
""", [('Pin', pin, ''), ('Kind', node(u.MaterialExpressionVertexColor), 'A'),
      ('Position', position, ''), ('Time', node(u.MaterialExpressionTime), ''),
      ('Wind', weather('BiomeWind'), ''), ('PhaseOffset', weather('WindPhaseOffset'), ''),
      ('Reduced', weather('BiomeReducedMotion'), '')])
    wind.set_editor_property('include_file_paths', ['/Plugin/AcBridge/Private/AcWindField.ush'])
    return wind


def picture(name, compression, sampler):
    """Import one authored map: colour, or relief as a normal map."""
    task = u.AssetImportTask()
    for key, value in dict(filename=str(SOURCE / (name + '.png')), destination_path=ROOT, automated=True,
                           replace_existing=True, save=False).items():
        task.set_editor_property(key, value)
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = u.load_asset(ROOT + '/' + name)
    if not texture:
        raise RuntimeError('Cannot import ' + name)
    texture.set_editor_property('compression_settings', getattr(u.TextureCompressionSettings, compression))
    texture.set_editor_property('srgb', compression == 'TC_BC7')
    # The maps already store slope down the picture, so keep green as written.
    texture.set_editor_property('flip_green_channel', False)
    if not u.EditorAssetLibrary.save_loaded_asset(texture, only_if_is_dirty=False):
        raise RuntimeError('Cannot save ' + name)
    return texture, getattr(u.MaterialSamplerType, sampler)


def import_pictures(masters):
    pictures = {}
    for name in sorted({name for master in masters for name in MASTERS[master][2].values()}):
        pictures[name] = (picture(name, 'TC_BC7', 'SAMPLERTYPE_COLOR'),
                          picture(name + 'Normal', 'TC_NORMALMAP', 'SAMPLERTYPE_NORMAL'))
    return pictures


def forged_iron():
    """The citadel's forged iron: colour, relief stored as plain colour, and packed wear."""
    maps = {}
    for binding, part, sampler in (('IronMap', 'albedo', 'COLOR'), ('IronGrain', 'normal', 'LINEAR_COLOR'),
                                   ('IronWear', 'response', 'LINEAR_COLOR')):
        texture = u.load_asset(FORGED + part)
        if not texture:
            raise RuntimeError('Missing ' + FORGED + part)
        maps[binding] = texture, getattr(u.MaterialSamplerType, 'SAMPLERTYPE_' + sampler)
    return maps


def finish(master, pictures):
    shader, moving, names = MASTERS[master]
    glows = master == 'M_SuspendedDetails'
    path = ROOT + '/' + master
    mat = (u.load_asset(path) if u.EditorAssetLibrary.does_asset_exist(path)
           else u.AssetToolsHelpers.get_asset_tools().create_asset(master, ROOT, u.Material, u.MaterialFactoryNew()))
    maps = {}
    for binding, name in names.items():
        maps[binding + 'Map'], maps[binding + 'Grain'] = pictures[name]
    if master == 'M_BoundMonument':
        maps.update(forged_iron())
    editing = u.MaterialEditingLibrary
    prop = u.MaterialProperty

    def node(kind, x=0, y=0):
        return editing.create_material_expression(mat, kind, x, y)

    def output(expression, channel):
        if not editing.connect_material_property(expression, '', channel):
            raise RuntimeError('Cannot connect ' + str(channel))

    with batch(mat):
        clear_expressions(mat)
        quiet(mat, 'two_sided', True)
        quiet(mat, 'tangent_space_normal', False)
        quiet(mat, 'used_with_instanced_static_meshes', True)
        quiet(mat, 'dithered_lod_transition', True)
        pigment = node(u.MaterialExpressionVertexColor)
        position = node(u.MaterialExpressionWorldPosition)
        bindings = dict(UV=node(u.MaterialExpressionTextureCoordinate), Color=pigment, Kind=(pigment, 'A'),
                        P=position, Model=interpolated(mat, mesh_position(mat, position)),
                        Facing=node(u.MaterialExpressionTwoSidedSign), NormalWS=node(u.MaterialExpressionVertexNormalWS))
        for key, (texture, sampler) in maps.items():
            sample = node(u.MaterialExpressionTextureObject)
            quiet(sample, 'texture', texture)
            quiet(sample, 'sampler_type', sampler)
            bindings[key] = sample
        code = (SOURCE / shader).read_text('ascii')
        if master == 'M_WeddingFlowers':
            code = '#define CARVED_STONE 1\n' + code
        channels = [('Colour', 3), ('Normal', 3), ('Roughness', 1)]
        if master != 'M_FelledLogs':
            channels.append(('Metal', 1))
        if shader == SHADED:
            channels.append(('Emission', 3))
        surface = surface_node(mat, code, bindings, channels)
        output(surface['Colour'], prop.MP_BASE_COLOR)
        output(surface['Normal'], prop.MP_NORMAL)
        output(surface['Roughness'], prop.MP_ROUGHNESS)
        if 'Metal' in surface:
            output(surface['Metal'], prop.MP_METALLIC)
        if glows:
            # The lantern glass holds one on-screen brightness by day, night and underground.
            glow = node(u.MaterialExpressionEyeAdaptationInverse)
            if not editing.connect_material_expressions(surface['Emission'], '', glow, 'LightValueInput'):
                raise RuntimeError('Cannot connect the glow exposure')
            output(glow, prop.MP_EMISSIVE_COLOR)
        specular = node(u.MaterialExpressionConstant)
        quiet(specular, 'r', .32)
        output(specular, prop.MP_SPECULAR)
        if moving:
            output(hanging_motion(mat, node), prop.MP_WORLD_POSITION_OFFSET)
        authored_roof_weather.compose(mat, authored_roof_weather.OAK, walls=True, allow_snow=True)
    material_weather_intent.require(mat, path)
    errors = u.AcHoltburgPreviewLibrary.verify_material_shader_maps(mat)
    if errors or not u.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False):
        raise RuntimeError(f'Cannot save {path}: {errors}')
    return mat


def build(wanted=()):
    require_no_play_session('Installing scenery assemblies')
    trees.build_specs()
    chosen = {asset: WEARS.get(did, 'M_WeddingFlowers') for did, asset in trees.SCENERY_ASSEMBLIES.items()
              if not wanted or any(part in asset for part in wanted)}
    masters = sorted(set(chosen.values()))
    pictures = import_pictures(masters)
    finishes = {master: finish(master, pictures) for master in masters}
    for asset, master in chosen.items():
        rigid_world_art.install(asset, finishes[master], ROOT, SOURCE)


if __name__ == '__main__':
    build(sys.argv[1:])
