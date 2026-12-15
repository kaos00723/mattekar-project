"""Import Sho reed shades from the paired MIT art-lab export with PIE stopped."""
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
import precision_field
from surface_weather_graph import build_dissolve_dither
from volcanic_conifer_material import custom

SOURCE = Path(__file__).resolve().parents[1] / "SourceArt/Mattekar/Rendition/ReedShades"
DEST = "/Game/Mattekar/Rendition/Holtburg/Fixtures/ReedShades/"
MESHES = ("ReedShade", "ReedShadeShort", "ReedShadeRolled")


def finish():
    mat = u.new_object(u.Material)
    edit = u.MaterialEditingLibrary
    prop = u.MaterialProperty

    def node(cls, x=0, y=0):
        return edit.create_material_expression(mat, cls, x, y)

    def weather(name):
        param = node(u.MaterialExpressionCollectionParameter)
        param.set_editor_property("collection", u.load_asset("/Game/Mattekar/RuntimeContent/MPC_AcWeather"))
        param.set_editor_property("parameter_name", name)
        return param

    def output(expr, channel):
        if not edit.connect_material_property(expr, "", channel):
            raise RuntimeError(f"Cannot wire {channel}")

    with batch(mat) as graph:
        mat.set_editor_property("blend_mode", u.BlendMode.BLEND_MASKED)
        mat.set_editor_property("two_sided", True)
        paint = node(u.MaterialExpressionVertexColor)
        weave = custom(mat, "Split cane and lashings", (SOURCE / "reed_weave.hlsl").read_text("ascii"),
                       [("Tint", paint, ""), ("UV", node(u.MaterialExpressionTextureCoordinate), "")])
        output(weave, prop.MP_BASE_COLOR)
        roughness = node(u.MaterialExpressionConstant)
        roughness.set_editor_property("r", .76)
        output(roughness, prop.MP_ROUGHNESS)

        origin = precision_field.add_world_origin_cm(node, "/Game/Mattekar/RuntimeContent/MPC_AcWorld", -840, 850)
        position = node(u.MaterialExpressionAdd)
        if not (edit.connect_material_expressions(node(u.MaterialExpressionObjectPositionWS), "", position, "A")
                and edit.connect_material_expressions(origin, "", position, "B")):
            raise RuntimeError("Cannot wire reed wind position")
        wind = custom(mat, "Weighted hem", (SOURCE / "reed_wind.hlsl").read_text("ascii"),
                      [("Flex", paint, "A"), ("Position", position, ""), ("Time", node(u.MaterialExpressionTime), ""),
                       ("Wind", weather("BiomeWind"), ""), ("PhaseOffset", weather("WindPhaseOffset"), ""),
                       ("Reduced", weather("BiomeReducedMotion"), "")])
        wind.set_editor_property("include_file_paths", ["/Plugin/AcBridge/Private/AcWindField.ush"])
        output(wind, prop.MP_WORLD_POSITION_OFFSET)

        fade = node(u.MaterialExpressionScalarParameter)
        fade.set_editor_property("parameter_name", "ShadeFade")
        fade.set_editor_property("use_custom_primitive_data", True)
        fade.set_editor_property("primitive_data_index", 0)  # UAcWinterFestiveDomain::ReconcileHosted
        coverage = node(u.MaterialExpressionOneMinus)
        if not edit.connect_material_expressions(fade, "", coverage, ""):
            raise RuntimeError("Cannot wire ShadeFade")
        output(build_dissolve_dither(mat, coverage), prop.MP_OPACITY_MASK)
        material_weather_intent.exterior(mat, authored_roof_weather.OAK)
    if graph.errors:
        raise RuntimeError(str(graph.errors))
    return save_material(mat, DEST + "M_ReedShade", two_sided=True)


def build():
    require_no_play_session("Importing reed shades")
    payload = json.loads((SOURCE / "payload.json").read_bytes())
    if payload["spdx_license"] != "MIT":
        raise ValueError("Invalid reed shade license")
    for name in ["reed_weave.hlsl", "reed_wind.hlsl"] + [m + ".mesh.json" for m in MESHES]:
        if hashlib.sha256((SOURCE / name).read_bytes()).hexdigest() != payload["files"][name]:
            raise ValueError(f"Stale reed shade export for {name}")
    material = finish()
    for name in MESHES:
        geo = json.loads((SOURCE / (name + ".mesh.json")).read_bytes())
        path = DEST + "SM_" + name
        if u.EditorAssetLibrary.does_asset_exist(path):
            u.load_asset(path)
        mesh = u.AcHoltburgPreviewLibrary.create_grass_mesh(
            [u.Vector(*p) for p in geo["vertices"]], geo["triangles"],
            [u.LinearColor(*c) for c in geo["colors"]], [u.Vector2D(*uv) for uv in geo["uvs"]],
            material, path, vertex_color_encoding=u.AcPreviewVertexColorEncoding.AUTHORED)
        if not mesh or mesh.get_material(0) != material:
            raise RuntimeError(f"Cannot import {name}")
        counts = set_reduced_lods(mesh, ((1, 1), (.6, .08), (.3, .032)))
        if not u.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False):
            raise RuntimeError(f"Cannot save {name}")
        print(name, "triangles", counts)


if __name__ == "__main__":
    build()
