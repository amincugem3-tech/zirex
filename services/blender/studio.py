"""One-shot Zirex product visualization worker. Run inside a fresh Blender process."""

import argparse
import math
import os
from pathlib import Path
import re
import struct
import sys
import tempfile

import bpy
from mathutils import Vector


def check_stl(source):
    """The desktop exporter writes binary little-endian STL in millimeters."""
    with source.open("rb") as stream:
        header = stream.read(84)
        if len(header) != 84:
            raise ValueError("Incomplete STL header")
        count, = struct.unpack_from("<I", header, 80)
        if not (0 < count <= 2_000_000) or source.stat().st_size != 84 + 50 * count:
            raise ValueError("Expected a complete binary STL with 1 to 2,000,000 triangles")
        while chunk := stream.read(50 * 4096):
            for face in struct.iter_unpack("<12fH", chunk):
                if not all(math.isfinite(x) for x in face[:-1]):
                    raise ValueError("Non-finite STL coordinate")


def linear_color(hex_color):
    if not re.fullmatch(r"#[\da-fA-F]{6}", hex_color):
        raise ValueError("Expected a color in #RRGGBB format")
    rgb = [int(hex_color[n:n+2], 16) / 255 for n in (1, 3, 5)]
    return tuple(c / 12.92 if c <= .04045 else ((c + .055) / 1.055)**2.4 for c in rgb)


def material(name, color, metallic, roughness):
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*color, 1)
    mat.use_nodes = True
    shader = mat.node_tree.nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = mat.diffuse_color
    shader.inputs["Metallic"].default_value = metallic
    shader.inputs["Roughness"].default_value = roughness
    return mat


def import_part(source, color):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1.0
    scene.unit_settings.length_unit = "MILLIMETERS"
    # Blender coordinates remain meters, matching the glTF linear unit.
    status = bpy.ops.wm.stl_import(filepath=str(source), global_scale=.001,
                                  use_scene_unit=False, use_mesh_validate=True,
                                  forward_axis='Y', up_axis='Z')
    obj = bpy.context.active_object
    if "FINISHED" not in status or not obj or obj.type != "MESH" or not obj.data.polygons:
        raise ValueError("No usable mesh in STL")
    obj.name = "Zirex Part"
    obj.data.name = "Zirex triangulated surface"
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    bpy.ops.object.shade_smooth_by_angle(angle=math.radians(35))
    obj.data.materials.append(material("Anodized finish", color, .57, .29))
    return obj


def aim(obj, center):
    obj.rotation_euler = (center - obj.location).to_track_quat("-Z", "Y").to_euler()


def softbox(name, center, span, offset, energy, size, tint):
    light = bpy.data.lights.new(name, "AREA")
    light.shape = 'RECTANGLE'
    light.size = span * size[0]
    light.size_y = span * size[1]
    light.energy = span * span * energy
    light.color = tint
    lamp = bpy.data.objects.new(name, light)
    bpy.context.scene.collection.objects.link(lamp)
    lamp.location = center + Vector(offset) * span
    aim(lamp, center)


