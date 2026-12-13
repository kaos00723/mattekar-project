"""Import the MIT Winter host fittings and their shared finish, with PIE stopped."""
import hashlib
import json
from pathlib import Path
import sys

import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
import authored_roof_weather
from glow_gain_graph import LIGHTING_MPC
from import_cottage_props import set_reduced_lods
from import_shared_town_art import save_material
from material_graph_edit import batch, require_no_play_session
import material_weather_intent

SOURCE = Path(__file__).resolve().parents[1] / "SourceArt/Mattekar/Rendition/WinterHosts"
DEST = "/Game/Mattekar/Rendition/Holtburg/Fixtures/Winter/"


def finish(luminous):
    mat = u.new_object(u.Material)
    edit = u.MaterialEditingLibrary

    def node(cls, x, y):
        return edit.create_material_expression(mat, cls, x, y)

    def wire(a, pin, b, socket):
        if not edit.connect_material_expressions(a, pin, b, socket):
            raise RuntimeError(f"Cannot connect {a} to {socket}")

    with batch(mat):
        color = node(u.MaterialExpressionVertexColor, -800, 0)
        rough = node(u.MaterialExpressionConstant, -380, 120)
        rough.set_editor_property("r", .62)
        if luminous:
            # The lights and paper use the same exposure-compensated dusk curve as
            # the windows. Their gain is in U. Weather already takes two MPCs on
            # the solid parts, so only those use the weather graph.
            uv = node(u.MaterialExpressionTextureCoordinate, -940, 440)
            mask = node(u.MaterialExpressionComponentMask, -710, 440)
            for channel in "rgba":
                mask.set_editor_property(channel, channel == "r")
            wire(uv, "", mask, "")
            dusk = node(u.MaterialExpressionCollectionParameter, -760, 620)
            dusk.set_editor_property("collection", u.load_asset(LIGHTING_MPC))
            dusk.set_editor_property("parameter_name", "WinterWindowGlow")
            light = node(u.MaterialExpressionMultiply, -460, 420)
            wire(mask, "", light, "A")
            wire(dusk, "", light, "B")
            glow = node(u.MaterialExpressionMultiply, -240, 300)
            wire(light, "", glow, "A")
            wire(color, "", glow, "B")
            if not edit.connect_material_property(glow, "", u.MaterialProperty.MP_EMISSIVE_COLOR):
                raise RuntimeError("Cannot wire festive lights")
        for expr, prop in [(color, u.MaterialProperty.MP_BASE_COLOR), (rough, u.MaterialProperty.MP_ROUGHNESS)]:
            if not edit.connect_material_property(expr, "", prop):
                raise RuntimeError(f"Cannot wire {prop}")
        if luminous:
            material_weather_intent.exempt(mat, "emissive")
        else:
            material_weather_intent.exterior(mat, authored_roof_weather.OAK)
    return save_material(mat, DEST + ("M_WinterWick" if luminous else "M_WinterFittings"), two_sided=True)


def import_part(name, geo, luminous, material):
    indices = geo["triangles"]
    remap = {}
    faces = []
    for i in range(0, len(indices), 3):
        face = indices[i:i+3]
        if any(geo["uvs"][v][0] > 0 for v in face) == luminous:
            faces.extend(remap.setdefault(v, len(remap)) for v in face)
    if not faces:
        return
    if luminous:
        name += "_Glow"
    mesh = u.AcHoltburgPreviewLibrary.create_grass_mesh(
        [u.Vector(*geo["vertices"][v]) for v in remap], faces,
        [u.LinearColor(*geo["colors"][v]) for v in remap], [u.Vector2D(*geo["uvs"][v]) for v in remap],
        material, DEST + "SM_" + name, vertex_color_encoding=u.AcPreviewVertexColorEncoding.AUTHORED)
    if not mesh:
        raise RuntimeError(f"Cannot import {name}")
    counts = set_reduced_lods(mesh, ((1, 1), (.5, .10), (.2, .032)))
    if not u.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False):
        raise RuntimeError(f"Cannot save {name}")
    print(name, "triangles", counts)


def build():
    require_no_play_session("Importing Winter host fittings")
    payload = json.loads((SOURCE / "payload.json").read_text(encoding="ascii"))
    if payload["spdx_license"] != "MIT" or not payload["files"]:
        raise ValueError("Invalid Winter host payload")
    solid, wick = finish(False), finish(True)
    for filename, digest in payload["files"].items():
        name = filename.removesuffix(".mesh.json")
        if not name.isalnum() or not name.isascii() or filename != name + ".mesh.json":
            raise ValueError(filename)
        data = (SOURCE / filename).read_bytes()
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"Stale Winter host payload for {name}")
        geo = json.loads(data)
        import_part(name, geo, False, solid)
        import_part(name, geo, True, wick)


if __name__ == "__main__":
    build()
