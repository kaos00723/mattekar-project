"""Mirror and builder tests for MF_AcSpellScour (ue/Tools/spell_scour_material.py)."""
import importlib.util
from pathlib import Path
import re
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch


REPO = Path(__file__).resolve().parents[2]
TOOLS = REPO / "ue" / "Tools"
SCOUR_USH = REPO / "ue" / "Plugins" / "AcBridge" / "Shaders" / "Private" / "AcSpellScour.ush"


def load_module():
    spec = importlib.util.spec_from_file_location("tested_spell_scour", TOOLS / "spell_scour_material.py")
    module = importlib.util.module_from_spec(spec)
    sys.modules.pop("material_graph_edit", None)
    sys.modules.pop("precision_field", None)
    with patch.object(sys, "path", [str(TOOLS)] + sys.path):
        spec.loader.exec_module(module)
    return module


class SpellScourMaterialTests(unittest.TestCase):
    def test_slot_count_matches_shader_header(self):
        with patch.dict(sys.modules, unreal=SimpleNamespace()):
            module = load_module()
        match = re.search(r"#define\s+AC_SPELL_SCOUR_MAX_SLOTS\s+(\d+)", SCOUR_USH.read_text(encoding="ascii"))
        self.assertIsNotNone(match)
        self.assertEqual(module.SCOUR_SLOTS, int(match.group(1)))

    def test_ensure_scour_parameters_is_append_only(self):
        existing = Mock()
        existing.get_editor_property.return_value = "WorldOriginCm"
        created = []

        class FakeVectorParam:
            def __init__(self):
                self.props = {}

            def set_editor_property(self, key, value):
                self.props[key] = value

            def get_editor_property(self, key):
                return self.props[key]

        def make_param():
            item = FakeVectorParam()
            created.append(item)
            return item

        saved = []
        library = SimpleNamespace(save_loaded_asset=lambda asset: saved.append(asset))
        stub = SimpleNamespace(
            CollectionVectorParameter=make_param,
            LinearColor=lambda r, g, b, a: (r, g, b, a),
            EditorAssetLibrary=library,
        )
        with patch.dict(sys.modules, unreal=stub):
            module = load_module()
            mpc = Mock()
            mpc.get_editor_property.return_value = [existing]
            changed = module.ensure_scour_parameters(mpc)
            self.assertTrue(changed)
            self.assertEqual(len(saved), 1)
            set_args = mpc.set_editor_property.call_args[0]
            self.assertEqual(set_args[0], "vector_parameters")
            self.assertIs(set_args[1][0], existing)
            self.assertEqual(len(set_args[1]), 1 + 1 + 2 * module.SCOUR_SLOTS)

            # Re-running when all parameters exist must not modify or save MPC_AcWorld.
            mpc2 = Mock()
            mpc2.get_editor_property.return_value = set_args[1]
            self.assertFalse(module.ensure_scour_parameters(mpc2))
            self.assertEqual(len(saved), 1)

    def test_missing_world_mpc_fails_without_editing(self):
        editor = Mock()
        stub = SimpleNamespace(
            MaterialEditingLibrary=editor,
            AssetToolsHelpers=SimpleNamespace(get_asset_tools=Mock(return_value=Mock())),
            load_asset=Mock(return_value=None),
        )
        with patch.dict(sys.modules, unreal=stub):
            module = load_module()
            with self.assertRaisesRegex(RuntimeError, "MPC_AcWorld"):
                module.build_spell_scour_mf(Mock(), "/Game/MPC_AcWorld")
        self.assertEqual(editor.mock_calls, [])


if __name__ == "__main__":
    unittest.main()
