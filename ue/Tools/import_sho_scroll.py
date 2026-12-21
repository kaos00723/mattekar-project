"""Import the Sho shop cloths in a rendering editor outside PIE."""

import hashlib
import json
import sys
from pathlib import Path

import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
import authored_roof_weather as weather
from import_cottage_props import promote, require
from import_gharundim_signs import build_mesh, import_relief
from import_shop_signs import import_painting
from material_graph_edit import batch, quiet, require_no_play_session
from sign_materials import graph_nodes

ROOT = "/Game/Mattekar/Rendition/WorldArt/Signs/Sho/"
SOURCE = Path(__file__).resolve().parents[1] / "SourceArt/Mattekar/Rendition/WorldArt/Signs/Sho"


def finish(painting=None):
    mat = u.new_object(u.Material)
    with batch(mat) as graph:
        quiet(mat, "used_with_instanced_static_meshes", True)
        expr, bind, custom = graph_nodes(mat)
        color = expr("VertexColor")
        detail = expr(
            "TextureSample",
            texture=require(ROOT + "T_Reed"),
            sampler_type=u.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR,
        )
        if painting:
            uv = expr("TextureCoordinate")
            # Leave the cut edges of the atlas outside the visible weave.
            weave = expr("Multiply", const_b=0.48)
            offset = expr("Add")
            lower = expr("Constant2Vector", r=0.0, g=0.51)
            ed = u.MaterialEditingLibrary
            assert ed.connect_material_expressions(uv, "", weave, "A")
            assert ed.connect_material_expressions(weave, "", offset, "A")
            assert ed.connect_material_expressions(lower, "", offset, "B")
            assert ed.connect_material_expressions(offset, "", detail, "UVs")
            ink = expr(
                "TextureSampleParameter2D",
                parameter_name="Painting",
                texture=painting,
                sampler_type=u.MaterialSamplerType.SAMPLERTYPE_COLOR,
            )
            custom(
                "BASE_COLOR",
                """
                float3 binding = float3(.179,.204,.269);
                float3 fibre = lerp(T.rgb,binding,C.g);
                float thread = 1.+.51*(D.b-.5);
                return fibre*thread*C.r;""",
                C=color,
                T=ink,
                D=detail,
            )
            custom("NORMAL", "return normalize(float3((D.xy*2.-1.)*.39,1.));", D=detail)
            bind("ROUGHNESS", expr("Constant", r=0.91))
            name = "M_PaintedHemp"
        else:
            custom(
                "BASE_COLOR",
                """
                float lashing = smoothstep(.12,.28,C.g);
                float age = saturate(.8*D.b+.52*C.r-.32);
                float3 culm = lerp(float3(.043,.018,.006),float3(.411,.223,.077),age);
                float3 cord = lerp(float3(.022,.008,.004),float3(.081,.028,.012),D.b);
                return lerp(culm,cord,lashing)*(.32+.91*C.r);""",
                C=color,
                D=detail,
            )
            custom("NORMAL", "return normalize(float3((D.xy*2.-1.)*.54,1.));", D=detail)
            custom("ROUGHNESS", "return .62+.25*C.g-.14*D.b;", C=color, D=detail)
            name = "M_Bamboo"
        bind("SPECULAR", expr("Constant", r=0.22))
        weather.compose_exterior(mat, {"response": weather.OAK, "allow_snow": True})
    if graph.errors:
        raise RuntimeError(str(graph.errors))
    return promote(mat, "/Game/Mattekar/Rendition/WorldArt/Sho/Signs/" + name)


def build():
    require_no_play_session("Building Sho shop cloths")
    files = json.loads((SOURCE / "scroll-provenance.json").read_bytes())["files"]
    for name, digest in files.items():
        if hashlib.sha256((SOURCE / name).read_bytes()).hexdigest() != digest:
            raise ValueError("Payload mismatch: " + name)
    for name in files:
        if name.startswith("0x"):
            import_painting(SOURCE / name, "T_" + name[2:-4])
    import_relief("Reed", SOURCE, ROOT)
    crane = require("/Game/Mattekar/Rendition/WorldArt/Signs/ShopSigns/T_050013EC")
    build_mesh("Scroll", {"Bamboo": finish(), "Plaque": finish(crane)}, (800, 1900, 4600), SOURCE, ROOT)
    u.log("SHO_SCROLL PASS")


if __name__ == "__main__":
    build()
