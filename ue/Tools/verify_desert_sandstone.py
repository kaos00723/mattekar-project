"""Verify saved family assets and live native placement/variation bindings."""
import json
from pathlib import Path
import sys

import unreal

HERE = Path(__file__).resolve().parent
sys.path.insert(0,str(HERE))
sys.path.insert(0,str(HERE.parents[1]))
from tools.world_art.desert_sandstone_catalog import ASSET_ROOT, mesh_path, validate_source, validate_cluster_grounding, stone_finish
from art_preview_session import TAG

# A mirrored rock renders above its native placement by at most the road-paving rise.
# Live mode (`py verify_desert_sandstone.py live [AcAssets dir]`) checks every resident
# copy's seed against its native placement (sandstone_seed_check).
MAX_PRESENTATION_LIFT_CM = 100


def saved():
    payload = validate_source()
    for asset,spec in payload['assets'].items():
        mesh = unreal.load_asset(mesh_path(asset))
        if not mesh or mesh.get_num_lods()!=4:
            raise RuntimeError('Missing saved LOD chain '+asset)
        counts = [mesh.get_num_triangles(level) for level in range(4)]
        if counts!=spec['triangles'] or any(mesh.get_num_sections(level)!=1 for level in range(4)):
            raise RuntimeError('Saved sandstone topology mismatch '+asset)
        if mesh.get_editor_property('nanite_settings').enabled:
            raise RuntimeError('Unexpected Nanite build '+asset)
        if spec['canonical_identity'] in ('0200068B','020004BF'):
            for level in range(4):
                description = mesh.get_static_mesh_description(level)
                points = [description.get_vertex_position(unreal.VertexID(index))
                          for index in range(description.get_vertex_count())]
                indices = [description.get_vertex_instance_vertex(description.get_triangle_vertex_instance(
                    unreal.TriangleID(index),corner)).id_value
                    for index in range(description.get_triangle_count()) for corner in range(3)]
                ranges = validate_cluster_grounding(dict(
                    vertices=[(p.x,p.y,p.z) for p in points],triangles=indices))
                print('SANDSTONE_CLUSTER_CONTACT',level,ranges)
        for slot in range(len(mesh.get_editor_property('static_materials'))):
            expected = '/'+stone_finish(spec['canonical_identity'])
            if not mesh.get_material(slot).get_path_name().startswith(ASSET_ROOT+expected):
                raise RuntimeError('Unexpected saved material '+asset)
    import surface_shader_variants as contract
    surfaces = []
    for master in sorted({ASSET_ROOT+'/'+stone_finish(s['canonical_identity']) for s in payload['assets'].values()}):
        surfaces.extend([master]+[contract.authored_variant_path(master,tier) for tier in contract.TIERS])
    for path in surfaces:
        surface = unreal.load_asset(path)
        errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(surface)
        if errors:
            raise RuntimeError(path+': '+str(errors))
        print('SANDSTONE_SHADER',path,unreal.MaterialEditingLibrary.get_statistics(surface))
    print('SANDSTONE_SAVED_PASS',len(payload['assets']),'meshes,',len(surfaces),'material shader maps')


def live(asset_root=None):
    from sandstone_seed_check import Rendered, check, landblocks_near, load_natives
    payload = validate_source()
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
    if not world:
        raise RuntimeError('Start PIE before inspecting permanent placement bindings')
    origin = unreal.GameplayStatics.get_world_origin_location(world)
    routes = {'AcSource_0x'+key:(int(key,16),mesh_path(asset)) for key,asset in payload['routes'].items()}
    rendered = []
    for actor in unreal.GameplayStatics.get_all_actors_of_class(world,unreal.Actor):
        if TAG in [str(tag) for tag in actor.tags]:
            raise RuntimeError('Temporary art preview is still active')
        for component in actor.get_components_by_class(unreal.StaticMeshComponent):
            route = next((routes[str(tag)] for tag in component.component_tags if str(tag) in routes),None)
            if not route:
                continue
            identity,expected_path = route
            instanced = isinstance(component,unreal.InstancedStaticMeshComponent)
            # The island presenter fits a mineral crown over generated vents.
            # Its transform is no longer the seed position. Object vents stay native.
            if (identity==0x020003CB and instanced and component.static_mesh and
                    component.static_mesh.get_path_name() ==
                    '/Game/Mattekar/Rendition/Biome/P2/SM_VolcanicFractureCrown.SM_VolcanicFractureCrown'):
                print('SANDSTONE_GEYSER_CROWN',component.get_instance_count())
                continue
            if not component.static_mesh or component.static_mesh.get_path_name()!=expected_path:
                raise RuntimeError('Native route did not select saved sandstone '+hex(identity))
            width = component.get_editor_property('num_custom_data_floats') if instanced else 0
            values = list(component.get_editor_property('per_instance_sm_custom_data')) if instanced else list(unreal.AcHoltburgPreviewLibrary.get_custom_primitive_data(component))
            if instanced and width!=3:
                raise RuntimeError('Sandstone lost native snow channels or its appended seed')
            for index in range(component.get_instance_count() if instanced else 1):
                transform = component.get_instance_transform(index,True) if instanced else component.get_world_transform()
                absolute = tuple(getattr(transform.translation,axis)+getattr(origin,axis) for axis in ('x','y','z'))
                slot = index*width+2 if instanced else 7
                # A static's seed is primitive slot 7; a shorter array never had it bound.
                seed = int(values[slot]) if slot<len(values) else None
                rendered.append(Rendered(identity,absolute,seed,
                    f'actor {actor.get_name()} component {component.get_name()} '
                    f'{"instance "+str(index)+" " if instanced else ""}slot {slot} of {len(values)} {values[:8]}'))
    if not rendered:
        raise RuntimeError('No resident family placements to verify')
    root = Path(asset_root) if asset_root else Path(unreal.Paths.project_content_dir())/'AcAssets'
    outdoor,cells = load_natives(root,{copy.identity for copy in rendered},
        landblocks_near(copy.absolute for copy in rendered))
    result = check(rendered,outdoor,cells,MAX_PRESENTATION_LIFT_CM)
    for line in result.cell_statics:
        print('SANDSTONE_CELL_STATIC_UNSEEDED',line)
    for line in result.server_only:
        print('SANDSTONE_SERVER_ONLY_UNVERIFIED',line)
    if result.errors:
        raise RuntimeError(f'{len(result.errors)} sandstone seed failure(s):\n'+'\n'.join(result.errors))
    placements = result.placements
    identities = {}
    for key in placements:
        name = f'{int(key.split(":")[0]):08X}'
        identities[name] = identities.get(name,0)+1
    old_path = Path(unreal.Paths.project_saved_dir())/'ArtPreview/desert-sandstone-seeds.json'
    previous = json.loads(old_path.read_bytes()) if old_path.is_file() else {}
    common = placements.keys()&previous.keys()
    if any(placements[key]!=previous[key] for key in common):
        raise RuntimeError('Permanent promotion rerolled an accepted placement')
    print('SANDSTONE_LIVE_PASS',json.dumps(dict(placements=len(placements),identities=identities,
        distinct_seeds=len(set(placements.values())),presented_copies=result.presented,
        cell_statics=len(result.cell_statics),server_only_unverified=len(result.server_only),accepted_seeds_preserved=len(common))))


if __name__=='__main__':
    live(sys.argv[2] if len(sys.argv)>2 else None) if len(sys.argv)>1 and sys.argv[1]=='live' else saved()
