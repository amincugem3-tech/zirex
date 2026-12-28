"""Build an editable, animated Blender 4.3 product shot from a Zerix SCARA GLB.

blender --background --factory-startup --disable-autoexec --python-exit-code 1 \
  --python blender_studio.py -- robot.glb arm.blend [still.png]
"""
import argparse
import json
import math
from pathlib import Path
import shutil
import struct
import sys
import tempfile

import bpy
from mathutils import Vector


def check_clip(path):
    if path.suffix.lower() != '.glb' or not 28 < path.stat().st_size <= 16 * 1024**2:
        raise ValueError("Choose a Zerix SCARA animation as a GLB up to 16 MiB.")
    with path.open('rb') as stream:
        magic, version, length, count, kind = struct.unpack('<4sIII4s', stream.read(20))
        if (magic, version, length, kind) != (b'glTF', 2, path.stat().st_size, b'JSON') or count > length - 28:
            raise ValueError("Expected a complete binary glTF scene.")
        doc = json.loads(stream.read(count))
        size, chunk = struct.unpack('<I4s', stream.read(8))
        if chunk != b'BIN\0' or size + stream.tell() != length:
            raise ValueError("Expected embedded component data.")
    if (doc['asset']['generator'] != 'Zerix' or len(doc['buffers']) != 1
            or 'uri' in doc['buffers'][0] or doc.get('images') or doc.get('extensionsUsed')
            or len(doc['meshes']) != 16 or len(doc['nodes']) != 20
            or doc['meshes'][13]['name'] != 'Rotary wrist' or len(doc['animations']) != 1):
        raise ValueError("Choose the unmodified four-axis SCARA model exported from Zerix.")
    tracks = doc['animations'][0]['samplers']
    if len(tracks) != 4 or any(doc['accessors'][t['input']]['max'] != [4] for t in tracks):
        raise ValueError("This studio is for the four-second SCARA lab clip.")


def add_collection(scene, name, objects=()):
    group = bpy.data.collections.new(name)
    scene.collection.children.link(group)
    for obj in objects:
        for old in list(obj.users_collection):
            old.objects.unlink(obj)
        group.objects.link(obj)
    return group


def add_object(group, data, location, look_at=None):
    obj = bpy.data.objects.new(data.name, data)
    group.objects.link(obj)
    obj.location = location
    if look_at is not None:
        obj.rotation_euler = (look_at - obj.location).to_track_quat('-Z', 'Y').to_euler()
    return obj


def path_guide(scene, positions):
    group = add_collection(scene, '04   Wrist path  |  24 Hz')
    group.hide_render = group.hide_viewport = True
    curve = bpy.data.curves.new('Wrist datum  |  0 to 4 s', 'CURVE')
    curve.dimensions = '3D'
    curve.bevel_depth = .00055
    curve.bevel_resolution = 3
    spline = curve.splines.new('POLY')
    spline.points.add(len(positions)-1)
    for point, position in zip(spline.points, positions):
        point.co = (*position, 1)
    mat = bpy.data.materials.new('Amber guide')
    mat.diffuse_color = (1, .34, .04, 1)
    curve.materials.append(mat)
    add_object(group, curve, (0, 0, 0))


def lighting(scene, center):
    world = bpy.data.worlds.new('Cool ambient')
    world.use_nodes = True
    sky = world.node_tree.nodes['Background']
    sky.inputs['Color'].default_value = (.78, .87, 1, 1)
    sky.inputs['Strength'].default_value = .38
    scene.world = world
    rig = add_collection(scene, '03   Softboxes')
    for name, pos, size, power, color in [
        ('01  Broad key', (-.38, -.46, .71), (.50, .34), 5.2, (1, .93, .86)),
        ('02  Edge strip', (-.13, .39, .32), (.49, .08), 3.9, (.79, .91, 1)),
        ('03  Tall fill', (.47, -.16, .26), (.19, .45), 2.4, (.85, .92, 1)),
        ('04  Front bounce', (-.08, -.5, .04), (.44, .20), .68, (1, .97, .91)),
    ]:
        light = bpy.data.lights.new(name, 'AREA')
        light.shape = 'RECTANGLE'
        light.size, light.size_y = size
        light.energy = power
        light.color = color
        add_object(rig, light, center + Vector(pos), center)


