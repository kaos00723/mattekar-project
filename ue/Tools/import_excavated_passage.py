"""Build the streamed EarthTunnel junction finish from the shared cut-earth graph and public plates."""
import unreal

from earth_cut_finish import ROOT, SOURCE, connect_transition_mask, mineral_finish, portal_finish
from import_earth_tunnel_materials import EARTH_ROOT, asset_material, finish
from material_graph_edit import batch, quiet, require_no_play_session, surface_node
from precision_field import add_world_origin_cm


def build(*, plaster_apron=False):
    require_no_play_session("Build excavated passage")
    if plaster_apron:
        material = asset_material(EARTH_ROOT + 'PlasterTransition/', 'M_EarthFade')
    else:
        material = asset_material(EARTH_ROOT + 'Junction/', 'M_ExcavatedPassage')
    edit = unreal.MaterialEditingLibrary

    def node(kind, x=0, y=0):
        return edit.create_material_expression(material, kind, x, y)

    with batch(material) as compiled:
        quiet(material, 'tangent_space_normal', False)
        quiet(material, 'used_with_instanced_static_meshes', True)
        local = node(unreal.MaterialExpressionVertexInterpolator)
        edit.connect_material_expressions(node(unreal.MaterialExpressionPreSkinnedPosition), '', local, 'VS')
        vertex = node(unreal.MaterialExpressionVertexColor)
        ochre = node(unreal.MaterialExpressionScalarParameter)
        quiet(ochre, 'parameter_name', 'Ochre')
        mixed = node(unreal.MaterialExpressionScalarParameter)
        quiet(mixed, 'parameter_name', 'MixedEnds')
        fitted = node(unreal.MaterialExpressionScalarParameter)
        quiet(fitted, 'parameter_name', 'FittedBody')
        tread = node(unreal.MaterialExpressionTextureCoordinate)
        quiet(tread, 'coordinate_index', 1)
        pins = dict(LocalPosition=local, ShellNormal=node(unreal.MaterialExpressionVertexNormalWS), FittedBody=fitted,
                     Role=(vertex, 'A'), Bend=(vertex, 'R'), FloorRole=(vertex, 'G'), Slope=(vertex, 'B'), Ochre=ochre,
                     MixedEnds=mixed, Tread=tread,
                    UV=node(unreal.MaterialExpressionTextureCoordinate), P=node(unreal.MaterialExpressionWorldPosition),
                    OriginCm=add_world_origin_cm(node, '/Game/Mattekar/RuntimeContent/MPC_AcWorld', -400, 0))
        paths = dict(Clay=ROOT+'T_clay_Color', Gravel=ROOT+'T_gravel_Color', ClaySlope=ROOT+'T_clay_Surface',
                     GravelSlope=ROOT+'T_gravel_Surface', EarthFloor=EARTH_ROOT+'T_Earth_floor',
                     Rock='/Game/Mattekar/Rendition/WorldArt/Dungeons/DrudgeCitadel/Textures/T_rockface_r29_albedo',
                     Shale='/Game/Mattekar/Rendition/WorldArt/Dungeons/DrudgeCitadel/Textures/T_flag_r27_albedo',
                     LowerBed=ROOT+'T_clay_Color', UpperBed=ROOT+'T_clay_Color')
        for pin, path in paths.items():
            texture = unreal.load_asset(path)
            if not texture:
                raise RuntimeError('Missing junction input ' + path)
            parameter = pin in ('LowerBed', 'UpperBed')
            expr = node(unreal.MaterialExpressionTextureObjectParameter if parameter else unreal.MaterialExpressionTextureObject)
            quiet(expr, 'texture', texture)
            if parameter:
                quiet(expr, 'parameter_name', pin)
            if not texture.get_editor_property('srgb'):
                quiet(expr, 'sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
            pins[pin] = expr
        base = (SOURCE / 'cut-earth.hlsl').read_text('ascii')
        detail = (SOURCE / 'junction.hlsl').read_text('ascii')
        code = '#define CUT_EARTH_JUNCTION\n' + base.replace('#undef CUT_SAMPLE', detail+'\n#undef CUT_SAMPLE')
        channels = [('Colour', 3, 'MP_BASE_COLOR'), ('Normal', 3, 'MP_NORMAL'), ('Roughness', 1, 'MP_ROUGHNESS')]
        if plaster_apron:
            # The collar is centred on the socket. Its X still measures distance
            # across the path, but green now describes coverage over the tiles.
            # Continue the neutral tread shared by all passage ends.
            quiet(material, 'blend_mode', unreal.BlendMode.BLEND_MASKED)
            quiet(fitted, 'default_value', .75)
            pins['Height'] = node(unreal.MaterialExpressionConstant2Vector)
            connect_transition_mask(material, vertex, pins)
        else:
            code = portal_finish(code, pins, node)
            code = mineral_finish(code, pins, node)
            channels.append(('MineralGlow', 3, 'MP_EMISSIVE_COLOR'))
        outputs = surface_node(material, code, pins, [(name, size) for name, size, _ in channels])
        for output, _, prop in channels:
            if not edit.connect_material_property(outputs[output], '', getattr(unreal.MaterialProperty, prop)):
                raise RuntimeError('Cannot bind junction ' + output)
    if compiled.errors:
        raise RuntimeError(str(compiled.errors))
    return finish(material)
