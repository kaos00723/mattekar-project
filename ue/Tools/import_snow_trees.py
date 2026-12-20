"""Import the green DarkMoss fir. The two farmed snow pines are separate props."""
from pathlib import Path
import runpy

import unreal

name = 'darkmoss-fir'
tree = runpy.run_path(str(Path(__file__).with_name('import_temperate_wind_tree.py')), init_globals={
    'TREE_FOLDER': 'SnowTrees', 'TREE_ASSET': name, 'TREE_MATERIAL': 'M_DarkmossFir',
    'TREE_MATERIAL_ONLY': True,
})

from temperate_conifer_authored_lods import install
from tree_mesh_import import import_mesh

mesh = import_mesh(tree['root'], name, tree['glb'])
for slot in range(len(mesh.static_materials)):
    mesh.set_material(slot, tree['material'])
# Small boughs use the authored sway allowance, without the forest trees' 140 cm floor.
bound = tree['record']['geometry']['maximum_wind_offset_cm']
for key in ('positive_bounds_extension', 'negative_bounds_extension'):
    mesh.set_editor_property(key, unreal.Vector(bound, bound, bound))
install(mesh)
print('DARKMOSS_FIR', mesh.get_bounds().sphere_radius, [mesh.get_num_triangles(i) for i in range(4)])
