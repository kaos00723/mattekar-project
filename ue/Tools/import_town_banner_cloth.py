"""Build the cloth of the Aluvian town banners and its wind. Run with PIE stopped.

The oak frame nails each sheet to the head rail and to the lower batten, one sheet on each face of the mast.
So the cloth cannot swing: it fills like a sail between the rails, in the shared cloth wind, and away from the mast.
UAcTownBannerFrameLoadComponent hangs SM_TownCloth in the frame and gives it the town's painting.
"""
from math import cos, pi, sin
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import authored_roof_weather as weather
import hanging_cloth_motion
import material_weather_intent
from autumn_birch_material import custom
from import_cottage_props import promote, require, save
from material_graph_edit import (batch, interpolated, mesh_position, quiet, require_no_play_session,
                                 surface_node)

ROOT = '/Game/Mattekar/Rendition/WorldArt/Signs/AluvianFrame/'
PAINTING = '/Game/Mattekar/Rendition/WorldArt/Signs/TownBanners/T_08000CF6'
# The retail sheets, in cm: they end inside the timbers at both rails.
LEFT, RIGHT, FOOT, HEAD = -103.1, 96.9, 364.3, 565.5
FACES = ((12., 1.), (-16., -1.))
# How far each sheet stands off its rails at rest, and how much of the shared wind its middle takes (of 100 cm).
SLACK_CM, FILL = 2.5, .16
LEVELS = (((24, 20), 1.), ((12, 10), .3), ((6, 6), .1))

SURFACE = """
float3 Paint = Texture2DSample(Painting, PaintingSampler, UV).rgb;
float3 Colour = Paint;
float3 Normal = normalize(NormalWS)*FaceSign;
float Roughness = 1;
float Specular = 0;
if (Founding > .5)
{
    // Holtburg's founding banner: stronger ink, a stitched hem and a plain weave.
    float Luminance = dot(Paint, float3(.2126, .7152, .0722));
    Colour = lerp(Luminance.xxx, Paint, 1.12)*lerp(.95, 1.20, smoothstep(.055, .48, Luminance));
    float Edge = min(min(UV.x, 1 - UV.x), min(UV.y, 1 - UV.y));
    float Hem = 1 - smoothstep(.012, .035, Edge);
    float Stitch = (1 - smoothstep(.0015, .0035, abs(Edge - .018)))*smoothstep(.35, .55, frac((UV.x + UV.y)*95));
    float Pixel = max(length(ddx(Model)), length(ddy(Model)))*.01;
    float Fade = 1 - smoothstep(.003, .012, Pixel);
    float Warp = sin(UV.x*1450), Weft = sin(UV.y*1400);
    float Folds = sin(UV.x*36 + sin(UV.y*13)*.5);
    Colour *= (1 - Hem*.18)*(1 + Warp*Weft*.075*Fade + Folds*.045);
    Colour = max(lerp(Colour, float3(.26, .20, .12), Stitch*.48), 0);
    float3 Across = normalize(cross(Normal, float3(0, 0, 1)) + float3(.0001, 0, 0));
    Normal = normalize(Normal + Across*(Folds*.055 + Warp*.035*Fade) + float3(0, 0, Weft*.025*Fade));
    Roughness = .94;
    Specular = .5;
}
"""


