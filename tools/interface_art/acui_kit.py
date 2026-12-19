"""gvbz's ACUI interface kit (#8689): import its texture sets into the "acui" skin, and their editor import.

ACUI (https://github.com/gvbz/ACUI, MIT) describes each texture set in assets/<set>/manifest.json: every piece's
file, how it draws (nine-slice, whole or tile), its margins and baked glow padding, its family and state. This
reads that manifest from a clone at a pinned commit, merges any Mattekar-authored overlay folders over it (same
schema; an overlay piece wins by name), splits each tab piece into the frame and face mask ACUI's client draws apart
(<piece>_frame, <piece>_face_mask) and the window frame into its rail and inner shade (frame_thin_rail,
frame_thin_shade), and writes:

  ue/SourceArt/Mattekar/UI/AcuiKit/<piece>.png        the base set's (160) pieces, copied unchanged
  ue/SourceArt/Mattekar/UI/AcuiKit/Set<N>/<piece>.png the same pieces from sets 80, 100, 120 and 140
  ue/SourceArt/Mattekar/UI/AcuiKit/provenance.json    upstream URL and commit, licences, each file's origin and hash
  ue/SourceArt/Mattekar/UI/AcuiKit/LICENSE.ACUI       ACUI's MIT notice
  ue/Content/Mattekar/UI/Theme/skin.acui.json         the compact manifest the game's skin reads (AcUiSkin)

The base set's sizes and pads are the skin's layout, in design units; the other sets carry only their own texel
sizes and margins, so the game draws whichever set matches the screen scale without moving anything.

Never imported: assets/game/ (retail art; those pictures come from the player's DATs) and the sym_wiki pieces
(the ACCPP logo). Re-running on a new upstream commit replaces the folder's pieces, so a piece upstream dropped
goes too, and import_textures() deletes its texture.

    py -m tools.interface_art.acui_kit build --upstream <ACUI clone> [--overlay <dir>]... [--set 160]
    py -m tools.interface_art.acui_kit                  # check the promoted bytes against provenance.json
    (editor Python) acui_kit.import_textures()          # (re)import as Texture2D, drop stale ones
    (editor Python) acui_kit.scrub_textures()           # then strip local paths
"""
import argparse
import hashlib
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from tools.interface_art import glyph_textures, png_rgba
from ue.Tools.manifest_io import write_json_atomic

REPO = Path(__file__).resolve().parents[2]
SOURCE = REPO / 'ue/SourceArt/Mattekar/UI/AcuiKit'
SKIN = REPO / 'ue/Content/Mattekar/UI/Theme/skin.acui.json'
ASSET_ROOT = '/Game/Mattekar/UI/AcuiKit'
TEXTURE_PREFIX = 'T_AcuiKit_'
LABEL = 'ACUI kit piece'
UPSTREAM_URL = 'https://github.com/gvbz/ACUI'
DEFAULT_SET = 160
# The sets drawn from besides the base one, each at the screen scales it matches (AcUiSkin picks per draw).
OTHER_SETS = (80, 100, 120, 140)
DRAWS = ('nine-slice', 'whole', 'tile')
# Pieces never imported: the ACCPP logo is credited by ACUI, not cleared for reuse.
EXCLUDED_PREFIXES = ('sym_wiki',)
# Families whose frame and face mask ACUI's client draws apart (a tab's face shows the window's ground through a mask).
TAB_FAMILIES = ('tab', 'tab_section')
# The window frame, split into its rail (drawn over the window's content) and the dark line and shade inside it (drawn
# under the content), so a rule running frame to frame meets the rail itself (AcUiSkinFrame).
WINDOW_FRAME_FAMILIES = ('frame_thin',)
# The brightest channel at or under which a frame pixel is dark: its black lines and shade, not its rail's browns.
FRAME_DARK_MAX = 24
# Families ACUI's manifest lists as whole pictures but its layouts draw as boxes with fixed end caps (layouts/windows/
# character/attributes.json: margins in design units at set 100), so a meter keeps its rounded ends at any length.
LAYOUT_NINE_SLICE = {
    'meter_xp': (9, 0, 9, 0),
    'meter_raise': (9, 0, 9, 0),
    'meter_vital_sm_health': (9, 0, 9, 0),
    'meter_vital_sm_stamina': (9, 0, 9, 0),
    'meter_vital_sm_mana': (9, 0, 9, 0),
}


def texture_name(name):
    return TEXTURE_PREFIX + name


