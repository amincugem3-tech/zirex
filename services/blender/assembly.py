"""One-shot Zerix assembly visualization worker, run in a fresh Blender instance."""
import argparse
import json
import math
import os
from pathlib import Path
import runpy
import struct
import sys
import tempfile

import bpy
from mathutils import Vector

# Use the exact same area-light rig helpers as the single-part renderer.
studio = runpy.run_path(str(Path(__file__).with_name("studio.py")))


def check_source(path):
    """Only self-contained, untextured Zerix scene transfers are expected."""
    size = path.stat().st_size
    if not 28 < size <= 192 * 1024**2:
        raise ValueError("Invalid assembly size")
    with path.open("rb") as stream:
        magic, version, length, count, kind = struct.unpack("<4sIII4s", stream.read(20))
        if (magic, version, length, kind) != (b"glTF", 2, size, b"JSON") or count > 16 * 1024**2:
            raise ValueError("Expected a Zerix binary glTF scene")
        spec = json.loads(stream.read(count))
        binary, chunk = struct.unpack("<I4s", stream.read(8))
        if chunk != b"BIN\0" or binary + stream.tell() != size:
            raise ValueError("Truncated assembly")
    n = len(spec["nodes"])
    if (spec["asset"]["generator"] not in ("Zerix", "Zirex") or len(spec["buffers"]) != 1
            or "uri" in spec["buffers"][0] or spec.get("images") or spec.get("extensionsUsed")
            or not 1 <= n <= 1024 or len(spec["meshes"]) != n or len(spec["materials"]) != n):
        raise ValueError("Expected embedded Zerix component meshes and materials")
    return n


def import_models(path):
    count = check_source(path)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1
    scene.unit_settings.length_unit = "MILLIMETERS"
    result = bpy.ops.import_scene.gltf(filepath=str(path), merge_vertices=False)
    parts = [o for o in scene.objects if o.type == 'MESH']
    if ("FINISHED" not in result or len(parts) != count
            or any(not o.data.polygons or not o.active_material for o in parts)):
        raise ValueError("Blender could not import all components")
    bpy.context.view_layer.update()
    return parts


VIEWS = {"iso": (1.7, -2.7, 2.26), "front": (0, -3, 0), "back": (0, 3, 0),
         "left": (-3, 0, 0), "right": (3, 0, 0), "top": (0, 0, 3), "bottom": (0, 0, -3)}


