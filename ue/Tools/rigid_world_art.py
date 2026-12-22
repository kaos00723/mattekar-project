"""Import rigid WorldArt meshes with strand UVs, vertex pigment and authored LODs."""
import json
from pathlib import Path
import sys

import unreal

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[1]))
import material_weather_intent
import authored_roof_weather as weather
import temperate_conifer_authored_lods
import tree_mesh_import
from material_graph_edit import (batch, clear_expressions, interpolated, mesh_position, quiet,
                                 require_no_play_session, surface_node)
from tools.world_art import temperate_tree_catalog as trees


def import_devices(root, source):
    task = unreal.AssetImportTask()
    task.set_editor_property('filename', str(source / 'T_Devices.png'))
    task.set_editor_property('destination_path', root)
    task.set_editor_property('automated', True)
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('save', False)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    atlas = unreal.load_asset(root + '/T_Devices')
    if not atlas:
        raise RuntimeError('Failed to import the painted cloth devices')
    atlas.set_editor_property('srgb', True)
    # Aligned 2x2 box reductions keep each power-of-two tile independent.
    atlas.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    if not unreal.EditorAssetLibrary.save_loaded_asset(atlas, only_if_is_dirty=False):
        raise RuntimeError('Failed to save the painted cloth devices')
    return atlas


def import_skin_maps(root, source):
    maps = {}
    for kind, binding, compression, sampler in [
            ('Bark', 'BarkMap', 'TC_BC7', 'SAMPLERTYPE_LINEAR_COLOR'),
            ('Paint', 'PaintMap', 'TC_BC7', 'SAMPLERTYPE_COLOR'),
            ('Normal', 'GrainMap', 'TC_NORMALMAP', 'SAMPLERTYPE_NORMAL'),
            ('Skin', 'SkinMap', 'TC_MASKS', 'SAMPLERTYPE_MASKS')]:
        name = 'T_Bark' if kind == 'Bark' else 'T_Rawhide'+kind
        task = unreal.AssetImportTask()
        task.set_editor_property('filename', str(source/(name+'.png')))
        task.set_editor_property('destination_path', root)
        task.set_editor_property('automated', True)
        task.set_editor_property('replace_existing', True)
        task.set_editor_property('save', False)
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        texture = unreal.load_asset(root+'/'+name)
        texture.set_editor_property('compression_settings', getattr(unreal.TextureCompressionSettings, compression))
        texture.set_editor_property('srgb', kind == 'Paint')
        texture.set_editor_property('never_stream', False)
        address = unreal.TextureAddress.TA_WRAP if kind == 'Bark' else unreal.TextureAddress.TA_CLAMP
        texture.set_editor_property('address_x', address)
        texture.set_editor_property('address_y', address)
        texture.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
        if not unreal.EditorAssetLibrary.save_loaded_asset(texture, only_if_is_dirty=False):
            raise RuntimeError('Cannot save '+name)
        maps[binding] = texture, getattr(unreal.MaterialSamplerType, sampler)
    return maps


