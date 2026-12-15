"""Fixture tests for ue/Tools/import_sack_variants.py (#8402)."""
import json
import math
from pathlib import Path
import sys
import tempfile
import unittest

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
UE_TOOLS = ROOT / 'ue' / 'Tools'
if str(UE_TOOLS) not in sys.path:
    sys.path.insert(0, str(UE_TOOLS))

import import_sack_variants  # noqa: E402


def _add_triangle(vertices, uvs, triangles, world_pts, uv_pts):
    base = len(vertices)
    vertices.extend(world_pts)
    uvs.extend(uv_pts)
    triangles.extend((base, base + 1, base + 2))


def _quad_uv(u0, v0, u1, v1):
    return ((u0, v0), (u1, v0), (u0, v1))


def _build_fixture_mesh(path):
    """Build a small synthetic sack mesh covering every rope/cloth classification boundary."""
    vertices = []
    uvs = []
    triangles = []

    # Pair belly triangles symmetrically across X/Y so the vertex centroid sits at (0, 0).
    _add_triangle(
        vertices, uvs, triangles,
        ((10.0, 0.0, 20.0), (14.0, 0.0, 20.0), (10.0, 4.0, 20.0)),
        _quad_uv(0.04, 0.04, 0.24, 0.24),
    )
    _add_triangle(
        vertices, uvs, triangles,
        ((-10.0, 0.0, 20.0), (-14.0, 0.0, 20.0), (-10.0, -4.0, 20.0)),
        _quad_uv(0.04, 0.04, 0.24, 0.24),
    )
    # Fine shoulder crease outside the hanging-tail azimuth sector (azimuth ~0 deg): must stay cloth.
    _add_triangle(
        vertices, uvs, triangles,
        ((10.0, 0.0, 48.0), (10.5, 0.0, 48.0), (10.0, 0.5, 48.0)),
        _quad_uv(0.04, 0.54, 0.24, 0.74),
    )
    # Coarse cloth fold inside the tail azimuth sector (~130 deg) with area > ROPE_MAX_TRI_AREA_CM2: must stay cloth.
    rad = math.radians(130.0)
    tx, ty = 10.0 * math.cos(rad), 10.0 * math.sin(rad)
    _add_triangle(
        vertices, uvs, triangles,
        ((tx, ty, 48.0), (tx + 2.5, ty, 48.0), (tx, ty + 2.5, 48.0)),
        _quad_uv(0.34, 0.54, 0.54, 0.74),
    )
    # Fine neck coil triangle inside Z in [56.8, 63.1] cm: must classify as rope.
    _add_triangle(
        vertices, uvs, triangles,
        ((4.0, 0.0, 60.0), (4.5, 0.0, 60.0), (4.0, 0.5, 60.0)),
        _quad_uv(0.54, 0.04, 0.74, 0.24),
    )
    # Fine hanging rope tail triangle inside Z in [42.0, 56.8] cm and azimuth ~130 deg: must classify as rope.
    _add_triangle(
        vertices, uvs, triangles,
        ((tx, ty, 48.0), (tx + 0.5, ty, 48.0), (tx, ty + 0.5, 48.0)),
        _quad_uv(0.68, 0.54, 0.88, 0.74),
    )

    payload = {'parts': {'sack': {'vertices': vertices, 'uvs': uvs, 'triangles': triangles}}}
    path.write_text(json.dumps(payload), encoding='ascii')


