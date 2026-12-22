"""Rebuild the world fern and the fern beside the boulder from public SourceArt (#4298).

Native setup 02001067 adds close detail to 02001064's six-frond spread.
Setup 02001065 and GfxObj 010031AF keep three narrower clumps around a stone.
All use the forest fern's wind. The giant adds relief to the tissue. The stone
keeps M_BiomeStone. Run in the editor outside PIE.

    py "<repo>/ue/Tools/import_world_fern.py"

It also rebuilds M_temperate_world_fern, the earlier fern tissue master that the shrub-stones
brush still wears, from the tissue maps the world fern's record keeps.
"""
import hashlib
import json
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from temperate_conifer_authored_lods import install

ROOT = '/Game/Mattekar/Rendition/WorldArt/TemperateCorner'
FERN_MATERIAL = '/Game/Mattekar/Rendition/WorldArt/ForestTallFern/M_ForestTallFern'
GIANT_MATERIAL = ROOT+'/M_GiantFern'
STONE_MATERIAL = '/Game/Mattekar/Rendition/Biome/P2/M_BiomeStone'
# Each asset's sections in slot order: (slot name, saved material).
ASSETS = {
    'temperate-world-fern': (('Foliage', FERN_MATERIAL),),
    'temperate-giant-fern': (('Foliage', GIANT_MATERIAL),),
    'temperate-fern-stones': (('Foliage', FERN_MATERIAL), ('Stone', STONE_MATERIAL)),
}
BRUSH_MASTER = ROOT + '/M_temperate_world_fern'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def source_folder():
    return Path(unreal.Paths.project_dir())/'SourceArt/Mattekar/Rendition/WorldArt/TemperateCorner'


def rebuild_brush_master():
    """M_temperate_world_fern, material only: the shrub-stones brush's foliage surface."""
    importer = Path(__file__).with_name('import_temperate_wind_tree.py')
    exec(compile(importer.read_text(), str(importer), 'exec'), {
        '__file__': str(importer), 'TREE_ASSET': 'temperate-world-fern',
        'TREE_FOLDER': 'TemperateCorner', 'TREE_BARK': False,
        'TREE_MATERIAL': 'M_temperate_world_fern', 'TREE_MATERIAL_ONLY': True,
    })
    return BRUSH_MASTER


def giant_surface():
    """Keep the forest wind and weather. Give the tall pinnae oblique ribs between folds."""
    from material_graph_edit import batch, quiet
    from seasonal_vegetation_material import winter_fern
    material = unreal.load_asset(GIANT_MATERIAL) if unreal.EditorAssetLibrary.does_asset_exist(
        GIANT_MATERIAL) else unreal.AssetToolsHelpers.get_asset_tools().duplicate_asset(
            'M_GiantFern', ROOT, unreal.load_asset(FERN_MATERIAL))
    nodes = [n for n in unreal.MaterialEditingLibrary.get_material_expressions(material)
             if isinstance(n, unreal.MaterialExpressionCustom)]
    tissue, = [n for n in nodes if 'float3 Tissue=' in n.get_editor_property('code')]
    body = (source_folder().parent/'AcademyFern/leaf_surface.hlsl').read_text(encoding='ascii')
    with batch(material) as change:
        quiet(tissue, 'code', body + """
float X=UV.x*2-1;
float F=abs(X);
float Phase=17*(1-UV.y)-.52*F-.18*F*F+.13*X+.12*sin(23*UV.y);
float Fade=Leaf*(1-smoothstep(.09,.42,fwidth(Phase)));
float P=frac(Phase+.5)-.5;
float Rib=1-smoothstep(.012,.074,abs(P));
float Spine=1-smoothstep(.012,.058,F);
float Lift=(Rib*(1-F)*.42+Spine*.58)*Fade;
DryColor=DryColor*(1+Lift)+Lift*float3(.072,.082,.013);
float Slope=P*Rib*9+.114*sin(6.283185*Phase);
float2 Curl=float2(X*.28+sign(X)*Slope*.36,Slope);
MkOutDryNormal=normalize(DryNormal+float3(Curl*Fade,0));
MkOutDryRoughness=DryRoughness-.14*Lift;
MkOutTransmission=Transmission;
return DryColor;
""")
        winter_fern(material)
    if change.errors:
        raise RuntimeError(str(change.errors))
    assert unreal.EditorAssetLibrary.save_loaded_asset(material, only_if_is_dirty=False)


