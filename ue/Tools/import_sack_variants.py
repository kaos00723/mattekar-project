"""Author colour-variant materials for the static cloth sacks (#8402).

Reuses the existing remastered ERole::Sack mesh (SM_sack_sack) and its saved
normal and metallic-roughness maps (T_Baked_sack_normal, T_Baked_sack_mr),
palette-shifting only the base-colour texture from sack-base.png for:
  - crimson_sack (0x02000F82 / 0x01002EE8, retail surface 0x08000866)
  - black_sack   (0x02000F7E / 0x01002EE4, retail surface 0x08000261)

Run in the editor with PIE stopped. No private art-lab checkout or Meshy run is
required.
"""
import argparse
import importlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

SOURCE_DIR = Path(__file__).resolve().parents[1] / 'SourceArt/Mattekar/Rendition/Holtburg/Props'
ROOT = '/Game/Mattekar/Rendition/Holtburg/Fixtures/Props/'

# On sack-meshy.json, the tied rope consists of finely tessellated coils wrapping
# the pinched neck (Z in [56.8, 63.1] cm) and two hanging tails in the knot azimuth
# sector ([108, 153] deg, Z in [42.0, 56.8] cm), both with triangle area <= 0.50 cm^2
# vs ~0.8-2.5 cm^2 on the surrounding burlap shoulder folds.
COIL_MIN_Z_CM = 56.8
COIL_MAX_Z_CM = 63.1
TAIL_MIN_Z_CM = 42.0
TAIL_MAX_Z_CM = 56.8
TAIL_MIN_AZIMUTH_DEG = 108.0
TAIL_MAX_AZIMUTH_DEG = 153.0
ROPE_MAX_TRI_AREA_CM2 = 0.50
GUTTER_DILATE_STEPS = 12
CLOTH_MEDIAN_LUMA = 0.43
ROPE_MEDIAN_LUMA = 0.44

# Target cloth and tie-cord colours in sRGB [0, 1], tuned against retail 0x08000866 (crimson)
# and 0x08000261 (black) in indoor (0x2B120107) and daylight outdoor (0x3E0D0000) views.
VARIANTS = {
    'crimson_sack': {
        'cloth_rgb': (0.38, 0.050, 0.075),
        'cloth_gamma': 1.25,
        'cord_rgb': (0.64, 0.61, 0.57),
        'cord_gamma': 0.95,
    },
    'black_sack': {
        'cloth_rgb': (0.145, 0.150, 0.165),
        'cloth_gamma': 1.45,
        'cord_rgb': (0.66, 0.54, 0.28),
        'cord_gamma': 1.00,
    },
}


def _dilate_one(mask):
    import numpy as np  # noqa: PLC0415

    padded = np.pad(mask, 1, mode='edge')
    return (
        padded[:-2, :-2] | padded[:-2, 1:-1] | padded[:-2, 2:] |
        padded[1:-1, :-2] | padded[1:-1, 1:-1] | padded[1:-1, 2:] |
        padded[2:, :-2] | padded[2:, 1:-1] | padded[2:, 2:]
    )


def build_rope_mask(mesh_path, size):
    """Rasterize a boolean UV mask separating the tied neck cord and hanging tails from the burlap cloth."""
    import numpy as np  # noqa: PLC0415
    from PIL import Image, ImageDraw  # noqa: PLC0415

    data = json.loads(Path(mesh_path).read_text(encoding='utf-8'))
    part = data['parts']['sack']
    verts = np.asarray(part['vertices'], dtype=np.float64)
    uvs = np.asarray(part['uvs'], dtype=np.float64)
    tris = np.asarray(part['triangles'], dtype=np.int64).reshape(-1, 3)

    v0 = verts[tris[:, 0]]
    v1 = verts[tris[:, 1]]
    v2 = verts[tris[:, 2]]
    centers = (v0 + v1 + v2) / 3.0
    areas = 0.5 * np.linalg.norm(np.cross(v1 - v0, v2 - v0), axis=1)
    cx = float(verts[:, 0].mean())
    cy = float(verts[:, 1].mean())
    azimuths = np.degrees(np.arctan2(centers[:, 1] - cy, centers[:, 0] - cx))
    zs = centers[:, 2]

    in_coil = (zs >= COIL_MIN_Z_CM) & (zs <= COIL_MAX_Z_CM)
    in_tail = (
        (zs >= TAIL_MIN_Z_CM) & (zs <= TAIL_MAX_Z_CM) &
        (azimuths >= TAIL_MIN_AZIMUTH_DEG) & (azimuths <= TAIL_MAX_AZIMUTH_DEG)
    )
    is_rope_tri = (in_coil | in_tail) & (areas <= ROPE_MAX_TRI_AREA_CM2)

    width, height = size
    rope_img = Image.new('L', (width, height), 0)
    cloth_img = Image.new('L', (width, height), 0)
    rope_draw = ImageDraw.Draw(rope_img)
    cloth_draw = ImageDraw.Draw(cloth_img)

    for index, (a, b, c) in enumerate(tris):
        pts = [(float(uvs[i, 0]) * width, float(uvs[i, 1]) * height) for i in (a, b, c)]
        if is_rope_tri[index]:
            rope_draw.polygon(pts, fill=255)
        else:
            cloth_draw.polygon(pts, fill=255)

    rope = np.asarray(rope_img) > 0
    cloth = np.asarray(cloth_img) > 0
    # Grow both masks together into UV gutter pixels so mipmaps never bleed across seams.
    for _ in range(GUTTER_DILATE_STEPS):
        unclaimed = ~(rope | cloth)
        if not unclaimed.any():
            break
        grow_rope = _dilate_one(rope) & unclaimed
        grow_cloth = _dilate_one(cloth) & unclaimed
        rope = rope | (grow_rope & ~grow_cloth)
        cloth = cloth | grow_cloth
    return rope