class SackVariantsFixtureTests(unittest.TestCase):
    def test_rope_mask_and_palette_shift_preserve_cord_and_cloth_separation(self):
        with tempfile.TemporaryDirectory(prefix='test_sack_variants_') as tmp:
            root = Path(tmp)
            source_dir = root / 'src'
            out_dir = root / 'out'
            source_dir.mkdir()
            mesh_path = source_dir / 'sack-meshy.json'
            _build_fixture_mesh(mesh_path)

            # Paint midtone burlap (128, 109, 41) with a darker vertical stripe in the belly quadrant
            # to verify weave luminance contrast is preserved.
            base = np.full((64, 64, 3), (128, 109, 41), dtype=np.uint8)
            base[5:12, 5:8] = (64, 54, 20)
            Image.fromarray(base, mode='RGB').save(source_dir / 'sack-base.png', format='PNG')

            mask = import_sack_variants.build_rope_mask(mesh_path, (64, 64))
            # Sample well inside each right-triangle's UV footprint.
            belly_px = (6, 6)
            belly_bright_px = (10, 6)
            off_azimuth_fold_px = (6, 38)
            coarse_tail_cloth_px = (25, 38)
            coil_px = (38, 6)
            tail_px = (47, 38)

            self.assertFalse(bool(mask[belly_px[1], belly_px[0]]))
            self.assertFalse(bool(mask[off_azimuth_fold_px[1], off_azimuth_fold_px[0]]))
            self.assertFalse(bool(mask[coarse_tail_cloth_px[1], coarse_tail_cloth_px[0]]))
            self.assertTrue(bool(mask[coil_px[1], coil_px[0]]))
            self.assertTrue(bool(mask[tail_px[1], tail_px[0]]))

            written = import_sack_variants.generate_textures(out_dir, source_dir=source_dir)
            self.assertEqual(set(written.keys()), {'crimson_sack', 'black_sack'})

            crimson = np.asarray(Image.open(written['crimson_sack']).convert('RGB'), dtype=np.int32)
            black = np.asarray(Image.open(written['black_sack']).convert('RGB'), dtype=np.int32)

            # Crimson cloth: strong red dominance, darker stripe stays darker than midtone weave.
            c_dark = crimson[belly_px[1], belly_px[0]]
            c_mid = crimson[belly_bright_px[1], belly_bright_px[0]]
            self.assertGreater(c_mid[0], c_mid[1] * 4)
            self.assertGreater(c_mid[0], c_mid[2] * 3)
            self.assertLess(c_dark[0], c_mid[0])
            # Off-azimuth crease and coarse shoulder cloth match crimson cloth, not pale cord.
            np.testing.assert_array_equal(crimson[off_azimuth_fold_px[1], off_azimuth_fold_px[0]], c_mid)
            np.testing.assert_array_equal(crimson[coarse_tail_cloth_px[1], coarse_tail_cloth_px[0]], c_mid)
            # Crimson neck coil and hanging tail: desaturated pale flax cord, brighter than cloth.
            for pt in (coil_px, tail_px):
                cord = crimson[pt[1], pt[0]]
                self.assertLess(int(cord.max() - cord.min()), 25)
                self.assertGreater(int(cord.mean()), int(c_mid.mean()) + 60)

            # Black cloth: dark cool-neutral charcoal, darker stripe stays darker.
            b_dark = black[belly_px[1], belly_px[0]]
            b_mid = black[belly_bright_px[1], belly_bright_px[0]]
            self.assertLess(int(b_mid.max()), 55)
            self.assertLess(int(b_mid.max() - b_mid.min()), 12)
            self.assertLess(int(b_dark.mean()), int(b_mid.mean()))
            np.testing.assert_array_equal(black[off_azimuth_fold_px[1], off_azimuth_fold_px[0]], b_mid)
            np.testing.assert_array_equal(black[coarse_tail_cloth_px[1], coarse_tail_cloth_px[0]], b_mid)
            # Black neck coil and hanging tail: warm golden-tan hemp rope, much brighter than charcoal cloth.
            for pt in (coil_px, tail_px):
                cord = black[pt[1], pt[0]]
                self.assertGreater(cord[0], cord[1])
                self.assertGreater(cord[1], cord[2] * 1.5)
                self.assertGreater(int(cord.mean()), int(b_mid.mean()) + 60)


if __name__ == '__main__':
    unittest.main()
