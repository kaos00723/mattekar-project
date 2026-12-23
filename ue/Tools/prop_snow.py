"""Which placed finishes let settled snow show, and turning it on in the saved ones (issue #9199).

A replacement part follows the snow of the placement it stands in for, but only a finish composed with
allow_snow draws any. A building's shell finishes stay without: its roof carries modelled winter slabs.
The canvas pavilion's finish is import_canvas_pavilion.py's, which also keeps snow off the lantern's lit
paper.

Run it in the editor, not during PIE, to turn snow on in the finishes composed before this rule:
  py "<repo>/ue/Tools/prop_snow.py"
A finish that already shows snow is left alone, so a rerun leaves the tree clean. The editor's save hook
refreshes each saved master's tier set.
"""
import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import authored_roof_weather
import surface_weather_graph

RENDITION = '/Game/Mattekar/Rendition/'
PLACED = ('Holtburg/Fixtures/', 'Holtburg/Town/Sanctuary/M_Pier', 'WorldArt/Docks/', 'WorldArt/Signs/',
          'WorldArt/RoadArrowSign/', 'WorldArt/HelpMarker/', 'WorldArt/SettlementPortalMarker/')
# Named by a piece of the finish's own name, or of its folder when it starts with a slash.
BARE = (
    # Lit lamps, open fires and what stands in their heat.
    'M_lantern_', 'M_chandelier_', 'M_forge_', 'M_hearth_', 'M_swamp_fireplace_', '/StandingCandle/', 'torch',
    'candle', 'candelabra', 'sconce', 'oil_lamp', 'jack_o_lantern', 'brazier', 'coal_pedestal', 'bonfire',
    'iron_stove', 'stew_cauldron', 'crucible',
    # Liquid in the model's own surface. A fountain's or a well's water is a separate surface, so its rim takes snow.
    'dye_pot', 'jelly_vat', 'brew_vat', 'stone_vat', 'mana_oil', 'beer_stein', 'M_baked_mug', 'M_baked_cup',
    'umbrella_drink', 'stew_bowl',
    # Hanging cloth and paper.
    'M_TownCloth', 'M_Scroll',
    # Finishes with a season of their own, painted snow cap included.
    'Fixtures/M_Well', '/Winter/', '/ReedShades/', 'M_SpringPosy')


def shows(name):
    """Whether a placed finish, named by its part or its path, shows settled snow."""
    return not any(bare in name for bare in BARE)


def enable(mat):
    """Rebuild the snow end of a gated weather stage as compose(allow_snow=True) makes it. Returns False
    when the finish already shows snow."""
    mel = unreal.MaterialEditingLibrary

    def custom(description):
        found = [node for node in mel.get_material_expressions(mat)
                 if isinstance(node, unreal.MaterialExpressionCustom)
                 and str(node.get_editor_property('description')) == description]
        if len(found) != 1:
            raise RuntimeError(f'{mat.get_path_name()}: {len(found)} nodes named {description!r}')
        return found[0]

    def source(node, pin):
        names = [str(name) for name in mel.get_material_expression_input_names(node)]
        return mel.get_inputs_for_material_expression(mat, node)[names.index(pin)]

    def connect(start, output, end, pin):
        if not mel.connect_material_expressions(start, output, end, pin):
            raise RuntimeError(f'{mat.get_path_name()}: cannot connect the settled snow')

    breakup = custom('Stable granular snow breakup')
    alpha = source(breakup, 'Gate')
    shown = source(alpha, 'B')
    if not isinstance(shown, unreal.MaterialExpressionConstant):
        return False
    if shown.get_editor_property('r') == 0:
        # The slope gate, back along the alpha: capped, scaled, retained, then sky times slope.
        gate = source(source(source(source(alpha, 'A'), 'A'), 'A'), 'A')
        slope = source(source(gate, 'B'), 'Alpha')
        if not isinstance(slope, unreal.MaterialExpressionSmoothStep):
            raise RuntimeError(f'{mat.get_path_name()}: the snow slope gate is not where compose() puts it')
        film = custom('Authored roof normal plus rain film')
        dry = source(film, 'Dry')
        world = mel.create_material_expression(mat, unreal.MaterialExpressionTransform)
        world.set_editor_property('transform_source_type',
            unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_TANGENT)
        world.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        connect(dry, str(mel.get_input_node_output_name_for_material_expression(film, dry)), world, '')
        normal = authored_roof_weather.snow_direction(mat, world, custom('Authored roof surface direction'))
        up = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask)
        for channel in 'rgba':
            up.set_editor_property(channel, channel == 'b')
        connect(normal, '', up, '')
        connect(up, '', slope, 'Value')
        connect(normal, '', breakup, 'WorldNormal')
    connect(surface_weather_graph.snow_shown_parameter(
        mat, shown.get_editor_property('material_expression_editor_x'),
        shown.get_editor_property('material_expression_editor_y')), '', alpha, 'B')
    mel.delete_material_expression(mat, shown)
    mel.recompile_material(mat)
    return True


def candidates():
    """The saved placed finishes this rule covers, and every gated finish composed with snow before the
    runtime could tell."""
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    mel = unreal.MaterialEditingLibrary
    for data in registry.get_assets_by_path(RENDITION.rstrip('/'), recursive=True):
        if str(data.asset_class_path.asset_name) != 'Material':
            continue
        path = str(data.package_name)
        mat = unreal.load_asset(path)
        names = {str(name) for name in mel.get_scalar_parameter_names(mat)}
        if authored_roof_weather.EXTERIOR_GATE not in names or 'SurfaceSnowHistory' not in names:
            continue
        relative = path[len(RENDITION):]
        placed = relative.startswith(PLACED) and shows(relative)
        yield path, mat, placed


def main():
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE first: recompiling this many finishes in a live scene runs the GPU out of descriptors')
    changed = []
    for path, mat, placed in candidates():
        if (placed or shows_already(mat)) and enable(mat):
            changed.append(path)
    for path in changed:
        if not unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False):
            raise RuntimeError('cannot save ' + path)
    unreal.log(f'[prop-snow] {len(changed)} finishes now show settled snow')


def shows_already(mat):
    mel = unreal.MaterialEditingLibrary
    for node in mel.get_material_expressions(mat):
        if (isinstance(node, unreal.MaterialExpressionCustom) and
                str(node.get_editor_property('description')) == 'Stable granular snow breakup'):
            names = [str(name) for name in mel.get_material_expression_input_names(node)]
            alpha = mel.get_inputs_for_material_expression(mat, node)[names.index('Gate')]
            names = [str(name) for name in mel.get_material_expression_input_names(alpha)]
            shown = mel.get_inputs_for_material_expression(mat, alpha)[names.index('B')]
            return not isinstance(shown, unreal.MaterialExpressionConstant) or shown.get_editor_property('r') > 0
    return False


if __name__ == '__main__':
    main()