def material(root, shader, *, devices=None, master=None, motion=None, finish=None, specular=False, cutout=False,
             metal=False, foliage=False, worn=False):
    master = master or 'M_' + root.rsplit('/', 1)[1]
    if master == 'M_TornHangings':
        devices = import_devices(root, shader.parent)
        # Remove this pin when issue #9061 is fixed: after a cold start the streamer can
        # leave the paint at its smallest mips for as long as you stand there.
        devices.set_editor_property('never_stream', True)
        if not unreal.EditorAssetLibrary.save_loaded_asset(devices, only_if_is_dirty=False):
            raise RuntimeError('Failed to pin the painted cloth devices')
    skins = import_skin_maps(root, shader.parent) if master == 'M_StretchedHides' else {}
    path = root + '/' + master
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        result = unreal.load_asset(path)
    else:
        result = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            master, root, unreal.Material, unreal.MaterialFactoryNew())
    editing = unreal.MaterialEditingLibrary

    def node(cls):
        return editing.create_material_expression(result, cls)

    with batch(result):
        clear_expressions(result)
        quiet(result, 'tangent_space_normal', False)
        quiet(result, 'used_with_instanced_static_meshes', True)
        quiet(result, 'dithered_lod_transition', True)
        pigment = node(unreal.MaterialExpressionVertexColor)
        position = node(unreal.MaterialExpressionWorldPosition)
        bindings = dict(UV=node(unreal.MaterialExpressionTextureCoordinate), Color=pigment, Kind=(pigment, 'A'),
                        P=position, Model=interpolated(result, mesh_position(result, position)),
                        NormalWS=node(unreal.MaterialExpressionVertexNormalWS))
        outputs = [('Colour', 3), ('Normal', 3), ('Roughness', 1)]
        for key, (texture, sampler) in skins.items():
            sample = node(unreal.MaterialExpressionTextureObject)
            quiet(sample, 'texture', texture)
            quiet(sample, 'sampler_type', sampler)
            bindings[key] = sample
        if devices:
            paint = node(unreal.MaterialExpressionTextureObject)
            quiet(paint, 'texture', devices)
            bindings['Devices'] = paint
        if devices or specular:
            outputs.append(('Specular', 1))
        if metal:
            outputs.append(('Metallic', 1))
        if devices or skins:
            # Placement heading varies wear without swimming on world-origin shifts.
            across = node(unreal.MaterialExpressionConstant3Vector)
            quiet(across, 'constant', unreal.LinearColor(0., 1., 0., 1.))
            axis = node(unreal.MaterialExpressionTransform)
            quiet(axis, 'transform_source_type',
                  unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
            quiet(axis, 'transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
            if not editing.connect_material_expressions(across, '', axis, ''):
                raise RuntimeError('Cannot transform hanging normal')
            bindings['PanelAxis' if devices else 'StandAxis'] = interpolated(result, axis)
        if cutout:
            quiet(result, 'blend_mode', unreal.BlendMode.BLEND_MASKED)
            quiet(result, 'opacity_mask_clip_value', .4)
            outputs.append(('Opacity', 1))
        if foliage:
            # Clipped plants pass light through their leaves like the kit's other plants.
            quiet(result, 'shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
            outputs.append(('Subsurface', 3))
        if worn:
            # The share of settled snow that feet keep off this surface.
            outputs.append(('Worn', 1))
        code = shader.read_text(encoding='ascii')
        if devices:
            # Rail flags share this cloth, but not the standards' four finished paintings.
            code = 'const bool FinishedPaintings=%s;\n%s' % (str(master == 'M_TornHangings').lower(), code)
        if finish:
            code += '\n' + finish(node, bindings)
        surface = surface_node(result, code, bindings, outputs)
        for name, prop in (('Colour', unreal.MaterialProperty.MP_BASE_COLOR),
                           ('Normal', unreal.MaterialProperty.MP_NORMAL),
                           ('Roughness', unreal.MaterialProperty.MP_ROUGHNESS)):
            if not editing.connect_material_property(surface[name], '', prop):
                raise RuntimeError('Cannot connect rigid surface '+name)
        if cutout and not editing.connect_material_property(
                surface['Opacity'], '', unreal.MaterialProperty.MP_OPACITY_MASK):
            raise RuntimeError('Cannot connect rigid cutout')
        if metal and not editing.connect_material_property(
                surface['Metallic'], '', unreal.MaterialProperty.MP_METALLIC):
            raise RuntimeError('Cannot connect rigid metal')
        if foliage and not editing.connect_material_property(
                surface['Subsurface'], '', unreal.MaterialProperty.MP_SUBSURFACE_COLOR):
            raise RuntimeError('Cannot connect rigid transmission')
        specular = surface.get('Specular')
        if not specular:
            specular = node(unreal.MaterialExpressionConstant)
            quiet(specular, 'r', .24)
        if not editing.connect_material_property(specular, '', unreal.MaterialProperty.MP_SPECULAR):
            raise RuntimeError('Cannot connect rigid specular')
        if motion:
            motion(result)
        # Keep exterior-capable tiers for placed models.
        # A fitted hide inherits the frame's outdoor wrapper through AddMesh.
        gate = weather.EXTERIOR_GATE if master == 'M_StretchedHides' else None
        weather.compose(result, weather.OAK, walls=True, allow_snow=True, owner_gate=gate,
                        snow_override_weight=surface.get('Worn'))
    material_weather_intent.require(result, path)
    errors = unreal.AcHoltburgPreviewLibrary.verify_material_shader_maps(result)
    if errors or not unreal.EditorAssetLibrary.save_loaded_asset(result, only_if_is_dirty=False):
        raise RuntimeError(f'Cannot save {path}: {errors}')
    return result


def install(asset, finish, root, source):
    mesh = tree_mesh_import.import_mesh(root, asset, source/(asset+'.glb'))
    # Preserve Interchange's slot identity so a reimport maps LOD0 to the same slot.
    mesh.set_material(0, finish)
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    editor.set_lod_material_slot(mesh, 0, 0, 0)
    mesh.set_editor_property('static_materials', mesh.get_editor_property('static_materials')[:1])
    temperate_conifer_authored_lods.install(mesh)
    editor.remove_collisions(mesh)
    mesh.set_editor_property('lod_for_collision', mesh.get_num_lods()-1)
    mesh.set_editor_property('generate_mesh_distance_field', False)
    if root.endswith('/StretchedHides'):
        # Roof snow must sample the scalloped pelts. Falling back to the frame's
        # original card fills the cutaways with an overhanging rectangle.
        mesh.set_editor_property('allow_cpu_access', True)
    if root.endswith('/FormalGarden'):
        # Winter lays its snow caps along the benches, stones and clipped tops.
        mesh.set_editor_property('allow_cpu_access', True)
    if root.endswith('/TornHangings') or asset == 'scarlet-panel':
        # Wall clearance reads every fold of the cloth against the stone behind it.
        mesh.set_editor_property('allow_cpu_access', True)
    for level in range(mesh.get_num_lods()):
        settings = editor.get_lod_build_settings(mesh, level)
        settings.distance_field_resolution_scale = 0.0
        settings.use_full_precision_u_vs = False
        editor.set_lod_build_settings(mesh, level, settings)
    screens = json.loads((source/(asset+'.provenance.json')).read_bytes())['lod']['screen_sizes']
    names = [asset] + [asset+'-lod'+str(i) for i in range(1, len(screens))]
    expected = [json.loads((source/(n+'.provenance.json')).read_bytes())['geometry']['triangles'] for n in names]
    counts = [mesh.get_num_triangles(i) for i in range(mesh.get_num_lods())]
    if counts != expected or any(mesh.get_num_sections(i) != 1 for i in range(len(names))):
        raise RuntimeError(f'{asset} changed topology or sections: {counts}')
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False):
        raise RuntimeError('Cannot save '+asset)
    print('RIGID_IMPORT', asset, counts)
    return mesh


def build(folder, shader, assets, **hooks):
    require_no_play_session('Importing ' + folder)
    trees.build_specs()
    root = '/Game/Mattekar/Rendition/WorldArt/' + folder
    source = trees.SOURCE.with_name(folder)
    finish = material(root, source / shader, **hooks)
    for asset in dict.fromkeys(assets.values()):
        install(asset, finish, root, source)
