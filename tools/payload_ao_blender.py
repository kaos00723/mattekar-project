"""Bake an ambient-occlusion map for a Mattekar runtime payload (#8962); tools/payload_ao.py runs it.

Meshy returns no occlusion map, so the creature and item payloads carry none. This bakes one from the payload's
own mesh in Cycles: geometry AO in the payload's UV layout, written as a greyscale PNG of --size, white where nothing
occludes.

Run headless, one Blender start for a batch (its start-up costs more than a bake):
  blender -b --factory-startup -P tools/payload_ao_blender.py -- <jobs.json>
      [--distance-share 0.06] [--samples 64] [--margin 16]

jobs.json lists the bakes, each [mesh.json, out png, size, level]. A creature or worn payload's mesh.json
(mattekar-authored-creature-pilot-1: flat vertex rows of pos3 normal3 tangent3 sign1 uv2 bones4 weights4, flat
indices) has one level; an item payload's has lods[level] (rows of pos3 normal3 uv2, flat indices; each item level
has its own unwrap and maps). Runtime UVs run down the image, so V is flipped into Blender's up-running UV space and
the saved PNG lines up with base-color.png. The creature is baked in its bind pose.

--distance-share sets the AO ray length as a share of the mesh's bounding-box diagonal, so a dagger and a golem
get creases of the same relative depth.
"""
import argparse
import json
import math
import sys
import time
from pathlib import Path

import bpy


def parse_arguments():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument('jobs')
    parser.add_argument('--distance-share', type=float, default=0.06)
    parser.add_argument('--samples', type=int, default=64)
    parser.add_argument('--margin', type=int, default=16)
    return parser.parse_args(argv)


def read_payload(path, level):
    """(positions, uvs, triangles) of the payload's detail mesh, each triangle wound so its face normal agrees with
    its vertices' stored normals: the payloads' winding follows the runtime's reflected frame and differs by kind,
    and an inward face bakes black."""
    document = json.loads(Path(path).read_text(encoding='utf-8'))
    if 'lods' in document:
        lod = document['lods'][level]
        rows, indices, uv_at = lod['vertices'], lod['indices'], 6
    else:
        rows, indices, uv_at = document['vertices'], document['indices'], 10
    positions = [tuple(row[0:3]) for row in rows]
    uvs = [(row[uv_at], 1.0 - row[uv_at + 1]) for row in rows]
    normals = [tuple(row[3:6]) for row in rows]
    triangles = []
    flipped = 0
    for i in range(0, len(indices), 3):
        a, b, c = indices[i:i + 3]
        pa, pb, pc = positions[a], positions[b], positions[c]
        u = [pb[k] - pa[k] for k in range(3)]
        v = [pc[k] - pa[k] for k in range(3)]
        face = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        stored = [normals[a][k] + normals[b][k] + normals[c][k] for k in range(3)]
        if sum(face[k] * stored[k] for k in range(3)) < 0:
            triangles.append((a, c, b))
            flipped += 1
        else:
            triangles.append((a, b, c))
    print('PAYLOAD_AO_WINDING flipped=%d of %d' % (flipped, len(triangles)))
    return positions, uvs, triangles



def bake(arguments, mesh_path, out_path, size, level):
    positions, uvs, triangles = read_payload(mesh_path, level)

    bpy.ops.wm.read_factory_settings(use_empty=True)
    mesh = bpy.data.meshes.new('payload')
    mesh.from_pydata(positions, [], triangles)
    layer = mesh.uv_layers.new(name='UV')
    for loop in mesh.loops:
        layer.data[loop.index].uv = uvs[loop.vertex_index]
    mesh.update()
    obj = bpy.data.objects.new('payload', mesh)
    scene = bpy.context.scene
    scene.collection.objects.link(obj)

    low = [min(p[i] for p in positions) for i in range(3)]
    high = [max(p[i] for p in positions) for i in range(3)]
    diagonal = math.dist(low, high)
    distance = diagonal * arguments.distance_share

    scene.render.engine = 'CYCLES'
    scene.cycles.samples = arguments.samples
    try:
        preferences = bpy.context.preferences.addons['cycles'].preferences
        for backend in ('OPTIX', 'CUDA', 'HIP', 'ONEAPI'):
            try:
                preferences.compute_device_type = backend
                preferences.get_devices()
                if any(device.type == backend for device in preferences.devices):
                    for device in preferences.devices:
                        device.use = device.type == backend
                    scene.cycles.device = 'GPU'
                    break
            except TypeError:
                continue
    except KeyError:
        pass
    world = bpy.data.worlds.new('world')
    scene.world = world
    world.light_settings.distance = distance

    image = bpy.data.images.new('occlusion', size, size, alpha=False, float_buffer=False, is_data=True)
    image.generated_color = (1, 1, 1, 1)
    material = bpy.data.materials.new('bake')
    material.use_nodes = True
    node = material.node_tree.nodes.new('ShaderNodeTexImage')
    node.image = image
    material.node_tree.nodes.active = node
    mesh.materials.append(material)

    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    scene.render.bake.margin = arguments.margin
    # Keep the white fill where no island lies: a cleared (black) background would darken the islands' lower mips.
    scene.render.bake.use_clear = False
    scene.render.bake.margin_type = 'EXTEND'
    started = time.time()
    bpy.ops.object.bake(type='AO', margin=arguments.margin)
    elapsed = time.time() - started

    out = Path(out_path)
    out.parent.mkdir(parents=True, exist_ok=True)
    image.filepath_raw = str(out)
    image.file_format = 'PNG'
    scene.render.image_settings.color_mode = 'BW'
    image.save_render(str(out), scene=scene)
    print('PAYLOAD_AO_BAKED %s triangles=%d size=%d distance=%.2f device=%s seconds=%.1f' % (
        out, len(triangles), size, distance, scene.cycles.device, elapsed))


def main():
    arguments = parse_arguments()
    for mesh_path, out_path, size, level in json.loads(Path(arguments.jobs).read_text(encoding='utf-8')):
        bake(arguments, mesh_path, out_path, size, level)


main()
