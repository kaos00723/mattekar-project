"""Compose winter's resting cap (winter_cap_graph) onto the saved masters that carry it, outside PIE.

The builders pass the same profiles (winter_cap=...), so a later rebuild keeps the cap; this applies
it to the saved graphs in place. A master already composed is stripped and composed again, so a
retuned profile lands. Saving in the editor re-authors each master's surface tier set
(AcSurfaceTierSaveHook).
"""
import importlib
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from material_graph_edit import require_no_play_session

ROOT = '/Game/Mattekar/Rendition/Holtburg/'
CAPS = {
    ROOT + 'Tavern/M_Roof': 'shingle',
    ROOT + 'Town/Remaster/M_Roof': 'painted_shingle',
    ROOT + 'Town/Remaster/M_Thatch': 'thatch',
    ROOT + 'Grocer/M_Thatch': 'thatch',
    # Thin ledge caps: the deck rails, the eave fascia (which also boards the shop signs) and the well.
    ROOT + 'Tavern/M_Balcony': 'ledge',
    ROOT + 'Tavern/M_EaveFascia': 'ledge',
    ROOT + 'Fixtures/M_Well': 'ledge',
}


def apply(caps=CAPS):
    require_no_play_session('Composing winter caps')
    import surface_weather_graph
    importlib.reload(surface_weather_graph)
    graph = importlib.reload(importlib.import_module('winter_cap_graph'))
    for path, profile in caps.items():
        mat = unreal.load_asset(path)
        if not isinstance(mat, unreal.Material):
            raise RuntimeError('Not a saved master: ' + path)
        if graph.is_composed(mat):
            graph.strip_winter_cap(mat)
            if graph.is_composed(mat):
                raise RuntimeError('Winter cap did not strip from ' + path)
        graph.compose_winter_cap(mat, profile)
        errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(mat)
        if errors:
            raise RuntimeError('Winter cap shader failed on ' + path + ': ' + str(errors))
        if not unreal.EditorAssetLibrary.save_loaded_asset(mat):
            raise RuntimeError('Cannot save ' + path)
        print('WINTER_CAP_SAVED', path, profile)


if __name__ == '__main__':
    apply()
