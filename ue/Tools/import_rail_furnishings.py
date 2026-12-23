"""Import rail furnishings using the standards cloth finish. Run with PIE stopped."""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rigid_world_art as art
import precision_field
from autumn_birch_material import custom
from biome_motion_material import world_art_pins
from material_graph_edit import mesh_position, quiet, require_no_play_session
from outdoor_sky_share import share_sky
from terrain_splat_season import WORLD_MPC


def flag_motion(mat):
    editing = unreal.MaterialEditingLibrary

    def expr(cls, x=0, y=0):
        return editing.create_material_expression(mat, cls, x, y)

    def weather(key):
        param = expr(unreal.MaterialExpressionCollectionParameter)
        param.set_editor_property('collection', unreal.load_asset('/Game/Mattekar/RuntimeContent/MPC_AcWeather'))
        param.set_editor_property('parameter_name', key)
        return param

    pins = world_art_pins(mat.get_name())
    position = expr(unreal.MaterialExpressionWorldPosition)
    local = mesh_position(mat, position)
    absolute = precision_field.add_world_position_cm(expr, WORLD_MPC, -900, 0)
    values = []
    for key in ('SpringHz', 'MotionStrength'):
        value = expr(unreal.MaterialExpressionConstant)
        value.set_editor_property('r', pins[key])
        values.append((key, value, ''))
    wind = custom(mat, 'Rail and hoist attachments', """
// The marker flies toward +X from its mast. Sanamar hangs at negative X
// from a rail at 588 cm. Use the same envelope for the corded hems.
float Fly = smoothstep(7,442,Model.x)*step(.96,Kind);
float Drop = (1-smoothstep(315,583,Model.z))*smoothstep(46,51,-Model.x);
float Strength = saturate(length(Wind.xy))*(1-saturate(Reduced))*MotionStrength;
if (Strength < .0001 || Fly+Drop <= 0) return float3(0,0,0);
float2 Direction = Wind.xy/max(.0001,length(Wind.xy));
float Along = dot(Position.xy,Direction)+PhaseOffset.x;
float Across = dot(Position.xy,float2(-Direction.y,Direction.x))+PhaseOffset.y;
float Storm = smoothstep(.81,1,Strength);
float Phase = AcWindGustFieldPhase(Along,Across,Time,Storm);
float Spring = AcWindSpringGust(Phase,SpringHz,AcWindSpringDamping(SpringHz),.06,
                               AcWindStrongFronts(smoothstep(.2,.9,Strength),Storm));
float Ripple = sin(Time*5.3-.028*Model.x+.012*Model.z+.63*Phase);
float Curl = sin(.015*Along+.024*Across+Time*3.75);
float2 Cross = float2(-Direction.y, Direction.x);
float2 Billow = Direction*(.48+.52*Spring+.29*Curl)+Cross*(.31*Ripple+.22*Curl);
return Strength*(Fly*23+Drop*12)*float3(Billow,.32*Ripple+.16*Spring);
""", [('Kind', expr(unreal.MaterialExpressionVertexColor), 'A'), ('Model', local, ''),
       ('Position', absolute, ''), ('Time', expr(unreal.MaterialExpressionTime), ''),
      ('Wind', weather('BiomeWind'), ''), ('PhaseOffset', weather('WindPhaseOffset'), ''),
      ('Reduced', weather('BiomeReducedMotion'), ''), *values])
    wind.set_editor_property('include_file_paths', ['/Plugin/AcBridge/Private/AcWindField.ush'])
    if not editing.connect_material_property(wind, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET):
        raise RuntimeError('Cannot connect the flag wind')


def flag_motion_and_sky(material):
    flag_motion(material)
    share_sky(material)


def finish_mesh(mesh):
    name = mesh.get_name()
    if name.startswith('wind-'):
        data = list(mesh.get_editor_property('asset_user_data'))
        if not any(isinstance(entry, unreal.AcAuthoredSceneryMotion) for entry in data):
            data.append(unreal.AcAuthoredSceneryMotion(outer=mesh))
            mesh.set_editor_property('asset_user_data', data)
    # Streaming sees UV0 before the shader maps it into one of four columns.
    # Use the longer side of the painted field in cm, excluding its fittings.
    span = 326 if name.startswith('rail-') else 292 if name == 'wind-sanamar' else 0
    if name.startswith('eagle-'):
        # The hide is a quarter of the sheet across 37 cm. Ask for one mip more than
        # that: from across a hall the emblem is only a hundred pixels wide.
        span = 2 * 37
        # Half floats would step the painted edges.
        editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
        for level in range(mesh.get_num_lods()):
            settings = editor.get_lod_build_settings(mesh, level)
            settings.use_full_precision_u_vs = True
            editor.set_lod_build_settings(mesh, level, settings)
    if span:
        unreal.AcHoltburgPreviewLibrary.override_mesh_texture_density(mesh, 4 * span)
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False):
        raise RuntimeError('Cannot finish ' + name)


