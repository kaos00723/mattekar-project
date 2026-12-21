"""Import the projecting Aluvian board in a rendering editor outside PIE."""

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

ROOT = "/Game/Mattekar/Rendition/WorldArt/Signs/Aluvian/"
SOURCE = Path(__file__).resolve().parents[1] / "SourceArt/Mattekar/Rendition/WorldArt/Signs/Aluvian"


TAVERN = "/Game/Mattekar/Rendition/Holtburg/Tavern/"


def oak(painting):
    mat = u.new_object(u.Material)
    ed = u.MaterialEditingLibrary
    with batch(mat) as graph:
        quiet(mat, "used_with_instanced_static_meshes", True)

        expr, bind, custom = graph_nodes(mat)
        color = expr("VertexColor")
        # The same height field drives light response and wear. RG encodes
        # tangent slopes, B is patina and A holds recessed pits and fibres.
        detail = expr(
            "TextureSample",
            texture=require(ROOT + "T_Hewn"),
            sampler_type=u.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR,
        )
        coord = expr("TextureCoordinate")
        atlas = expr(
            "Custom",
            code="return float2(U.x,U.y*(C.g>.75?.5:1.));",
            output_type=u.CustomMaterialOutputType.CMOT_FLOAT2,
        )
        pins = []
        for key in ["U", "C"]:
            pin = u.CustomInput()
            quiet(pin, "input_name", key)
            pins.append(pin)
        atlas.set_editor_property("inputs", pins)
        assert ed.connect_material_expressions(coord, "", atlas, "U")
        assert ed.connect_material_expressions(color, "", atlas, "C")
        assert ed.connect_material_expressions(atlas, "", detail, "UVs")
        tex = expr(
            "TextureSampleParameter2D",
            parameter_name="Painting",
            texture=painting,
            sampler_type=u.MaterialSamplerType.SAMPLERTYPE_COLOR,
        )
        wood = expr("TextureObject", texture=require(TAVERN + "T_Board_wall_base"))
        # Measured ground sRGB 104/55/17 -> 80/51/16. Protect bright gold and saturated ruby.
        custom(
            "BASE_COLOR",
            """
            // Use the fascia's oak finish, rotated down the horizontal planks.
            float row = min(4.,floor(5.*U.y));
            float2 uv = float2((row+1.08+.84*frac(5.*U.y))/8., U.x*185./280.+.18*row);
            // Across a saw cut use the mean oak colour under the rings and checks.
            float3 wood = Texture2DSampleGrad(W,WSampler,uv,ddx(U.yx)*float2(.525,.661),ddy(U.yx)*float2(.525,.661)).rgb;
            if (C.g < .75) wood = Texture2DSampleLevel(W,WSampler,float2(.56,.34),6.).rgb;
            float3 timber = pow(max(wood,.001),.95)*float3(.80,.67,.50);
            float pores = (D.b-.5)*1.39;
            if (C.g < .75) return timber * max(.14,1.+1.24*pores);
            float ground = (1.-smoothstep(.18,.42,T.r))*smoothstep(.04,.17,T.g/max(.001,T.r));
            float3 emblem = T.rgb*lerp(float3(1,1,1),float3(.585,.866,.92),ground);
            float3 oxide = float3(.065,.021,.006);
            float ruby = 1.-smoothstep(.055,.16,T.g/max(.001,T.r));
            float pigment = smoothstep(.13,.38,T.r);
            float3 paint = emblem * lerp(.95,.64,pigment) * (1.+.79*pores);
            paint *= lerp(float3(1,1,1),float3(.76,.56,.90),ruby*pigment);
            float3 glaze = float3(.32,.008,.021)*(1.+pores);
            float streak = smoothstep(.43,.63,D.b)*smoothstep(.38,.82,T.r);
            paint = lerp(paint,glaze,.56*ruby*streak);
            paint = lerp(paint,timber*1.09,.91*ground);
            float chip = saturate(Cavity*1.7)*(1.-smoothstep(.58,.66,Cavity));
            float3 board = lerp(paint,timber,chip);
            return lerp(board,oxide,smoothstep(.64,1.,Cavity)*.85);""",
            T=tex,
            C=color,
            D=detail,
            Cavity=detail,
            U=coord,
            W=wood,
        )
        custom("NORMAL", "return normalize(float3((2.*D.xy-1.)*(C.g>.75?.19:.83),1.));", D=detail, C=color)
        custom("ROUGHNESS", "return C.g>.75 ? .92+.06*Cavity : .76+.16*Cavity;", Cavity=detail, C=color)
        bind("SPECULAR", expr("Constant", r=0.16))
        weather.compose_exterior(mat, {"response": weather.OAK, "allow_snow": True})
    if graph.errors:
        raise RuntimeError(str(graph.errors))
    return promote(mat, "/Game/Mattekar/Rendition/WorldArt/Aluvian/Signs/M_ProjectingOak")


def build():
    require_no_play_session("Building projecting sign")
    for name, digest in json.loads((SOURCE / "provenance.json").read_bytes())["files"].items():
        if hashlib.sha256((SOURCE / name).read_bytes()).hexdigest() != digest:
            raise ValueError("Payload mismatch: " + name)
    import_painting(SOURCE / "0x05002A99.png", "T_05002A99")
    import_relief("Hewn", SOURCE, ROOT)
    materials = {
        "Frame": require(TAVERN + "M_EaveFascia"),
        "Iron": require("/Game/Mattekar/Rendition/WorldArt/Gharundim/Signs/M_Forge"),
        "Plaque": oak(require("/Game/Mattekar/Rendition/WorldArt/Signs/ShopSigns/T_05002A99")),
    }
    build_mesh("Projecting", materials, (1500, 3500, 7500), SOURCE, ROOT)
    u.log("PROJECTING_SIGN PASS")


if __name__ == "__main__":
    build()
