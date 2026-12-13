"""Import the single Spring sprig fitted to the remastered Holtburg well."""
import hashlib
import json
from pathlib import Path
import sys

import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
import authored_roof_weather
from import_cottage_props import set_reduced_lods
from import_shared_town_art import save_material
from material_graph_edit import batch, require_no_play_session
import material_weather_intent

SOURCE = Path(__file__).resolve().parents[1] / "SourceArt/Mattekar/Rendition/Holtburg/SpringPosy"
FIXTURES = "/Game/Mattekar/Rendition/Holtburg/Fixtures/"


def build():
    require_no_play_session("Importing the Spring posy")
    payload = json.loads((SOURCE / "payload.json").read_text(encoding="ascii"))
    data = (SOURCE / "posy.mesh.json").read_bytes()
    if payload["spdx_license"] != "MIT" or hashlib.sha256(data).hexdigest() != payload["files"]["posy.mesh.json"]:
        raise ValueError("Invalid Spring posy payload")
    geometry = json.loads(data)
    mat = u.new_object(u.Material)
    edit = u.MaterialEditingLibrary
    with batch(mat):
        color = edit.create_material_expression(mat, u.MaterialExpressionVertexColor, -500, 0)
        rough = edit.create_material_expression(mat, u.MaterialExpressionConstant, -500, 170)
        rough.set_editor_property("r", 0.76)
        if not (edit.connect_material_property(color, "", u.MaterialProperty.MP_BASE_COLOR) and
                edit.connect_material_property(rough, "", u.MaterialProperty.MP_ROUGHNESS)):
            raise RuntimeError("Cannot wire the posy finish")
        material_weather_intent.exterior(mat, authored_roof_weather.OAK)
    finish = save_material(mat, FIXTURES + "M_SpringPosy", two_sided=True)
    mesh = u.AcHoltburgPreviewLibrary.create_grass_mesh(
        [u.Vector(*point) for point in geometry["vertices"]], geometry["triangles"],
        [u.LinearColor(*color) for color in geometry["colors"]],
        [u.Vector2D(*uv) for uv in geometry["uvs"]], finish, FIXTURES + "SM_SpringPosy",
        vertex_color_encoding=u.AcPreviewVertexColorEncoding.AUTHORED)
    if not mesh:
        raise RuntimeError("Cannot import Spring posy")
    counts = set_reduced_lods(mesh, ((1, 1), (.45, .16), (.13, .045)))
    if not u.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False):
        raise RuntimeError("Cannot save Spring posy")
    print("Spring posy triangles", counts)


if __name__ == "__main__":
    build()
