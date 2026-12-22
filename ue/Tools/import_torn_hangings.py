"""Rebuild the torn cloth and hide hangings from public SourceArt with PIE stopped."""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hanging_cloth_motion
import rigid_world_art
from import_rail_furnishings import import_map
from outdoor_sky_share import share_sky
from tools.world_art import temperate_tree_catalog as trees

ROOT = '/Game/Mattekar/Rendition/WorldArt/TornHangings'
SOURCE = trees.SOURCE.with_name('TornHangings')
# Axe hides are cut from their own painted sheet. The other cloths share one.
PENNONS = ('ochre-pennon', 'split-pennon')


def hang(node, bindings):
    hanging_cloth_motion.hang(bindings['P'].get_outer(), bindings)
    return ''


def gild(node, bindings):
    # Field 7 of the sheet is the gold leaf of the banner rods.
    return hang(node, bindings) + 'const float GiltField = 7;\n' + (SOURCE / 'gilt.hlsl').read_text(encoding='ascii')


def build_pennons():
    paint = import_map(ROOT, SOURCE, 'T_AxePelt', unreal.TextureCompressionSettings.TC_BC7, True)
    finish = rigid_world_art.material(ROOT, SOURCE / 'axe-pelt.hlsl', devices=paint, master='M_AxePennon',
                                      finish=hang, cutout=True, metal=True)
    for asset in PENNONS:
        rigid_world_art.install(asset, finish, ROOT, SOURCE)


def build():
    cloths = {key: asset for key, asset in trees.TORN_HANGINGS.items() if asset not in PENNONS}
    rigid_world_art.build('TornHangings', 'fibre.hlsl', cloths, finish=gild, metal=True,
                          motion=share_sky)
    build_pennons()


if __name__ == '__main__':
    build()
