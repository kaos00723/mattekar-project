"""Check saved twin-trunk tree topology, semantic UV frames and shader dependencies."""
import json
import math
from pathlib import Path
import struct
import sys

import unreal

sys.path.insert(0,str(Path(__file__).resolve().parent))
import authored_surface_tiers

ROOT='/Game/Mattekar/Rendition/WorldArt/TemperateCorner'
ASSET='temperate-twin-trunk-broadleaf'


def stem_hit(a,b,c,x,height):
    """Intersect actual render triangles across each stem at two metres high."""
    direction=unreal.Vector(0,1,0)
    edge1,edge2=b-a,c-a
    normal=direction.cross(edge2);determinant=edge1.dot(normal)
    if abs(determinant)<.000001:return None
    delta=unreal.Vector(x,-400,height)-a
    u=delta.dot(normal)/determinant
    if not 0<=u<=1:return None
    normal=delta.cross(edge1);v=direction.dot(normal)/determinant
    if v<0 or u+v>1:return None
    distance=edge2.dot(normal)/determinant
    return distance if 0<=distance<=800 else None


def source_frames(path):
    data=path.read_bytes()
    size=struct.unpack_from('<I',data,12)[0]
    document=json.loads(data[20:20+size])
    binary=20+size+8
    attributes=document['meshes'][0]['primitives'][0]['attributes']
    coordinates=[]
    for name in ('TEXCOORD_1','TEXCOORD_2'):
        accessor=document['accessors'][attributes[name]]
        if accessor['componentType']!=5126 or accessor['type']!='VEC2':
            raise RuntimeError('Expected floating point semantic pivot UVs')
        view=document['bufferViews'][accessor['bufferView']]
        offset=binary+view.get('byteOffset',0)+accessor.get('byteOffset',0)
        stride=view.get('byteStride',8)
        coordinates.append([struct.unpack_from('<ff',data,offset+i*stride)
                            for i in range(accessor['count'])])
    return {xy+za for xy,za in zip(*coordinates)}


def source_leaf_up(path):
    """Mean glTF +Y (UE +Z) component of leaf triangle face normals in the source GLB."""
    data=path.read_bytes()
    size=struct.unpack_from('<I',data,12)[0]
    document=json.loads(data[20:20+size])
    binary=20+size+8
    primitive=document['meshes'][0]['primitives'][0]
    def read_accessor(index, fmt):
        accessor=document['accessors'][index]
        view=document['bufferViews'][accessor['bufferView']]
        offset=binary+view.get('byteOffset',0)+accessor.get('byteOffset',0)
        step=struct.calcsize(fmt)
        stride=view.get('byteStride',step)
        return [struct.unpack_from(fmt,data,offset+i*stride) for i in range(accessor['count'])]
    positions=read_accessor(primitive['attributes']['POSITION'],'<fff')
    uvs=read_accessor(primitive['attributes']['TEXCOORD_0'],'<ff')
    idx_acc=document['accessors'][primitive['indices']]
    idx_fmt='<H' if idx_acc['componentType']==5123 else '<I'
    indices=[v[0] for v in read_accessor(primitive['indices'],idx_fmt)]
    total_y,count=0.0,0
    for i in range(0,len(indices),3):
        a,b,c=indices[i],indices[i+1],indices[i+2]
        u,v=uvs[a]
        if not (u<1.5 and 0.0<=v<=1.01):
            continue
        pa,pb,pc=positions[a],positions[b],positions[c]
        e1=(pb[0]-pa[0],pb[1]-pa[1],pb[2]-pa[2])
        e2=(pc[0]-pa[0],pc[1]-pa[1],pc[2]-pa[2])
        nx=e1[1]*e2[2]-e1[2]*e2[1]
        ny=e1[2]*e2[0]-e1[0]*e2[2]
        nz=e1[0]*e2[1]-e1[1]*e2[0]
        length=math.sqrt(nx*nx+ny*ny+nz*nz)
        if length>1e-12:
            total_y+=ny/length
            count+=1
    if not count:
        raise RuntimeError('No leaf triangles in '+path.name)
    return total_y/count