def recolour_base(base_image, rope_mask, spec):
    """Palette-shift the sack base texture while preserving weave contrast and tie-cord finish."""
    import numpy as np  # noqa: PLC0415
    from PIL import Image  # noqa: PLC0415

    rgb = np.asarray(base_image.convert('RGB'), dtype=np.float32) / 255.0
    luma = 0.2126 * rgb[:, :, 0] + 0.7152 * rgb[:, :, 1] + 0.0722 * rgb[:, :, 2]

    cloth_scale = np.clip(luma / CLOTH_MEDIAN_LUMA, 0.0, 2.2) ** spec['cloth_gamma']
    cloth_color = cloth_scale[:, :, None] * np.asarray(spec['cloth_rgb'], dtype=np.float32)

    cord_scale = np.clip(luma / ROPE_MEDIAN_LUMA, 0.0, 2.2) ** spec['cord_gamma']
    cord_color = cord_scale[:, :, None] * np.asarray(spec['cord_rgb'], dtype=np.float32)

    result = np.where(rope_mask[:, :, None], cord_color, cloth_color)
    pixels = np.clip(np.round(result * 255.0), 0.0, 255.0).astype(np.uint8)
    return Image.fromarray(pixels, mode='RGB')


def generate_textures(output_dir, source_dir=SOURCE_DIR):
    """Write crimson_sack-base.png and black_sack-base.png into output_dir."""
    from PIL import Image  # noqa: PLC0415

    output_dir = Path(output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)
    source_dir = Path(source_dir)
    base_image = Image.open(source_dir / 'sack-base.png').convert('RGB')
    rope_mask = build_rope_mask(source_dir / 'sack-meshy.json', base_image.size)
    written = {}
    for variant, spec in VARIANTS.items():
        target = output_dir / f'{variant}-base.png'
        recolour_base(base_image, rope_mask, spec).save(target, format='PNG')
        written[variant] = target
    return written


def _prepare_textures(target_dir):
    """Generate variant base PNGs in target_dir, shelling out to system Python inside UE."""
    try:
        return generate_textures(target_dir)
    except ModuleNotFoundError:
        subprocess.run(['py', str(Path(__file__).resolve()), '--generate', str(target_dir)], check=True)
        return {variant: Path(target_dir) / f'{variant}-base.png' for variant in VARIANTS}


def build(texture_dir=None):
    """Import T_Baked_*_sack_base and author weather-gated M_baked_*_sack materials in UE."""
    import unreal  # noqa: PLC0415

    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing sack variant materials')

    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import authored_prop_materials  # noqa: PLC0415
    importlib.reload(authored_prop_materials)

    normal_tex = unreal.load_asset(ROOT + 'T_Baked_sack_normal')
    mr_tex = unreal.load_asset(ROOT + 'T_Baked_sack_mr')
    if not normal_tex or not mr_tex:
        raise RuntimeError('Missing shared sack maps T_Baked_sack_normal / T_Baked_sack_mr')

    built = []
    with tempfile.TemporaryDirectory(prefix='mattekar_sack_variants_') as tmp:
        directory = Path(texture_dir) if texture_dir else Path(tmp)
        generated = (
            {variant: directory / f'{variant}-base.png' for variant in VARIANTS}
            if texture_dir else _prepare_textures(directory)
        )
        for variant, png_path in generated.items():
            base_tex = authored_prop_materials.import_texture(
                png_path, f'T_Baked_{variant}_base', linear=False)
            textures = {
                f'{variant}-base': base_tex,
                f'{variant}-normal': normal_tex,
                f'{variant}-mr': mr_tex,
            }
            mat = authored_prop_materials.material('baked', variant, directory, textures)
            if not mat or not unreal.EditorAssetLibrary.save_loaded_asset(mat):
                raise RuntimeError(f'Could not save sack variant material: M_baked_{variant}')
            built.append(f'M_baked_{variant}')
    print('SACK_VARIANTS_IMPORTED', built)
    return built


def main(argv=None):
    parser = argparse.ArgumentParser(description='Generate or import sack colour variants (#8402).')
    parser.add_argument('--generate', type=Path, help='Generate base-colour PNGs into this directory and exit.')
    args = parser.parse_args(argv)
    if args.generate:
        written = generate_textures(args.generate)
        print('SACK_VARIANTS_GENERATED', sorted(str(path) for path in written.values()))
        return
    build()


if __name__ == '__main__':
    main()