def import_fern(asset, sections):
    source = source_folder()
    records = []
    for level in range(4):
        name = asset+('-lod'+str(level) if level else '')
        record = json.loads((source/(name+'.provenance.json')).read_bytes())
        if record['provenance'] != 'ProjectAuthored' or record['spdx_license'] != 'MIT':
            raise ValueError(f'{name} must have original MIT provenance')
        for suffix, key in (('.glb', 'export'), ('.mesh.json', 'promotion')):
            if digest(source/(name+suffix)) != record[key]['sha256']:
                raise ValueError(f'{name}{suffix} differs from its provenance')
        if record['surface']['shared_materials'] != [path for _slot, path in sections]:
            raise ValueError(f'{name} names different surfaces')
        records.append(record)
    materials = [unreal.load_asset(path) for _slot, path in sections]
    if not all(materials):
        raise RuntimeError('Import the forest tall fern (import_forest_tall_fern.py) first')
    assets = '/Interchange/Pipelines/DefaultGLTFAssetsPipeline.DefaultGLTFAssetsPipeline'
    gltf = '/Interchange/Pipelines/DefaultGLTFPipeline.DefaultGLTFPipeline'
    pipeline = unreal.load_object(None, assets)
    pipeline.get_editor_property('mesh_pipeline').set_editor_property('generate_lightmap_u_vs', False)
    common = pipeline.get_editor_property('common_meshes_properties')
    common.set_editor_property('use_full_precision_u_vs', True)
    common.set_editor_property('use_high_precision_tangent_basis', False)
    parameters = unreal.ImportAssetParameters()
    parameters.is_automated = True
    parameters.replace_existing = True
    parameters.override_pipelines = [unreal.SoftObjectPath(assets), unreal.SoftObjectPath(gltf)]
    manager = unreal.InterchangeManager.get_interchange_manager_scripted()
    if not manager.import_asset(ROOT, manager.create_source_data(str(source/(asset+'.glb'))), parameters):
        raise RuntimeError(f'{asset} import failed')
    manager.wait_until_all_tasks_done(False)
    mesh = unreal.load_asset(f'{ROOT}/{asset}/StaticMeshes/{asset}')
    if not isinstance(mesh, unreal.StaticMesh):
        raise RuntimeError(f'{asset} mesh is missing')
    if len(mesh.get_editor_property('static_materials')) != len(sections):
        raise RuntimeError(f'{asset} imported a different number of sections')
    mesh.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=material,
        material_slot_name=slot) for (slot, _path), material in zip(sections, materials)])
    nanite = mesh.get_editor_property('nanite_settings')
    nanite.enabled = False
    mesh.set_editor_property('nanite_settings', nanite)
    install(mesh)
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    editor.remove_collisions(mesh)
    # Native placement keeps gameplay collision. The foliage save hook derives
    # the camera core, and the bend and flutter stay inside the padded bounds.
    mesh.set_editor_property('lod_for_collision', 3)
    padding = records[0]['geometry']['maximum_wind_offset_cm']
    for name in ('positive_bounds_extension', 'negative_bounds_extension'):
        mesh.set_editor_property(name, unreal.Vector(padding, padding, padding))
    for level, record in enumerate(records):
        used = {editor.get_lod_material_slot(mesh, level, section)
                for section in range(mesh.get_num_sections(level))}
        if (mesh.get_num_triangles(level) != record['geometry']['triangles']
                or editor.get_num_uv_channels(mesh, level) != 3 or used != set(range(len(sections)))):
            raise RuntimeError(f'{asset} LOD{level} changed its geometry, wind UVs or sections')
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False):
        raise RuntimeError(f'{asset} save failed')
    # The GLB's named sections import as throwaway material instances; the mesh binds its own.
    unused = f'{ROOT}/{asset}/Materials'
    if unreal.EditorAssetLibrary.does_directory_exist(unused):
        assert unreal.EditorAssetLibrary.delete_directory(unused)
    print('WORLD_FERN_SAVED', asset, [mesh.get_num_triangles(level) for level in range(4)])


def build():
    """Rebuild the three ferns and the brush master."""
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before importing the world fern')
    rebuild_brush_master()
    giant_surface()
    for asset, sections in ASSETS.items():
        import_fern(asset, sections)


if __name__ == '__main__':
    build()
