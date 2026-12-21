"""Import the Sho town marker in a rendering editor outside PIE."""

import hashlib
import json
import sys
from pathlib import Path

import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
import authored_roof_weather as weather
from import_cottage_props import promote, require
from import_gharundim_signs import build_mesh, import_relief
from material_graph_edit import batch, quiet, require_no_play_session
from sign_materials import graph_nodes

ROOT = "/Game/Mattekar/Rendition/WorldArt/Signs/Sho/"
SOURCE = Path(__file__).resolve().parents[1] / "SourceArt/Mattekar/Rendition/WorldArt/Signs/Sho"


def stone(painting):
    mat = u.new_object(u.Material)
    ed = u.MaterialEditingLibrary
    with batch(mat) as graph:
        quiet(mat, "used_with_instanced_static_meshes", True)

        expr, bind, custom = graph_nodes(mat)
        color = expr("VertexColor")
        uv = expr("TextureCoordinate")
        detail = expr(
            "TextureSample",
            texture=require(ROOT + "T_Granite"),
            sampler_type=u.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR,
        )
        tex = expr(
            "TextureSampleParameter2D",
            parameter_name="Painting",
            texture=painting,
            sampler_type=u.MaterialSamplerType.SAMPLERTYPE_COLOR,
        )
        # Shoushi is the preview default. Placed stones receive the measured
        # flanking panel colour for their town from the fitted sign.
        stone_colour = expr(
            "VectorParameter",
            parameter_name="Stone",
            default_value=u.LinearColor(0.1845, 0.2195, 0.0931, 1.0),
        )
        # Fit the inscription within the recessed shaft. Stone coordinates remain
        # proportional to distance on the cap, independently of the inscription.
        for sample, code in (
            (tex, "return float2(U.x,clamp(.099+(U.y-.078)*1.133,.025,.852));"),
            (detail, "return float2(U.x*1.32,U.y);"),
        ):
            node = expr("Custom", code=code, output_type=u.CustomMaterialOutputType.CMOT_FLOAT2)
            pin = u.CustomInput()
            quiet(pin, "input_name", "U")
            node.set_editor_property("inputs", [pin])
            assert ed.connect_material_expressions(uv, "", node, "U")
            assert ed.connect_material_expressions(node, "", sample, "UVs")
        custom(
            "BASE_COLOR",
            """
            float ledge = smoothstep(.733,.854,U.y);
            float recess = 1.-smoothstep(.52,.8,C.r);
            float moss = smoothstep(.54,.78,Cavity+.17*ledge+.12*recess-.23*C.g);
            float3 rough = lerp(S.rgb, dot(S.rgb,float3(.2126,.7152,.0722)).xxx,.24);
            rough *= float3(1.,1.,1.075);
            float cut = 1.-smoothstep(.029,.078,T.g);
            float3 ink = lerp(float3(.017,.014,.009),float3(.17,.021,.009),smoothstep(.031,.105,T.r-T.g));
            float3 stain = lerp(rough*1.19,min(T.rgb,float3(.245,.25,.202)),.13);
            // The border below the lettering is part of the former painted plinth.
            cut *= 1.-smoothstep(.731,.744,U.y);
            float3 honed = lerp(stain,ink,cut);
            float3 granite = lerp(rough,honed,C.g);
            float grit = max(.4,1.+(D.b-.5)*lerp(1.21,.42,C.g));
            float3 rock = lerp(granite,float3(.066,.072,.029),moss*.67);
            return rock*grit*C.r*(1.-.24*ledge);""",
            U=uv,
            T=tex,
            C=color,
            D=detail,
            Cavity=detail,
            S=stone_colour,
        )
        custom(
            "NORMAL",
            """
            float2 dx = ddx(U.xy), dy = ddy(U.xy);
            float ink = smoothstep(.024,.105,T.g);
            float2 cut = dx*ddx(ink)+dy*ddy(ink);
            float scale = max(.000001,dot(dx,dx)+dot(dy,dy));
            float2 bevel = clamp(.005*cut/scale,-.65,.65);
            float2 stone = (D.xy*2.-1.)*lerp(.69,.26,C.g);
            return normalize(float3(stone - bevel*C.g,1.));""",
            U=uv,
            D=detail,
            C=color,
            T=tex,
        )
        custom("ROUGHNESS", "return .85-.15*C.g+.12*(.5-D.b);", C=color, D=detail)
        bind("SPECULAR", expr("Constant", r=0.23))
        weather.compose_exterior(mat, {"response": weather.STONE, "allow_snow": True})
    if graph.errors:
        raise RuntimeError(str(graph.errors))
    return promote(mat, "/Game/Mattekar/Rendition/WorldArt/Sho/Signs/M_InscribedGranite")


def build():
    require_no_play_session("Building Sho town marker")
    for name, digest in json.loads((SOURCE / "provenance.json").read_bytes())["files"].items():
        if hashlib.sha256((SOURCE / name).read_bytes()).hexdigest() != digest:
            raise ValueError("Payload mismatch: " + name)
    import_relief("Granite", SOURCE, ROOT)
    plaque = stone(require("/Game/Mattekar/Rendition/WorldArt/Signs/TownBanners/T_08000CFB"))
    build_mesh("Marker", {"Plaque": plaque}, (1800, 3800, 7500), SOURCE, ROOT)
    u.log("SHO_MARKER PASS")


if __name__ == "__main__":
    build()
