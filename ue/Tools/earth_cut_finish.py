"""Build the cut-clay finishes for the EarthTunnel bodies and feathered boundaries."""
import unreal

from import_earth_tunnel_materials import EARTH_ROOT, EARTH_SOURCE, asset_material, finish
from material_graph_edit import batch, quiet, require_no_play_session, surface_node
from precision_field import add_world_origin_cm
from surface_weather_graph import AC_DISSOLVE_DITHER_HLSL


ROOT = EARTH_ROOT + 'CutEarth/'
SOURCE = EARTH_SOURCE / 'CutEarth'
TURN_PARTS = ('Bend', 'Inlet', 'Outlet')


def build(import_texture):
    require_no_play_session('Building cut-clay passage materials')
    textures = {pin: import_texture(SOURCE, ROOT, 'T_' + name, 'T_' + name + '.png', name.endswith('Surface'))
                for pin, name in (('Clay', 'clay_Color'), ('ClaySlope', 'clay_Surface'),
                                  ('Gravel', 'gravel_Color'), ('GravelSlope', 'gravel_Surface'))}
    textures['EarthFloor'] = unreal.load_asset(EARTH_ROOT + 'T_Earth_floor')
    crossing = build_master(textures, ROOT, 'M_CutEarth')
    passage = build_master(textures, EARTH_ROOT, 'M_Earth', axial=True)
    transition = build_master(textures, EARTH_ROOT, 'M_MossTransition', axial=True, masked=True)
    build_chamber(textures)
    build_dark_chamber()
    build_dark_chamber(iron_bank=True)
    build_dark_chamber(flooded=True)
    return passage, transition, turn_instance(crossing)


def build_chamber(textures=None):
    require_no_play_session('Building the excavated chamber finishes')
    if textures is None:
        textures = {pin: unreal.load_asset(ROOT + 'T_' + name)
                    for pin, name in (('Clay', 'clay_Color'), ('ClaySlope', 'clay_Surface'),
                                      ('Gravel', 'gravel_Color'), ('GravelSlope', 'gravel_Surface'))}
        textures['EarthFloor'] = unreal.load_asset(EARTH_ROOT + 'T_Earth_floor')
    return build_master(textures, ROOT, 'M_ChamberEarth', chamber=True)


def build_dark_chamber(*, flooded=False, iron_bank=False):
    require_no_play_session('Building the dark Earthen chamber')
    rock = '/Game/Mattekar/Rendition/WorldArt/Dungeons/DrudgeCitadel/Textures/'
    textures = dict(Stone=unreal.load_asset(rock + 'T_rockface_r29_albedo'),
                    Shale=unreal.load_asset(rock + 'T_flag_r27_albedo'),
                    Clay=unreal.load_asset(ROOT + 'T_clay_Color'),
                    Gravel=unreal.load_asset(ROOT + 'T_gravel_Color'),
                    EarthFloor=unreal.load_asset(EARTH_ROOT + 'T_Earth_floor'))
    name = 'M_IronBank' if iron_bank else 'M_FloodedChamber' if flooded else 'M_DarkChamber'
    return build_master(textures, ROOT, name, dark=True, flooded=flooded)


