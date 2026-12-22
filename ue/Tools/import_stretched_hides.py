"""Install the fitted pelts and their rigid supports on the original assembly."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rigid_world_art


def build():
    folder = 'StretchedHides'
    source = rigid_world_art.trees.SOURCE.with_name(folder)
    assets = {file.stem: file.stem for file in source.glob('hide-????????.glb')}
    if not assets:
        raise RuntimeError('No fitted hides in '+str(source))
    rigid_world_art.build(folder, 'rawhide.hlsl', assets)


if __name__ == '__main__':
    build()
