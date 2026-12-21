"""Rebuild the rigid hanging roots and cave drips from public SourceArt with PIE stopped."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rigid_world_art
from tools.world_art import temperate_tree_catalog as trees


def build():
    rigid_world_art.build('HangingRoots', 'root_skin.hlsl', trees.HANGING_ROOTS)


if __name__ == '__main__':
    build()
