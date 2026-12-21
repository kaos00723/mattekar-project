"""Rebuild the torn cloth and hide hangings from public SourceArt with PIE stopped."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rigid_world_art
from tools.world_art import temperate_tree_catalog as trees


def build():
    rigid_world_art.build('TornHangings', 'fibre.hlsl', trees.TORN_HANGINGS)


if __name__ == '__main__':
    build()
