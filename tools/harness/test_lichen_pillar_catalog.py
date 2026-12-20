"""Base must build the same catalog before and after a source texture LFS pull."""
import hashlib
import json
from pathlib import Path
import tempfile
import unittest

from tools.world_art import lichen_pillar_catalog as pillars


class LichenPillarCatalogTests(unittest.TestCase):
    def test_texture_pointers_preserve_base_but_require_download_for_import(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            assets = {asset: dict(triangles=[64,32,16,8],screen_sizes=[1,.5,.25,.125])
                      for asset in pillars.ROUTES.values()}
            names = [asset+'.mesh.json' for asset in assets]
            names.extend(('lichen.hlsl','lichen-pigment.png','lichen-relief.png'))
            files = {}
            for name in names:
                data = name.encode('ascii')
                (root/name).write_bytes(data)
                files[name] = hashlib.sha256(data).hexdigest()
            payload = dict(schema='mattekar.lichen-pillars.v1',provenance='ProjectAuthored',
                           spdx_license='MIT',generated_collision='None',routes=pillars.ROUTES,
                           coordinate_system='UE-local-centimetres-clockwise',assets=assets,files=files)
            (root/'payload.json').write_text(json.dumps(payload),encoding='ascii')
            downloaded = pillars.build_specs(root)
            for image in root.glob('*.png'):
                digest = files[image.name]
                size = image.stat().st_size
                image.write_bytes(f'version https://git-lfs.github.com/spec/v1\noid sha256:{digest}\n'
                                  f'size {size}\n'.encode('ascii'))
            self.assertEqual(downloaded,pillars.build_specs(root))
            with self.assertRaises(ValueError):
                pillars.validate_source(root)
            pigment = root/'lichen-pigment.png'
            pigment.write_bytes(pigment.read_bytes().replace(files[pigment.name].encode('ascii'),b'0'*64))
            with self.assertRaises(ValueError):
                pillars.build_specs(root)