def _excluded(name, piece):
    # A piece is a file beside its manifest; anything reaching elsewhere (assets/game/) is not taken.
    file = str(piece.get('file', '')).replace('\\', '/')
    return name.startswith(EXCLUDED_PREFIXES) or '/' in file or file.startswith('.')


def _set_folder(root: Path, texture_set: int):
    """assets/<set> under a clone or an overlay folder (an overlay may also hold <set>/ at its root)."""
    for candidate in (root / 'assets' / str(texture_set), root / str(texture_set)):
        if (candidate / 'manifest.json').is_file():
            return candidate
    return None


def _read_pieces(folder: Path, origin: str):
    manifest = json.loads((folder / 'manifest.json').read_text(encoding='utf-8'))
    pieces = {}
    for name, piece in manifest.get('pieces', {}).items():
        if _excluded(name, piece):
            continue
        if piece.get('draw') not in DRAWS:
            raise ValueError(f'{origin}: {name} has an unknown draw {piece.get("draw")!r}')
        path = folder / piece['file']
        if not path.is_file():
            raise ValueError(f'{origin}: {name} names a missing file {piece["file"]}')
        pieces[name] = (piece, path, origin)
    return pieces


def premultiply_png(payload: bytes) -> bytes:
    """Premultiply RGB by alpha in sRGB byte space so Slate bilinear filtering and mips never bleed low-alpha RGB."""
    width, height, rgba = png_rgba.decode(payload)
    out = bytearray(len(rgba))
    for offset in range(0, len(rgba), 4):
        alpha = rgba[offset + 3]
        if alpha == 255:
            out[offset:offset + 4] = rgba[offset:offset + 4]
        elif alpha:
            out[offset] = (rgba[offset] * alpha + 127) // 255
            out[offset + 1] = (rgba[offset + 1] * alpha + 127) // 255
            out[offset + 2] = (rgba[offset + 2] * alpha + 127) // 255
            out[offset + 3] = alpha
    return png_rgba.encode(width, height, bytes(out))


def _stage_premultiplied(manifest, source: Path, staging: Path) -> Path:
    """Write sRGB-premultiplied copies of every piece into staging for editor import (source stays untouched)."""
    for texture in manifest['textures']:
        (staging / texture['file']).parent.mkdir(parents=True, exist_ok=True)
        (staging / texture['file']).write_bytes(premultiply_png((source / texture['file']).read_bytes()))
    return staging


def _split_tab(payload: bytes):
    """A tab piece's two parts as ACUI's layouts draw them (layouts/README.md "part"): its frame alone (the pixels whose
    red is above blue by more than 4, all else clear) and its face mask (black, with the alpha of every other pixel,
    clear on the frame). PNG bytes of each."""
    width, height, rgba = png_rgba.decode(payload)
    frame = bytearray(len(rgba))
    mask = bytearray(len(rgba))
    for offset in range(0, len(rgba), 4):
        if rgba[offset] - rgba[offset + 2] > 4:
            frame[offset:offset + 4] = rgba[offset:offset + 4]
        else:
            mask[offset + 3] = rgba[offset + 3]
    return png_rgba.encode(width, height, bytes(frame)), png_rgba.encode(width, height, bytes(mask))


def _is_dark(rgba, offset):
    """Clear, or black enough to be the frame's dark line or shade rather than its gold and brown rail."""
    return rgba[offset + 3] == 0 or max(rgba[offset:offset + 3]) <= FRAME_DARK_MAX


def _split_window_frame(payload: bytes):
    """A window frame's two parts (standards/04_frames.md): its rail (the gold and brown legs and corner squares) and
    its shade (the dark line and soft shade inside the rail). Dark pixels reaching the picture's edge without crossing
    the rail are outside it and dropped from both: "there is no black line outside the frame", though the denser sets'
    art has one. PNG bytes of each."""
    width, height, rgba = png_rgba.decode(payload)
    outside = bytearray(width * height)
    stack = [(x, y) for x in range(width) for y in (0, height - 1)] + \
        [(x, y) for y in range(height) for x in (0, width - 1)]
    while stack:
        x, y = stack.pop()
        index = y * width + x
        if outside[index] or not _is_dark(rgba, index * 4):
            continue
        outside[index] = 1
        stack.extend(near for near in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1))
                     if 0 <= near[0] < width and 0 <= near[1] < height)
    rail = bytearray(len(rgba))
    shade = bytearray(len(rgba))
    for index in range(width * height):
        offset = index * 4
        if outside[index]:
            continue
        target = shade if _is_dark(rgba, offset) else rail
        target[offset:offset + 4] = rgba[offset:offset + 4]
    return png_rgba.encode(width, height, bytes(rail)), png_rgba.encode(width, height, bytes(shade))