def render_settings(scene):
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = 32
    scene.cycles.max_bounces = 4
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = .022
    scene.render.resolution_x, scene.render.resolution_y = 1200, 800
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'PNG'
    scene.render.image_settings.color_mode = 'RGB'
    scene.render.filepath = '//frames/robot-'
    scene.render.use_overwrite = False
    scene.view_settings.view_transform = 'AgX'
    scene.view_settings.exposure = -.62
    # Match the assembly renderer's denoising fallback on Linux Blender builds
    # that omit Open Image Denoise. Filter only across similar materials/normals.
    try:
        import _cycles
        scene.cycles.use_denoising = bool(getattr(_cycles, 'with_openimagedenoise', False))
    except ImportError:
        scene.cycles.use_denoising = False
    if not scene.cycles.use_denoising:
        layer = scene.view_layers[0]
        layer.use_pass_normal = layer.use_pass_diffuse_color = True
        scene.use_nodes = True
        tree = scene.node_tree
        tree.nodes.clear()
        source = tree.nodes.new('CompositorNodeRLayers')
        source.location = (-600, 0)
        guide = tree.nodes.new('CompositorNodeMixRGB')
        guide.location = (-350, -120)
        guide.inputs[0].default_value = .38
        tree.links.new(source.outputs['Normal'], guide.inputs[1])
        tree.links.new(source.outputs['DiffCol'], guide.inputs[2])
        denoise = tree.nodes.new('CompositorNodeBilateralblur')
        denoise.location = (-75, 0)
        denoise.sigma_color = .05
        denoise.sigma_space = 1.65
        tree.links.new(source.outputs['Image'], denoise.inputs[0])
        tree.links.new(guide.outputs[0], denoise.inputs[1])
        composite = tree.nodes.new('CompositorNodeComposite')
        composite.location = (170, 0)
        tree.links.new(denoise.outputs[0], composite.inputs[0])