def import_map(root, source, name, compression, srgb=False):
    task = unreal.AssetImportTask()
    task.set_editor_property('filename', str(source / (name + '.png')))
    task.set_editor_property('destination_path', root)
    task.set_editor_property('automated', True)
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('save', False)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = unreal.load_asset(root + '/' + name)
    if not texture:
        raise RuntimeError('Missing ' + name)
    texture.set_editor_property('compression_settings', compression)
    texture.set_editor_property('srgb', srgb)
    texture.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    if not unreal.EditorAssetLibrary.save_loaded_asset(texture, only_if_is_dirty=False):
        raise RuntimeError('Cannot save ' + name)
    return texture


def post_finish(node, bindings, stitches):
    thread = node(unreal.MaterialExpressionTextureObject)
    quiet(thread, 'texture', stitches)
    quiet(thread, 'sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    bindings['Stitches'] = thread
    oak = node(unreal.MaterialExpressionTextureObject)
    texture = unreal.load_asset('/Game/Mattekar/Rendition/WorldArt/Dungeons/DrudgeCitadel/Textures/T_timber_r12_albedo')
    if not texture:
        raise RuntimeError('Missing Aluvian frame oak')
    quiet(oak, 'texture', texture)
    bindings['Oak'] = oak
    return (art.trees.SOURCE.with_name('RailFurnishings') / 'post.hlsl').read_text(encoding='ascii')


def old_brass(node, bindings, source):
    """The rods of the tapestries and the Sanamar pole share the skin of the society posts."""
    skin = node(unreal.MaterialExpressionTextureObject)
    quiet(skin, 'texture', unreal.load_asset('/Game/Mattekar/Rendition/WorldArt/TornHangings/T_OldBrass'))
    bindings['OldBrass'] = skin
    return '\nconst float BrassCode = 9;\n' + (source / 'brass.hlsl').read_text(encoding='ascii')


def pennant_material(root, source):
    paint = import_map(root, source, 'T_Pennants', unreal.TextureCompressionSettings.TC_BC7, True)
    relief = import_map(root, source, 'T_PennantRelief', unreal.TextureCompressionSettings.TC_BC7)

    def finish(node, bindings):
        sheet = node(unreal.MaterialExpressionTextureObject)
        quiet(sheet, 'texture', relief)
        quiet(sheet, 'sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        bindings['Relief'] = sheet
        return ''
    return art.material(root, source / 'pennant.hlsl', devices=paint, master='M_RailPennants',
                        finish=finish, cutout=True)


def build_pennants():
    """Import the three tribal pennants. They share no input with the other furnishings."""
    require_no_play_session('Importing pennants')
    art.trees.build_specs()
    root = '/Game/Mattekar/Rendition/WorldArt/RailFurnishings'
    source = art.trees.SOURCE.with_name('RailFurnishings')
    material = pennant_material(root, source)
    for asset in dict.fromkeys(art.trees.RAIL_FURNISHINGS.values()):
        if asset.startswith('eagle-'):
            finish_mesh(art.install(asset, material, root, source))


def build():
    require_no_play_session('Importing rail furnishings')
    build_pennants()
    root = '/Game/Mattekar/Rendition/WorldArt/RailFurnishings'
    source = art.trees.SOURCE.with_name('RailFurnishings')
    shader = source.with_name('TornHangings') / 'fibre.hlsl'
    atlas = art.import_devices(root, source)
    # Remove this local workaround when issue #9061 is fixed. Even
    # with the correct UV density the cold streamer can leave this at 64x32.
    atlas.set_editor_property('never_stream', True)
    if not unreal.EditorAssetLibrary.save_loaded_asset(atlas, only_if_is_dirty=False):
        raise RuntimeError('Cannot save the rail device atlas')
    picture = (source / 'picture.hlsl').read_text(encoding='ascii')
    fixed = art.material(root, shader, devices=atlas, metal=True,
                         finish=lambda node, bindings: picture + old_brass(node, bindings, source))
    stitches = import_map(root, source, 'T_SanamarStitch', unreal.TextureCompressionSettings.TC_MASKS)
    flags = art.material(root, shader, devices=atlas, master='M_RailFlags', motion=flag_motion_and_sky, metal=True,
                         finish=lambda node, bindings: post_finish(node, bindings, stitches)
                         + old_brass(node, bindings, source))
    solid = art.material(root, source / 'relic.hlsl', master='M_RailRelics')
    for asset in dict.fromkeys(art.trees.RAIL_FURNISHINGS.values()):
        if asset.startswith('wind-'):
            material = flags
        elif asset.startswith('ice-star'):
            material = solid
        elif asset.startswith('eagle-'):
            continue
        else:
            material = fixed
        mesh = art.install(asset, material, root, source)
        finish_mesh(mesh)


if __name__ == '__main__':
    build()