def setup(parts, samples, view="iso", width=1200, height=900, transparent=False):
    corners = [o.matrix_world @ Vector(v) for o in parts for v in o.bound_box]
    low = Vector(min(v[i] for v in corners) for i in range(3))
    high = Vector(max(v[i] for v in corners) for i in range(3))
    center = (low + high) / 2
    span = max(high - low)
    if not math.isfinite(span) or span <= 0:
        raise ValueError("Invalid assembly bounds")
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = samples
    scene.cycles.max_bounces = 3
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = .022
    try:
        import _cycles
        scene.cycles.use_denoising = bool(getattr(_cycles, "with_openimagedenoise", False))
    except ImportError:
        scene.cycles.use_denoising = False
    # Blender 4 Linux builds without OIDN can still filter sampling noise
    # using the normal and albedo passes to avoid washing across sharp edges.
    if not transparent and not scene.cycles.use_denoising and bpy.app.version < (5, 0, 0):
        layer = scene.view_layers[0]
        layer.use_pass_normal = True
        layer.use_pass_diffuse_color = True
        scene.use_nodes = True
        graph = scene.node_tree
        graph.nodes.clear()
        source = graph.nodes.new('CompositorNodeRLayers')
        source.location = (-560, 0)
        guide = graph.nodes.new('CompositorNodeMixRGB')
        guide.location = (-300, -100)
        guide.inputs[0].default_value = .38
        graph.links.new(source.outputs["Normal"], guide.inputs[1])
        graph.links.new(source.outputs["DiffCol"], guide.inputs[2])
        reduction = graph.nodes.new("CompositorNodeBilateralblur")
        reduction.location = (-40, 0)
        reduction.sigma_color = .05
        reduction.sigma_space = 1.45
        graph.links.new(source.outputs["Image"], reduction.inputs[0])
        graph.links.new(guide.outputs[0], reduction.inputs[1])
        composite = graph.nodes.new("CompositorNodeComposite")
        composite.location = (210, 0)
        graph.links.new(reduction.outputs[0], composite.inputs[0])
    scene.render.resolution_x = width
    scene.render.resolution_y = height
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.film_transparent = transparent
    scene.render.image_settings.color_mode = "RGBA" if transparent else "RGB"
    scene.render.threads_mode = "FIXED"
    scene.render.threads = min(8, os.cpu_count() or 1)
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.exposure = -.65
    world = bpy.data.worlds.new("Assembly studio sky")
    world.use_nodes = True
    background = world.node_tree.nodes.get("Background")
    background.inputs["Color"].default_value = (.78, .86, 1, 1)
    background.inputs["Strength"].default_value = .38
    scene.world = world
    if not transparent and view != "bottom":
        bpy.ops.mesh.primitive_plane_add(size=span*30, location=(center.x, center.y, low.z))
        floor = bpy.context.object
        floor.name = "Studio ground"
        floor.data.materials.append(studio["material"]("Slate", (.16, .21, .29), .05, .61))
    for part in parts:
        # Keep imported geometry and sRGB-derived base colours intact. A small
        # shading bevel reflects the area lights across machined edges.
        for mat in part.data.materials:
            if not mat or not mat.use_nodes:
                continue
            tree = mat.node_tree
            shader = next((n for n in tree.nodes if n.type == 'BSDF_PRINCIPLED'), None)
            if not shader:
                continue
            bevel = tree.nodes.new("ShaderNodeBevel")
            bevel.location = (-500, 60)
            bevel.inputs["Radius"].default_value = min(span*.002, min(part.dimensions)*.05)
            bevel.samples = 3
            tree.links.new(bevel.outputs["Normal"], shader.inputs["Normal"])

    camera_data = bpy.data.cameras.new("Assembly orthographic")
    camera_data.type = 'ORTHO'
    camera = bpy.data.objects.new("Zerix camera", camera_data)
    scene.collection.objects.link(camera)
    camera.location = center + Vector(VIEWS[view])*span
    # Match the desktop's top/bottom views with +X right. Directly above
    # or below the part, roll would otherwise depend on a degenerate up axis.
    if view in {"top", "bottom"}:
        camera.rotation_euler = (0 if view == "top" else math.pi, 0, 0)
    else:
        studio["aim"](camera, center)
    orientation = camera.rotation_euler.to_matrix()
    inverse = orientation.transposed()
    projected = [inverse @ (v-center) for v in corners]
    left, right = min(v.x for v in projected), max(v.x for v in projected)
    bottom, top = min(v.y for v in projected), max(v.y for v in projected)
    camera.location += orientation @ Vector(((left+right)/2, (bottom+top)/2, 0))
    # AUTO sensor fit uses the larger image dimension for ortho_scale.
    camera_data.ortho_scale = 1.17 * max(width, height) * max((right-left)/width, (top-bottom)/height)
    camera_data.clip_start = max(.00001, span*.01)
    camera_data.clip_end = span*35
    scene.camera = camera
    # Keep one studio arrangement relative to the eye, even looking up
    # at the underside. The original isometric rig stays unchanged.
    reference = (-Vector(VIEWS["iso"])).to_track_quat("-Z", "Y").to_matrix()
    def softbox(name, offset, energy, size, tint):
        if view != "iso":
            offset = orientation @ reference.transposed() @ Vector(offset)
        studio["softbox"](name, center, span, offset, energy, size, tint)

    softbox("Key", (-1.6,-1.7,2.8), 72, (2.1,1.3), (1,.94,.87))
    softbox("Strip", (-.55,1.6,1.4), 52, (1.7,.32), (.83,.91,1))
    softbox("Fill", (2,-.25,1.3), 30, (.65,1.65), (.8,.89,1))
    bpy.ops.object.select_all(action="DESELECT")
    bpy.context.view_layer.objects.active = parts[0]
    for part in parts:
        part.select_set(True)
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == "VIEW_3D":
                space = area.spaces.active
                space.clip_start, space.clip_end = camera_data.clip_start, camera_data.clip_end
                space.region_3d.view_distance = span*2
                space.region_3d.view_location = center
                space.region_3d.view_perspective = "CAMERA"
                space.overlay.show_overlays = False
                space.shading.color_type = "MATERIAL"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--samples", type=int, default=48)
    parser.add_argument("--camera", choices=VIEWS, default="iso")
    parser.add_argument("--width", type=int, default=1200)
    parser.add_argument("--height", type=int, default=900)
    parser.add_argument("--transparent", action="store_true")
    args = parser.parse_args(sys.argv[sys.argv.index("--")+1:])
    src, dst = args.input.absolute(), args.output.absolute()
    suffix = dst.suffix.lower()
    if src.suffix.lower() != '.glb' or suffix not in ('.png', '.blend') or src.resolve() == dst.resolve():
        raise ValueError("Choose a GLB input and a different PNG or blend output")
    if not 1 <= args.samples <= 4096:
        raise ValueError("Use between 1 and 4096 samples")
    if not 320 <= args.width <= 2048 or not 240 <= args.height <= 2048:
        raise ValueError("Choose a resolution from 320x240 to 2048x2048")
    parts = import_models(src)
    setup(parts, args.samples, args.camera, args.width, args.height, args.transparent)
    with tempfile.TemporaryDirectory(prefix=".zirex-", dir=dst.parent) as tmp:
        result = Path(tmp) / ("assembly" + suffix)
        if suffix == '.blend':
            state = bpy.ops.wm.save_as_mainfile(filepath=str(result), check_existing=False,
                                                relative_remap=False, copy=True)
        else:
            bpy.context.scene.render.filepath = str(result)
            state = bpy.ops.render.render(write_still=True)
        if "FINISHED" not in state or not result.is_file() or result.stat().st_size < 200:
            raise RuntimeError("Blender did not finish writing the assembly")
        os.replace(result, dst)
    print("ZIREX_OK", suffix, len(parts), dst.stat().st_size, flush=True)


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print("ZIREX_ERROR", error, file=sys.stderr, flush=True)
        raise