def _derived_parts(pieces):
    """The tab families' frame and face-mask parts, as pieces of their own: <name>_frame and <name>_face_mask in
    families <family>_frame and <family>_face_mask, each state kept; and the window frame's rail and shade
    (<name>_rail, <name>_shade). {name: (piece, payload bytes, source name)}."""
    parts = {}
    for name, (piece, path, _origin) in pieces.items():
        family = piece.get('family') or name
        if family in TAB_FAMILIES:
            split = zip(('frame', 'face_mask'), _split_tab(path.read_bytes()))
        elif family in WINDOW_FRAME_FAMILIES:
            split = zip(('rail', 'shade'), _split_window_frame(path.read_bytes()))
        else:
            continue
        for part, payload in split:
            parts[f'{name}_{part}'] = (dict(piece, family=f'{family}_{part}'), payload, name)
    return parts


def _as_layouts_draw(pieces, texture_set):
    """Pieces of the LAYOUT_NINE_SLICE families drawn as their layouts draw them: nine-slice, the margins in texels."""
    for name, (piece, path, origin) in list(pieces.items()):
        units = LAYOUT_NINE_SLICE.get(piece.get('family') or name)
        if units and piece.get('draw') == 'whole':
            margins = [round(value * texture_set / 100) for value in units]
            pieces[name] = (dict(piece, draw='nine-slice', margins=margins), path, origin)
    return pieces


def _upstream_commit(upstream: Path):
    try:
        result = subprocess.run(['git', '-c', 'safe.directory=*', '-C', str(upstream), 'rev-parse', 'HEAD'],
                                capture_output=True, text=True, check=True)
    except (OSError, subprocess.CalledProcessError):
        return None
    return result.stdout.strip() or None


def _skin_piece(name, piece):
    """One skin entry: texel sizes from the file, the pad in layout units (one ACUI design pixel is one unit)."""
    entry = {
        'name': name,
        'family': piece.get('family') or name,
        'state': piece.get('state'),
        'draw': piece['draw'],
        'size': [int(piece['w']), int(piece['h'])],
        'pad': float((piece.get('design') or {}).get('pad', 0)),
    }
    if piece['draw'] == 'nine-slice':
        entry['margins'] = [int(value) for value in piece.get('margins', [0, 0, 0, 0])]
    if 'link' in piece:
        entry['link'] = piece['link']
    return entry


def set_folder_name(texture_set):
    """The kit subfolder (source art and textures alike) of a set other than the base one: Set80, Set120, ..."""
    return f'Set{texture_set}'


def _set_pieces(upstream: Path, overlays, texture_set):
    """One set's pieces, overlays merged over upstream, as its layouts draw them, plus the tab parts derived from them,
    and the overlay records."""
    folder = _set_folder(upstream, texture_set)
    if folder is None:
        raise ValueError(f'no assets/{texture_set}/manifest.json under {upstream}')
    pieces = _read_pieces(folder, 'upstream')
    overlay_records = []
    for index, overlay in enumerate(overlays):
        overlay = Path(overlay)
        overlay_folder = _set_folder(overlay, texture_set)
        if overlay_folder is None:
            raise ValueError(f'overlay {overlay} has no {texture_set}/manifest.json')
        origin = f'overlay{index}'
        provenance = overlay / 'provenance.json'
        overlay_records.append({
            'origin': origin,
            'folder': overlay.name,
            'provenance': json.loads(provenance.read_text(encoding='utf-8')) if provenance.is_file() else None,
        })
        pieces.update(_read_pieces(overlay_folder, origin))
    pieces = _as_layouts_draw(pieces, texture_set)
    return pieces, _derived_parts(pieces), overlay_records


def _write_set(pieces, derived, folder: Path, prefix: str, texture_set):
    """Write one set's PNGs into folder: {name: (texture record, piece)}. The folder is this tool's output alone, so
    its old pieces go first and a piece upstream dropped does not linger."""
    folder.mkdir(parents=True, exist_ok=True)
    for stale in folder.glob('*.png'):
        stale.unlink()
    written = {}
    for name in sorted({*pieces, *derived}):
        file = name + '.png'
        if name in derived:
            piece, payload, derived_from = derived[name]
            (folder / file).write_bytes(payload)
            origin = 'derived'
        else:
            piece, path, origin = pieces[name]
            shutil.copyfile(path, folder / file)
        texture = {
            'name': name,
            'file': prefix + file,
            'origin': origin,
            'sha256': hashlib.sha256((folder / file).read_bytes()).hexdigest(),
        }
        if texture_set is not None:
            texture['set'] = texture_set
        if name in derived:
            texture['derived_from'] = derived_from
        if piece['draw'] == 'tile':
            texture['address'] = 'wrap'
        if piece['draw'] == 'nine-slice':
            # A box shrinks along one axis; its smaller mips would blend its edge lines into its face.
            texture['mips'] = False
        written[name] = (texture, piece)
    return written