def build_master(textures, root, name, *, axial=False, masked=False, chamber=False, dark=False, flooded=False):
    material = asset_material(root, name)
    edit = unreal.MaterialEditingLibrary

    def node(kind, x=0, y=0):
        return edit.create_material_expression(material, kind, x, y)

    with batch(material) as compiled:
        quiet(material, 'two_sided', False)
        quiet(material, 'tangent_space_normal', False)
        quiet(material, 'used_with_instanced_static_meshes', True)
        vertex = node(unreal.MaterialExpressionVertexColor)
        bindings = dict(ShellNormal=node(unreal.MaterialExpressionVertexNormalWS), Role=(vertex, 'A'),
                        UV=node(unreal.MaterialExpressionTextureCoordinate), P=node(unreal.MaterialExpressionWorldPosition))
        local = node(unreal.MaterialExpressionVertexInterpolator)
        edit.connect_material_expressions(node(unreal.MaterialExpressionPreSkinnedPosition), '', local, 'VS')
        bindings['LocalPosition'] = local
        if dark:
            height = node(unreal.MaterialExpressionTextureCoordinate)
            quiet(height, 'coordinate_index', 1)
            bindings.update(Elevation=height, WallFace=(vertex, 'R'), TallOctagon=(vertex, 'G'),
                            Route=(vertex, 'B'))
        else:
            bindings['OriginCm'] = add_world_origin_cm(node, '/Game/Mattekar/RuntimeContent/MPC_AcWorld', -400, 0)
        if chamber:
            rock = '/Game/Mattekar/Rendition/WorldArt/Dungeons/DrudgeCitadel/Textures/'
            textures = dict(textures, Stone=unreal.load_asset(rock + 'T_rockface_r29_albedo'),
                            Shale=unreal.load_asset(rock + 'T_flag_r27_albedo'),
                            ShaleNormal=unreal.load_asset(rock + 'T_flag_r27_normal'))
            textures['Limestone'] = unreal.load_asset('/Game/Mattekar/Rendition/WorldArt/CrystalPlatforms/T_limestone')
        for pin, image in textures.items():
            if not image:
                raise RuntimeError('Missing cut-earth texture ' + pin)
            tex = node(unreal.MaterialExpressionTextureObject)
            tex.set_editor_property('texture', image)
            bindings[pin] = tex
        code = (SOURCE / ('dark-chamber.hlsl' if dark else 'cut-earth.hlsl')).read_text('ascii')
        if chamber:
            code = '#define CUT_EARTH_CHAMBER\n' + code
            mouth = node(unreal.MaterialExpressionTextureCoordinate)
            quiet(mouth, 'coordinate_index', 1)
            bindings.update(FloorRole=(vertex, 'G'), ShaleExposure=(vertex, 'R'), WashBlend=(vertex, 'B'),
                            Mouth=mouth)
            code = portal_finish(code, bindings, node)
            code = mineral_finish(code, bindings, node)
        elif dark:
            if name == 'M_IronBank':
                code = '#define CUT_EARTH_IRON_BANK\n' + code
            code = portal_finish(code, bindings, node)
            code = mineral_finish(code, bindings, node)
            if flooded:
                bindings['PoolTime'] = node(unreal.MaterialExpressionTime)
                code += '\n' + (SOURCE / 'pool-light.hlsl').read_text('ascii')
        elif axial:
            code = '#define CUT_EARTH_AXIAL\n' + code
            if masked:
                code = '#define CUT_EARTH_APRON\n' + code
        else:
            bend = node(unreal.MaterialExpressionScalarParameter)
            quiet(bend, 'parameter_name', 'Bend')
            bindings['Bend'] = bend
        if masked:
            quiet(material, 'blend_mode', unreal.BlendMode.BLEND_MASKED)
            bindings['Moss'] = (vertex, 'R')
            code += '\n' + (EARTH_SOURCE / 'transition.hlsl').read_text('ascii')
            connect_transition_mask(material, vertex, bindings)
        properties = [('Colour', 3, 'MP_BASE_COLOR'), ('Normal', 3, 'MP_NORMAL'), ('Roughness', 1, 'MP_ROUGHNESS')]
        if chamber or dark:
            properties.append(('MineralGlow', 3, 'MP_EMISSIVE_COLOR'))
        if dark:
            properties.append(('Specular', 1, 'MP_SPECULAR'))
        outputs = surface_node(material, code, bindings, [(name, width) for name, width, _ in properties])
        for output, _, prop in properties:
            if not edit.connect_material_property(outputs[output], '', getattr(unreal.MaterialProperty, prop)):
                raise RuntimeError('Cannot bind cut-earth ' + output)
        if not dark:
            specular = node(unreal.MaterialExpressionConstant)
            quiet(specular, 'r', .25)
            edit.connect_material_property(specular, '', unreal.MaterialProperty.MP_SPECULAR)
    if compiled.errors:
        raise RuntimeError(str(compiled.errors))
    return finish(material)


def mineral_finish(code, bindings, node):
    # Independent bank and vault slots. Origin alpha holds the cool quartz spread.
    bindings['ToEye'] = node(unreal.MaterialExpressionCameraVectorWS)
    for pin, index in (('MineralOrigin', 0), ('MineralStrike', 4), ('VaultOrigin', 8), ('VaultStrike', 12)):
        parameter = node(unreal.MaterialExpressionVectorParameter)
        parameter.set_editor_property('parameter_name', pin)
        parameter.set_editor_property('use_custom_primitive_data', True)
        parameter.set_editor_property('primitive_data_index', index)
        bindings[pin] = parameter
        if pin.endswith('Origin'):
            bindings[pin + 'Growth'] = (parameter, 'A')
    return code + '\n' + (SOURCE / 'mineral.hlsl').read_text('ascii')


def portal_finish(code, bindings, node):
    for name, channel in (('Chart', 2), ('Height', 3)):
        uv = node(unreal.MaterialExpressionTextureCoordinate)
        quiet(uv, 'coordinate_index', channel)
        bindings[name] = uv
    return code + '\n' + (SOURCE / 'sill.hlsl').read_text('ascii')


def connect_transition_mask(material, vertex, bindings):
    # Green feathers the room-side apron. Red controls moss independently.
    breakup = ('float Ground=1.0-step(.2,abs(Role-.5));\n'
               'float Detail=dot(Texture2DSample(EarthFloor,EarthFloorSampler,UV.xy*2.3).rgb,float3(.2126,.7152,.0722));\n'
               'Coverage=saturate(Coverage+Ground*Coverage*(1.0-Coverage)*(Detail-.18)*7.0);\n')
    code = breakup + AC_DISSOLVE_DITHER_HLSL.replace('return Coverage > R ? 1.0 : 0.0;',
                                                     'float CoverageMask=Coverage > R ? 1.0 : 0.0;')
    mask = surface_node(material, code, dict(Coverage=(vertex, 'G'), Role=(vertex, 'A'),
                        UV=bindings['UV'], EarthFloor=bindings['EarthFloor']), (('CoverageMask', 1),))
    if not unreal.MaterialEditingLibrary.connect_material_property(mask['CoverageMask'], '', unreal.MaterialProperty.MP_OPACITY_MASK):
        raise RuntimeError('Cannot connect transition fade')


def turn_instance(material):
    edit = unreal.MaterialEditingLibrary
    name = 'MI_CutEarthTurn'
    turn = unreal.load_asset(ROOT + name)
    if not turn:
        turn = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, ROOT.rstrip('/'), unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    edit.set_material_instance_parent(turn, material)
    edit.set_material_instance_scalar_parameter_value(turn, 'Bend', 1.)
    if not unreal.EditorAssetLibrary.save_loaded_asset(turn):
        raise RuntimeError('Cannot save turn finish')
    return turn
