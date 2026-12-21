"""The baked ambient-occlusion map of an authored payload (#8962).

Meshy gives a payload base colour, normal, roughness and metallic maps but no ambient occlusion. bake() bakes it
from the payload's own mesh in Blender (tools/payload_ao_blender.py) at the roughness map's size and writes it at
half that size to ao.png: occlusion is low-frequency, and the smaller map keeps the download close to what it was.
The PBR masters read it (AoMap) and apply it through AoStrength; a payload without one renders unoccluded. ao.png
bakes to a BC4 ao.dds like the other single-channel maps (payload_textures.py).

The occlusion is baked once: a level that already has ao.png keeps it unless rebake asks for a new bake (a mesh or
unwrap edit).

Each item level has its own unwrap and maps (lod1/), baked from that level of mesh.json; a creature's or worn
garment's coarser levels share the detail level's maps.

    python -m tools.payload_ao <payload directory>... [--rebake]
"""
import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
AO = 'ao.png'


def levels(directory):
    """(map directory, mesh.json, mesh level) of each level of directory with its own maps."""
    directory = Path(directory)
    mesh = directory / 'mesh.json'
    document = json.loads(mesh.read_text(encoding='utf-8'))
    if 'lods' not in document:
        return [(directory, mesh, 0)]
    found = [(directory, mesh, 0)]
    for level in range(1, len(document['lods'])):
        maps = directory / f'lod{level}'
        if (maps / 'roughness.png').is_file():
            found.append((maps, mesh, level))
    return found


def bake_occlusions(jobs, run=subprocess.run):
    """Bake each job (mesh.json, level, size, out png) to a greyscale occlusion PNG, all in one Blender start.
    Returns the bake's report lines."""
    from tools import art_tools
    from ue.Tools.manifest_io import write_json_atomic
    exe = art_tools.find_blender()
    if not exe:
        raise RuntimeError('Blender not found (setup-art.bat --check)')
    with tempfile.TemporaryDirectory() as scratch:
        listing = Path(scratch) / 'jobs.json'
        write_json_atomic(listing, [[str(mesh), str(out), size, level] for mesh, level, size, out in jobs])
        result = run([str(exe), '-b', '--factory-startup', '-P', str(HERE / 'payload_ao_blender.py'), '--',
                      str(listing)], capture_output=True, text=True, errors='replace')
    missing = [str(out) for _, _, _, out in jobs if not Path(out).is_file()]
    if result.returncode != 0 or 'Traceback' in result.stdout + result.stderr or missing:
        raise RuntimeError(f'occlusion bake failed ({missing[:3]}):\n{result.stdout[-2000:]}\n{result.stderr[-2000:]}')
    return [line for line in result.stdout.splitlines() if line.startswith('PAYLOAD_AO')]


def bake_many(directories, rebake=False, bake=bake_occlusions):
    """Write ao.png for every level with its own maps of each directory that has none (every one with rebake), in
    one batch bake. Returns the map directories that have one and the bake's report lines."""
    from PIL import Image
    levels_found = [level for directory in directories for level in levels(directory)]
    pending = [(maps, mesh, level) for maps, mesh, level in levels_found if rebake or not (maps / AO).is_file()]
    report = []
    if pending:
        with tempfile.TemporaryDirectory() as scratch:
            jobs = []
            for index, (maps, mesh, level) in enumerate(pending):
                with Image.open(maps / 'roughness.png') as roughness:
                    size = max(roughness.size)
                jobs.append((mesh, level, size, Path(scratch) / f'{index}.png'))
            report = bake(jobs)
            for (maps, _, _), (_, _, size, out) in zip(pending, jobs):
                with Image.open(out) as occlusion:
                    half = max(size // 2, 1)
                    occlusion.convert('L').resize((half, half), Image.LANCZOS).save(maps / AO, optimize=True)
    return [maps for maps, _, _ in levels_found], report


def bake_one(directory, rebake=False, bake=bake_occlusions):
    """bake_many for one payload directory."""
    return bake_many([directory], rebake, bake)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('directory', type=Path, nargs='+')
    parser.add_argument('--rebake', action='store_true', help='Bake the occlusion again (a mesh or unwrap changed)')
    args = parser.parse_args(argv)
    found, report = bake_many(args.directory, args.rebake)
    print(f'PASS ao: {len(found)} levels, {len(report) // 2} occlusion bakes')


if __name__ == '__main__':
    sys.path.insert(0, str(HERE.parent))
    main()