def setup_studio(part):
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = 24
    scene.cycles.max_bounces = 4
    # Some Blender distributions omit OpenImageDenoise. Don't require a
    # separate denoiser or GPU to render the saved scene in these builds.
    try:
        import _cycles
        scene.cycles.use_denoising = bool(getattr(_cycles, "with_openimagedenoise", False))
    except ImportError:
        scene.cycles.use_denoising = False
    scene.render.resolution_x = 1200
    scene.render.resolution_y = 900
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'PNG'
    scene.render.image_settings.color_mode = 'RGB'
    scene.render.threads_mode = 'FIXED'
    scene.render.threads = min(8, os.cpu_count() or 1)
    scene.view_settings.view_transform = 'AgX'

    world = bpy.data.worlds.new("Sky fill")
    world.use_nodes = True
    bg = world.node_tree.nodes.get('Background')
    bg.inputs['Color'].default_value = (.86, .91, 1.0, 1)
    bg.inputs['Strength'].default_value = .38
    scene.world = world
    corners = [part.matrix_world @ Vector(v) for v in part.bound_box]
    center = sum(corners, Vector()) / len(corners)
    span = max(part.dimensions)
    if span <= 0 or not math.isfinite(span):
        raise ValueError("Invalid STL bounds")

    # Bevel affects only ray-traced shading. The mesh remains unchanged.
    tree = part.active_material.node_tree
    bevel = tree.nodes.new("ShaderNodeBevel")
    bevel.location = (-500, 60)
    bevel.inputs["Radius"].default_value = min(span * .004, min(part.dimensions) * .1)
    tree.links.new(bevel.outputs["Normal"], tree.nodes["Principled BSDF"].inputs["Normal"])

    bpy.ops.mesh.primitive_plane_add(size=span * 20,
                                    location=(center.x, center.y, min(v.z for v in corners)))
    floor = bpy.context.object
    floor.name = "Studio ground"
    floor.data.materials.append(material("Cool porcelain", (.42, .47, .55), 0, .66))

    camera_data = bpy.data.cameras.new("Product orthographic")
    camera_data.type = 'ORTHO'
    camera = bpy.data.objects.new("Zirex camera", camera_data)
    scene.collection.objects.link(camera)
    camera.location = center + Vector((1.7, -2.7, 2.3)) * span
    aim(camera, center)
    # Fit the projected bounding box even for tall or highly elongated parts.
    rotation = camera.rotation_euler.to_matrix().transposed()
    projected = [rotation @ (v - center) for v in corners]
    half_width = max(abs(v.x) for v in projected)
    half_height = max(abs(v.y) for v in projected)
    camera_data.ortho_scale = 2.52 * max(half_width, half_height * 4 / 3)
    camera_data.clip_start = max(.00001, span * .01)
    camera_data.clip_end = span * 30
    scene.camera = camera

    softbox("Key", center, span, (-1.6, -1.6, 2.8), 85, (2.4, 1.7), (1, .95, .88))
    softbox("Rim", center, span, (-.7, 1.6, 1.4), 54, (1.7, .33), (.82, .9, 1))
    softbox("Fill", center, span, (2, -.25, 1.3), 34, (.6, 1.6), (.76, .86, 1))
    bpy.ops.object.select_all(action="DESELECT")
    part.select_set(True)
    bpy.context.view_layer.objects.active = part
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == "VIEW_3D":
                space = area.spaces.active
                space.clip_start, space.clip_end = camera_data.clip_start, camera_data.clip_end
                space.region_3d.view_distance = span * 2
                space.region_3d.view_location = center
                space.region_3d.view_perspective = "CAMERA"
                space.overlay.show_overlays = False
                space.shading.color_type = "MATERIAL"


def write_asset(part, output):
    suffix = output.suffix.lower()
    with tempfile.TemporaryDirectory(prefix=".zirex-", dir=output.parent) as temp:
        asset = Path(temp) / ("product" + suffix)
        if suffix == ".glb":
            result = bpy.ops.export_scene.gltf(
                filepath=str(asset), export_format="GLB", use_selection=True,
                export_animations=False, export_cameras=False, export_lights=False)
        else:
            setup_studio(part)
            if suffix == ".blend":
                result = bpy.ops.wm.save_as_mainfile(filepath=str(asset), check_existing=False,
                                                     relative_remap=False, copy=True)
            else:
                bpy.context.scene.render.filepath = str(asset)
                result = bpy.ops.render.render(write_still=True)
        if "FINISHED" not in result or not asset.is_file() or asset.stat().st_size == 0:
            raise RuntimeError("Blender did not produce the requested output")
        os.replace(asset, output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--color", default="#4274AA")
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    if args.output.suffix.lower() not in {".glb", ".blend", ".png"}:
        raise ValueError("Output must be a .glb, .blend or .png file")
    if args.input.resolve() == args.output.resolve():
        raise ValueError("Input and output must be different files")
    if not args.output.parent.is_dir():
        raise ValueError("Destination directory does not exist")
    color = linear_color(args.color)
    check_stl(args.input)
    part = import_part(args.input, color)
    write_asset(part, args.output)
    print("ZIREX_OK", args.output.suffix.lower(), args.output.stat().st_size, flush=True)


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print("ZIREX_ERROR", error, file=sys.stderr, flush=True)
        raise