def build(upstream: Path, overlays=(), texture_set=DEFAULT_SET, source=SOURCE, skin=SKIN, commit=None,
          other_sets=OTHER_SETS):
    """Write the kit folder and the skin manifest from upstream's sets, overlays merged over each. texture_set is the
    base set (its pieces' sizes and pads are the skin's layout); every set in other_sets is written beside it, in its
    own subfolder, for the skin to draw from at the screen scales it matches. Returns the skin."""
    upstream = Path(upstream)
    pieces, derived, overlay_records = _set_pieces(upstream, overlays, texture_set)
    commit = commit or _upstream_commit(upstream)
    if not commit:
        raise ValueError('the upstream commit is unknown: pass a git clone or --commit')

    source = Path(source)
    base = _write_set(pieces, derived, source, '', None)
    textures = [texture for texture, _piece in base.values()]
    skin_pieces = {name: _skin_piece(name, piece) for name, (_texture, piece) in base.items()}
    other_sets = sorted(value for value in other_sets if value != texture_set)
    for stale in source.glob(set_folder_name('*')):
        if stale.is_dir() and stale.name not in {set_folder_name(value) for value in other_sets}:
            shutil.rmtree(stale)
    for other in other_sets:
        set_pieces, set_derived, _records = _set_pieces(upstream, overlays, other)
        folder = set_folder_name(other)
        written = _write_set(set_pieces, set_derived, source / folder, folder + '/', other)
        for name, (texture, piece) in sorted(written.items()):
            if name not in skin_pieces:
                # A set's piece the base set lacks has no layout size to draw at: left out.
                continue
            textures.append(texture)
            entry = {'size': [int(piece['w']), int(piece['h'])]}
            if piece['draw'] == 'nine-slice':
                entry['margins'] = [int(value) for value in piece.get('margins', [0, 0, 0, 0])]
            skin_pieces[name].setdefault('sets', {})[str(other)] = entry
        for name in sorted(set(written) - set(skin_pieces)):
            (source / folder / (name + '.png')).unlink()
    licence = upstream / 'LICENSE'
    if licence.is_file():
        shutil.copyfile(licence, source / 'LICENSE.ACUI')
    provenance = {
        'schema': 'mattekar.art-asset.v1',
        'asset_id': 'acui-kit',
        'display_name': "gvbz's ACUI interface kit",
        'provenance': 'ThirdParty',
        'authors': ['gvbz'],
        'spdx_license': 'MIT',
        'upstream': {'url': UPSTREAM_URL, 'commit': commit, 'set': texture_set, 'other_sets': other_sets,
                     'licence_file': 'LICENSE.ACUI'},
        'excluded': ['assets/game/ (retail art, read from the player DATs instead)',
                     'sym_wiki* (the ACCPP logo)', 'assets/unused/'],
        'overlays': overlay_records,
        'textures': textures,
    }
    write_json_atomic(str(source / 'provenance.json'), provenance, indent=2, encoding='utf-8', newline='\n',
                      trailing_newline=True)
    skin_pieces = [skin_pieces[name] for name in sorted(skin_pieces)]
    document = {
        'schema': 'mattekar.ui.skin',
        'version': 1,
        'name': 'acui',
        'about': 'Generated by tools/interface_art/acui_kit.py from ' + UPSTREAM_URL + ' at ' + commit
                 + '. size, margins: texels; pad: layout units the art overhangs its box on every side. sets: the'
                 + ' same pieces at other densities, each piece\'s size and margins there under its set.',
        'assetRoot': ASSET_ROOT,
        'texturePrefix': TEXTURE_PREFIX,
        'texelsPerUnit': texture_set / 100.0,
        'premultiplied': True,
        'sets': [{'set': value, 'texelsPerUnit': value / 100.0, 'assetRoot': f'{ASSET_ROOT}/{set_folder_name(value)}'}
                 for value in other_sets],
        'pieces': skin_pieces,
    }
    skin = Path(skin)
    skin.parent.mkdir(parents=True, exist_ok=True)
    # One piece a line: a re-import's diff reads piece by piece.
    head = json.dumps({key: value for key, value in document.items() if key != 'pieces'}, indent=1)[:-2]
    lines = ',\n'.join('  ' + json.dumps(entry) for entry in skin_pieces)
    skin.write_text(head + ',\n "pieces": [\n' + lines + '\n ]\n}\n', encoding='utf-8', newline='\n')
    return document


