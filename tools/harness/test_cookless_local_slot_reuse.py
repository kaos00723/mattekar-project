"""An unchanged DAT source whose slot is already active reuses its Local set after a cheap check
instead of assembling and activating again (issue #8016); anything changed still assembles."""

import hashlib
import os
from pathlib import Path
import tempfile
import unittest
from unittest import mock

from tools.biome import provider_catalog_v1 as restored_environment
from tools.harness.restored_texture_fixtures import write_restored_manifests
from tools.rendition import cookless_install_v1
from tools.rendition import production_pack_v1 as production
from tools.rendition.combined_install_v1 import build_combined_catalog

ROOT = Path(__file__).resolve().parents[2]


def write_loose_root(cache: Path) -> Path:
    loose_root = cache / "AcAssets"
    for name in production.RUNTIME_LOOSE_FILES:
        path = loose_root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"x" + name.encode("ascii"))
    (loose_root / restored_environment.BINDINGS_RELATIVE_PATH).write_bytes(
        (ROOT / "tools" / "biome" / "data" / "species_bindings_v1.json").read_bytes())
    write_restored_manifests(loose_root)
    return loose_root


class UnchangedSlotTests(unittest.TestCase):
    def test_an_active_unchanged_slot_is_reused_and_a_replaced_file_is_not(self):
        with tempfile.TemporaryDirectory() as temporary:
            repo = Path(temporary).resolve()
            cache = repo / "cache"
            loose_root = write_loose_root(cache)
            base = hashlib.sha256(b"base").hexdigest()

            def install(version):
                return cookless_install_v1._prepare_local_set(repo, repo / version, base, cache_root=cache)

            with mock.patch.object(cookless_install_v1, "_python_closure_fingerprint",
                                   return_value="fixture recipe"), \
                    mock.patch.object(production, "validated_base_content_id", return_value=base), \
                    mock.patch.object(cookless_install_v1, "build_combined_catalog",
                                      wraps=build_combined_catalog) as build, \
                    mock.patch.object(cookless_install_v1.activation, "activate",
                                      wraps=cookless_install_v1.activation.activate) as activate, \
                    mock.patch.object(cookless_install_v1.activation, "recover",
                                      wraps=cookless_install_v1.activation.recover) as recover:
                first = install("version1")
                self.assertEqual((build.call_count, activate.call_count), (1, 1))

                # The same version and source again: no assembly, activation or full recovery.
                self.assertEqual(install("version1"), first)
                self.assertEqual((build.call_count, activate.call_count, recover.call_count), (1, 1, 1))

                # A Base replaced since the caller read its id fails the reuse, as activation does.
                with mock.patch.object(production, "validated_base_content_id",
                                       return_value=hashlib.sha256(b"newer Base").hexdigest()):
                    with self.assertRaisesRegex(production.ProductionPackError, "Base identity changed"):
                        install("version1")

                # A file replaced by one with the same size and mtime is a new file: the cheap
                # check refuses it and the set is assembled and activated from the new bytes.
                path = loose_root / "runtime-item-icons.accontent"
                original = path.stat()
                altered = path.with_suffix(".new")
                altered.write_bytes(b"y" + path.read_bytes()[1:])
                os.utime(altered, ns=(original.st_atime_ns, original.st_mtime_ns))
                os.replace(altered, path)
                changed = install("version1")
                self.assertNotEqual(changed, first)
                self.assertEqual((build.call_count, activate.call_count), (2, 2))


if __name__ == "__main__":
    unittest.main()
