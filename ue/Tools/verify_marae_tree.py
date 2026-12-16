"""Verify the Marae broadleaf LODs, winding, single bole and saved materials."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from verify_twin_trunk_tree import verify

verify('temperate-marae-broadleaf', 'M_temperate_marae_broadleaf',
       stem_x=(-75, 75), stem_height=200, minimum_depth=270)
