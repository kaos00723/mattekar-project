"""Rebuild the Marae broadleaf and its bare crown from public SourceArt."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_winter_trees import build as build_winter
from import_twin_trunk_tree import build

build('temperate-marae-broadleaf', 'M_temperate_marae_broadleaf')
build_winter('temperate-marae-broadleaf')