def validate_source(source=SOURCE):
    """The provenance record, after checking every piece's bytes against it."""
    source = Path(source)
    manifest = json.loads((source / 'provenance.json').read_bytes())
    if manifest.get('asset_id') != 'acui-kit' or manifest.get('spdx_license') != 'MIT' \
            or not manifest.get('upstream', {}).get('commit'):
        raise ValueError(f'Invalid {LABEL} provenance')
    for texture in manifest['textures']:
        path = source / texture['file']
        if not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != texture['sha256']:
            raise ValueError(f'{LABEL} payload hash mismatch: ' + texture['file'])
    return manifest


def _asset_root(texture):
    return f"{ASSET_ROOT}/{set_folder_name(texture['set'])}" if 'set' in texture else ASSET_ROOT


def import_textures(source=SOURCE):
    """Import every piece of every set into its folder under ASSET_ROOT with the UI settings, and delete textures no
    longer in it. Editor only."""
    import unreal  # noqa: PLC0415 -- only inside the editor

    manifest = validate_source(source)
    roots = {}
    for texture in manifest['textures']:
        roots.setdefault(_asset_root(texture), []).append(texture)
    saved = []
    with tempfile.TemporaryDirectory(prefix='acui_premul_') as staging:
        staged = _stage_premultiplied(manifest, Path(source), Path(staging))
        for root, textures in roots.items():
            saved += glyph_textures.import_textures(dict(manifest, textures=textures), staged, root, texture_name,
                                                    LABEL)
    # Everything under the kit's folder is this tool's: a texture the manifest no longer lists goes, a whole set
    # dropped from the import included.
    wanted = {f"{_asset_root(texture)}/{texture_name(texture['name'])}" for texture in manifest['textures']}
    for asset in unreal.EditorAssetLibrary.list_assets(ASSET_ROOT, recursive=True):
        package = asset.split('.')[0]
        if package not in wanted:
            unreal.EditorAssetLibrary.delete_asset(package)
    for folder in unreal.EditorAssetLibrary.list_assets(ASSET_ROOT, recursive=False, include_folder=True):
        folder = folder.rstrip('/')
        if folder.rsplit('/', 1)[-1].startswith(set_folder_name('')) and folder not in roots \
                and not unreal.EditorAssetLibrary.list_assets(folder, recursive=True):
            unreal.EditorAssetLibrary.delete_directory(folder)
    return saved


def scrub_textures(source=SOURCE):
    """Strip the dev box's paths from the imported pieces (after import_textures)."""
    manifest = validate_source(source)
    roots = {}
    for texture in manifest['textures']:
        roots.setdefault(_asset_root(texture), []).append(texture)
    report = []
    for root, textures in roots.items():
        report += glyph_textures.scrub_textures(dict(manifest, textures=textures), root, texture_name, LABEL)
    return report


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    commands = parser.add_subparsers(dest='command')
    build_parser = commands.add_parser('build', help='import a texture set from an ACUI clone')
    build_parser.add_argument('--upstream', required=True, type=Path, help='an ACUI clone at the commit to pin')
    build_parser.add_argument('--overlay', action='append', default=[], type=Path,
                              help='a Mattekar-authored folder of pieces in the same schema, merged over upstream')
    build_parser.add_argument('--set', type=int, default=DEFAULT_SET, dest='texture_set')
    build_parser.add_argument('--commit', help='the upstream commit, when --upstream is not a git clone')
    arguments = parser.parse_args(argv)
    if arguments.command == 'build':
        document = build(arguments.upstream, arguments.overlay, arguments.texture_set, commit=arguments.commit)
        others = ', '.join(str(entry['set']) for entry in document['sets'])
        print(f"acui kit: {len(document['pieces'])} pieces from set {arguments.texture_set}, also drawn from {others}")
        return 0
    manifest = validate_source()
    print(f"acui kit: {len(manifest['textures'])} payloads match provenance.json")
    return 0


if __name__ == '__main__':
    sys.exit(main())