def verify(asset=ASSET, material_name='M_temperate_twin_trunk_broadleaf',
           stem_x=(-160,145), stem_height=200, minimum_depth=175):
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop PIE before verifying source mesh settings')
    source=Path(unreal.Paths.project_dir())/'SourceArt/Mattekar/Rendition/WorldArt/TemperateCorner'
    mesh=unreal.load_asset(f'{ROOT}/{asset}/StaticMeshes/{asset}')
    editor=unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    levels=len(json.loads((source/(asset+'.provenance.json')).read_text())['lod']['screen_sizes'])
    if mesh.get_num_lods()!=levels or mesh.get_editor_property('nanite_settings').enabled:
        raise RuntimeError('Expected %d authored non-Nanite LODs'%levels)
    if editor.get_simple_collision_count(mesh) or editor.get_convex_collision_count(mesh):
        raise RuntimeError('Twin-trunk tree must retain native gameplay collision')
    lod0=json.loads((source/(asset+'.provenance.json')).read_text())
    screens=editor.get_lod_screen_sizes(mesh)
    if len(screens)!=levels or any(abs(a-b)>.0001 for a,b in zip(screens,lod0['lod']['screen_sizes'])):
        raise RuntimeError('Twin-trunk tree LOD screen thresholds changed')
    padding=lod0['geometry']['maximum_wind_offset_cm']
    for key in ('positive_bounds_extension','negative_bounds_extension'):
        extent=mesh.get_editor_property(key)
        if min(extent.x,extent.y,extent.z)<padding:
            raise RuntimeError('Twin-trunk tree wind bounds are too small')
    counts=[]
    lod0_leaf_up=None
    for level in range(levels):
        name=asset+('-lod'+str(level) if level else '')
        record=json.loads((source/(name+'.provenance.json')).read_text())
        count=mesh.get_num_triangles(level)
        if count!=record['geometry']['triangles'] or (counts and count>=counts[-1]):
            raise RuntimeError('Twin-trunk tree LOD budget mismatch')
        counts.append(count)
        leaf_up=source_leaf_up(source/(name+'.glb'))
        if level==0:
            lod0_leaf_up=leaf_up
        elif lod0_leaf_up*leaf_up<=0.0 or abs(leaf_up)<0.3:
            raise RuntimeError('Twin-trunk LOD%d leaf winding flipped relative to LOD0: %.3f vs %.3f'%(
                level,leaf_up,lod0_leaf_up))
        settings=editor.get_lod_build_settings(mesh,level)
        if not settings.use_full_precision_u_vs or settings.generate_lightmap_u_vs or editor.get_num_uv_channels(mesh,level)!=3:
            raise RuntimeError('Twin-trunk tree semantic UV settings changed')
        if any(editor.get_lod_material_slot(mesh,level,section)!=0 for section in range(mesh.get_num_sections(level))):
            raise RuntimeError('Twin-trunk tree LOD has an invalid material slot')
        expected=source_frames(source/(name+'.glb'))
        description=mesh.get_static_mesh_description(level)
        actual=set()
        leaves=0
        for index in range(description.get_vertex_instance_count()):
            identity=unreal.VertexInstanceID(index)
            xy=description.get_vertex_instance_uv(identity,1)
            za=description.get_vertex_instance_uv(identity,2)
            actual.add((xy.x,xy.y,za.x,za.y))
            uv=description.get_vertex_instance_uv(identity,0)
            leaves+=uv.x<1.5 and 0<=uv.y<=1
        for a,b in ((actual,expected),(expected,actual)):
            if any(not any(max(abs(x-y) for x,y in zip(frame,wanted))<1e-5 for wanted in b) for frame in a):
                raise RuntimeError('Twin-trunk tree branch pivots changed during import')
        dynamic=unreal.DynamicMesh()
        _,outcome=unreal.GeometryScript_AssetUtils.copy_mesh_from_static_mesh(
            mesh,dynamic,unreal.GeometryScriptCopyMeshFromAssetOptions(),
            unreal.GeometryScriptMeshReadLOD(
                lod_type=unreal.GeometryScriptLODType.RENDER_DATA,lod_index=level))
        if outcome!=unreal.GeometryScriptOutcomePins.SUCCESS:
            raise RuntimeError('Cannot inspect forked render vertex colors')
        anchored,moving=0,0
        stem_hits=[[],[]]
        for triangle in range(dynamic.get_triangle_count()):
            _,a,b,c,valid=dynamic.get_triangle_vertex_colors(triangle)
            if not valid:
                raise RuntimeError('Twin-trunk LOD lost vertex colors')
            for color in (a,b,c):
                if not math.isfinite(color.a) or not -.00001<=color.a<=1.00001:
                    raise RuntimeError('Invalid motion alpha')
                anchored+=color.a<.00001
                moving+=color.a>.99999
            if max(a.a,b.a,c.a)<.00001:
                valid,pa,pb,pc=dynamic.get_triangle_positions(triangle)
                if not valid:raise RuntimeError('Missing render triangle position')
                if min(pa.z,pb.z,pc.z)<=stem_height<=max(pa.z,pb.z,pc.z):
                    for index,x in enumerate(stem_x):
                        hit=stem_hit(pa,pb,pc,x,stem_height)
                        if hit is not None:stem_hits[index].append(hit)
        if not anchored or not moving or not leaves:
            raise RuntimeError('Twin-trunk LOD lost anchored trunk, moving branches or leaves')
        depth=[max(hits)-min(hits) if len(hits)>1 else 0 for hits in stem_hits]
        if min(depth)<minimum_depth:
            raise RuntimeError('Twin-trunk render LOD lost paired stem thickness: '+str((level,depth)))
        print('TWIN_TRUNK_LOD_VERIFIED',level,count,'triangles',len(actual),'bough frames',leaves,'leaf corners')
        print('TWIN_TRUNK_STEM_DEPTH_CM',level,depth)
    master=f'{ROOT}/{material_name}'
    if mesh.get_material(0).get_path_name()!=master+'.'+material_name:
        raise RuntimeError('Twin-trunk tree material binding changed')
    materials=[unreal.load_asset(master)]+[unreal.load_asset(
        authored_surface_tiers.contract.authored_variant_path(master,tier))
        for tier in authored_surface_tiers.contract.TIERS]
    authored_surface_tiers.verify_shader_maps(materials)
    registry=unreal.AssetRegistryHelpers.get_asset_registry()
    options=unreal.AssetRegistryDependencyOptions(
        include_soft_package_references=True,include_hard_package_references=True)
    pending=[mesh.get_path_name().split('.')[0],*[m.get_path_name().split('.')[0] for m in materials]]
    visited=set()
    while pending:
        package=pending.pop()
        if package in visited:
            continue
        visited.add(package)
        for dependency in registry.get_dependencies(package,options):
            path=str(dependency)
            if any(marker in path for marker in ('_LocalArtAuditions','/Transient','/__TemperateLODImport')):
                raise RuntimeError('Saved twin-trunk tree depends on an audition: '+path)
            if path.startswith('/Game/'):
                pending.append(path)
    print('TWIN_TRUNK_TREE_VERIFIED',counts,len(visited),'saved packages')


if __name__=='__main__':
    verify()