def cloth_material():
    material = unreal.new_object(unreal.Material)
    editing = unreal.MaterialEditingLibrary

    def node(kind, **settings):
        value = editing.create_material_expression(material, kind)
        for key, setting in settings.items():
            quiet(value, key, setting)
        return value

    with batch(material) as graph:
        quiet(material, 'two_sided', True)
        quiet(material, 'tangent_space_normal', False)
        quiet(material, 'used_with_instanced_static_meshes', True)
        position = node(unreal.MaterialExpressionWorldPosition)
        model = mesh_position(material, position)
        bindings = dict(
            UV=node(unreal.MaterialExpressionTextureCoordinate), P=position, Model=interpolated(material, model),
            NormalWS=node(unreal.MaterialExpressionVertexNormalWS), FaceSign=node(unreal.MaterialExpressionTwoSidedSign),
            Painting=node(unreal.MaterialExpressionTextureObjectParameter, parameter_name='Painting',
                          texture=require(PAINTING)),
            Founding=node(unreal.MaterialExpressionScalarParameter, parameter_name='Founding', default_value=0.))
        # Each sheet fills away from the mast it hangs on.
        side = custom(material, 'Which face of the mast', 'return Model.y + 2;', [('Model', model, '')],
                      unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        hanging_cloth_motion.hang(material, bindings, side)
        surface = surface_node(material, SURFACE, bindings,
                               [('Colour', 3), ('Normal', 3), ('Roughness', 1), ('Specular', 1)])
        for name, prop in (('Colour', 'BASE_COLOR'), ('Normal', 'NORMAL'), ('Roughness', 'ROUGHNESS'),
                           ('Specular', 'SPECULAR')):
            if not editing.connect_material_property(surface[name], '', getattr(unreal.MaterialProperty, 'MP_' + prop)):
                raise RuntimeError('Cannot connect the banner ' + name)
        weather.compose_exterior(material, {'response': weather.PLASTER})
    if graph.errors:
        raise RuntimeError(str(graph.errors))
    material_weather_intent.require(material, ROOT + 'M_TownCloth')
    return promote(material, ROOT + 'M_TownCloth')


def sheets(columns, rows):
    """Both sheets as one grid each, with the painting in UV0 and the shared cloth wind's weights in UV1."""
    buffers = unreal.GeometryScriptSimpleMeshBuffers()
    vertices, triangles, normals, paint, sway = [], [], [], [], []
    for face, out in FACES:
        base = len(vertices)
        for j in range(rows + 1):
            v = j/rows
            belly = sin(pi*v)
            slope = SLACK_CM*pi*cos(pi*v)/(HEAD - FOOT)
            for i in range(columns + 1):
                u = i/columns
                vertices.append(unreal.Vector(LEFT + u*(RIGHT - LEFT), face + out*SLACK_CM*belly,
                                              HEAD - v*(HEAD - FOOT)))
                normals.append(unreal.Vector(0, out, slope).normal())
                paint.append(unreal.Vector2D(u if out > 0 else 1 - u, v))
                sway.append(unreal.Vector2D(FILL*belly, 1))
        for j in range(rows):
            for i in range(columns):
                a = base + j*(columns + 1) + i
                b, c, d = a + 1, a + columns + 2, a + columns + 1
                quad = ((a, c, b), (a, d, c)) if out > 0 else ((a, b, c), (a, c, d))
                triangles.extend(unreal.IntVector(*face_corners) for face_corners in quad)
    buffers.vertices, buffers.triangles, buffers.normals = vertices, triangles, normals
    buffers.uv0, buffers.uv1 = paint, sway
    buffers.vertex_colors = [unreal.LinearColor(1, 1, 1, 1)]*len(vertices)
    return buffers


def cloth_mesh(material):
    target = ROOT + 'SM_TownCloth'
    asset = require(target) if unreal.EditorAssetLibrary.does_asset_exist(target) else None
    options = unreal.GeometryScriptCopyMeshToAssetOptions()
    options.replace_materials = True
    options.new_materials = [material]
    options.new_material_slot_names = ['Cloth']
    options.enable_recompute_normals = False
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    for level, (grid, _) in enumerate(LEVELS):
        mesh = unreal.new_object(unreal.DynamicMesh)
        unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(mesh, sheets(*grid), 0)
        if not asset:
            create = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
            create.enable_collision = False
            asset, outcome = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(
                mesh, target, create)
            if not asset or outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
                raise RuntimeError('Could not create ' + target)
        _, outcome = unreal.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(
            mesh, asset, options, unreal.GeometryScriptMeshWriteLOD(lod_index=level))
        if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
            raise RuntimeError('Could not build %s level %d' % (target, level))
        settings = editor.get_lod_build_settings(asset, level)
        settings.use_full_precision_u_vs = True
        settings.generate_lightmap_u_vs = False
        editor.set_lod_build_settings(asset, level, settings)
    if not editor.set_lod_screen_sizes(asset, [size for _, size in LEVELS]):
        raise RuntimeError('Could not space the levels of ' + target)
    counts = [asset.get_num_triangles(level) for level in range(asset.get_num_lods())]
    if counts != [4*columns*rows for (columns, rows), _ in LEVELS]:
        raise RuntimeError('The banner cloth lost its grid: ' + str(counts))
    save(asset)
    unreal.log('TOWN_BANNER_CLOTH PASS ' + str(counts))


def build():
    require_no_play_session('Building the town banner cloth')
    cloth_mesh(cloth_material())


if __name__ == '__main__':
    build()