def setup(path):
    check_clip(path)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.name = 'Zerix   /   SCARA'
    scene.unit_settings.system = 'METRIC'
    scene.unit_settings.scale_length = 1
    scene.unit_settings.length_unit = 'MILLIMETERS'
    scene.render.fps, scene.render.fps_base = 24, 1
    # 96 frames give an exact four-second loop. The closing key at 96 remains editable.
    scene.frame_start, scene.frame_end = 0, 95
    if 'FINISHED' not in bpy.ops.import_scene.gltf(filepath=str(path), merge_vertices=False):
        raise ValueError("Blender could not import the animation.")
    parts = {int(o['zirex_index']): o for o in scene.objects if o.type == 'MESH'}
    if set(parts) != set(range(16)):
        raise ValueError("The SCARA component IDs are incomplete.")
    add_collection(scene, '01   SCARA  |  16 parts', list(scene.objects))
    for group in list(bpy.data.collections):
        if not group.objects and not group.children:
            bpy.data.collections.remove(group)
    # A shading-only bevel catches highlights without changing the triangle mesh.
    for obj in parts.values():
        tree = obj.active_material.node_tree
        shader = next(n for n in tree.nodes if n.type == 'BSDF_PRINCIPLED')
        bevel = tree.nodes.new('ShaderNodeBevel')
        bevel.location = (-410, -220)
        bevel.inputs['Radius'].default_value = .00037
        bevel.samples = 3
        tree.links.new(bevel.outputs['Normal'], shader.inputs['Normal'])

    # Project all frame bounds once. A fixed camera avoids zooming as the arm moves.
    eye = Vector((.45, -1, .47)).normalized()
    rotation = (-eye).to_track_quat('-Z', 'Y').to_matrix()
    inverse = rotation.transposed()
    projected, trail = [], []
    for frame in range(97):
        scene.frame_set(frame)
        graph = bpy.context.evaluated_depsgraph_get()
        for idx, obj in parts.items():
            transform = obj.evaluated_get(graph).matrix_world
            projected.extend(inverse @ (transform @ Vector(v)) for v in obj.bound_box)
            if idx == 13:
                # The GLB origin is centered 5 mm above the CAD wrist datum.
                trail.append(transform @ Vector((0, 0, -.005)))
    low = Vector(min(p[i] for p in projected) for i in range(3))
    high = Vector(max(p[i] for p in projected) for i in range(3))
    center = rotation @ ((high+low)*.5)
    span = max(high.x-low.x, (high.y-low.y)*1.5)
    if not .1 < span < 1 or not all(math.isfinite(x) for x in center):
        raise ValueError("Unexpected SCARA scene dimensions.")
    path_guide(scene, trail)
    scene.frame_set(48)
    stage = add_collection(scene, '02   Camera and floor')
    camera = bpy.data.cameras.new('SCARA   /   Full cycle')
    camera.type = 'ORTHO'
    camera.ortho_scale = span*1.1
    camera.clip_start, camera.clip_end = .001, 12
    scene.camera = add_object(stage, camera, center+eye, center)
    plane = bpy.data.meshes.new('Slate backdrop')
    plane.from_pydata([(-4,-4,0),(4,-4,0),(4,4,0),(-4,4,0)], [], [(0,1,2,3)])
    floor = add_object(stage, plane, (0,0,-.00001))
    mat = bpy.data.materials.new('Satin slate')
    mat.use_nodes = True
    mat.diffuse_color = (.145, .195, .26, 1)
    shader = mat.node_tree.nodes['Principled BSDF']
    shader.inputs['Base Color'].default_value = mat.diffuse_color
    shader.inputs['Roughness'].default_value = .55
    floor.data.materials.append(mat)
    lighting(scene, center)
    render_settings(scene)
    bpy.ops.object.select_all(action='DESELECT')
    bpy.context.view_layer.objects.active = parts[13]
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == 'VIEW_3D':
                space = area.spaces.active
                space.clip_start, space.clip_end = .001, 12
                space.region_3d.view_distance = .45
                space.region_3d.view_location = center
                space.region_3d.view_perspective = 'CAMERA'
                space.overlay.show_overlays = False
                space.shading.color_type = 'MATERIAL'
    return scene


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('project', type=Path)
    parser.add_argument('preview', type=Path, nargs='?')
    args = parser.parse_args(sys.argv[sys.argv.index('--')+1:])
    for dest, suffix in [(args.project, '.blend'), (args.preview, '.png')]:
        if dest and (dest.suffix.lower() != suffix or dest.exists() or dest.is_symlink() or not dest.parent.is_dir()):
            raise ValueError(f"Choose a new {suffix} file in an existing folder.")
    scene = setup(args.source.resolve(strict=True))
    with tempfile.TemporaryDirectory(prefix='.zerix-', dir=args.project.absolute().parent) as tmp:
        project = Path(tmp)/'model.blend'
        outputs = [(project, args.project)]
        if 'FINISHED' not in bpy.ops.wm.save_as_mainfile(filepath=str(project), compress=True, copy=True):
            raise RuntimeError("Blender failed to save the project.")
        if args.preview:
            still = Path(tmp)/'still.png'
            scene.render.filepath = str(still)
            if 'FINISHED' not in bpy.ops.render.render(write_still=True):
                raise RuntimeError("Blender failed to render.")
            outputs.append((still, args.preview))
        # Open each destination exclusively even if it appeared during rendering.
        for src, dst in outputs:
            with src.open('rb') as data, dst.open('xb') as file:
                shutil.copyfileobj(data, file)
    print('ZERIX_SCARA_OK', args.project, args.preview or '', flush=True)


if __name__ == '__main__':
    main()
