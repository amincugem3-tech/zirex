"""Light and photograph the animated, nine-part Zerix bearing assembly with Blender 4.3.

Launch Blender in the background with --python-exit-code 1 --python studio.py
-- Zerix-fit-motion.glb NEW_DIRECTORY [--draft]. All objects use metres.
"""
import argparse
import math
from pathlib import Path
import sys

import bmesh
import bpy
from mathutils import Vector


def finish(name, rgb, metal, rough, emission=0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    m.diffuse_color = (*rgb, 1)
    b.inputs["Base Color"].default_value = (*rgb, 1)
    b.inputs["Metallic"].default_value = metal
    b.inputs["Roughness"].default_value = rough
    if emission:
        b.inputs["Emission Color"].default_value = (*rgb, 1)
        b.inputs["Emission Strength"].default_value = emission
    return m


def aim(obj, point):
    obj.rotation_euler = (Vector(point) - obj.location).to_track_quat("-Z", "Y").to_euler()


def softbox(name, xyz, wh, watts, tint):
    lamp = bpy.data.lights.new(name, "AREA")
    lamp.shape = "RECTANGLE"
    lamp.size, lamp.size_y = wh
    lamp.energy, lamp.color = watts, tint
    ob = bpy.data.objects.new(name, lamp)
    bpy.context.scene.collection.objects.link(ob)
    ob.location = xyz
    aim(ob, (0, 0, .03))


def round_edges(ob, width):
    bevel = ob.modifiers.new("Edge highlights for presentation", "BEVEL")
    bevel.width = width
    bevel.segments = 4
    bevel.limit_method = "ANGLE"
    bevel.angle_limit = .57
    bevel.harden_normals = True
    ob.modifiers.new("Surface normals", "WEIGHTED_NORMAL").keep_sharp = True


def stage():
    slate = finish("Slate", (.009, .017, .033), .1, .52)
    enamel = finish("Midnight enamel", (.017, .035, .063), .46, .32)
    blue = finish("Cyan index", (.015, .62, .78), .03, .27, 1.65)
    copper = finish("Copper index", (.99, .27, .036), .68, .21, .5)
    bpy.ops.mesh.primitive_plane_add(size=2, location=(0, 0, -.052))
    plane = bpy.context.object
    plane.name = "Backdrop"
    plane.data.materials.append(slate)
    bpy.ops.mesh.primitive_cylinder_add(vertices=192, radius=.077, depth=.01,
                                      location=(0, 0, -.047))
    platform = bpy.context.object
    platform.name = "Display platform"
    platform.data.materials.append(enamel)
    round_edges(platform, .0015)
    for radius, tube, paint in ((.064, .00028, blue), (.066, .00010, blue), (.042, .00018, copper)):
        bpy.ops.mesh.primitive_torus_add(major_segments=192, minor_segments=8,
            major_radius=radius, minor_radius=tube, location=(0, 0, -.042))
        ring = bpy.context.object
        ring.name = "Reference circle"
        ring.data.materials.append(paint)
    softbox("Key", (-.083, -.148, .206), (.152, .084), .32, (1., .94, .87))
    softbox("Vertical strip", (.145, -.045, .092), (.03, .17), .26, (.55, .81, 1.))
    softbox("Edge", (-.086, .14, .128), (.19, .035), .24, (.47, .78, 1.))
    softbox("Lower fill", (.09, -.12, -.026), (.13, .022), .064, (1., .86, .65))
    softbox("Fill", (.014, -.165, .018), (.11, .047), .12, (.75, .88, 1.))
    softbox("Warm accent", (.024, .142, .16), (.06, .10), .16, (1., .55, .23))


def shoot(scene, parts):
    paints = {
        "Output shaft": finish("Ground steel", (.57, .63, .73), .86, .215),
        "Bearing housing": finish("Petrol anodized aluminium", (.026, .198, .248), .68, .325),
        "Bronze thrust washer": finish("Copper alloy", (.96, .35, .065), .76, .23)}
    steel = finish("Fasteners", (.24, .32, .44), .82, .23)
    for ob in parts:
        # Keep imported animation. Only weld duplicate triangle seams and
        # soften the shading in this display copy, never in the CAD files.
        mesh = ob.data
        bm = bmesh.new()
        bm.from_mesh(mesh)
        bmesh.ops.remove_doubles(bm, verts=list(bm.verts), dist=1.e-8)
        bm.normal_update()
        for f in bm.faces:
            f.smooth = True
        for edge in bm.edges:
            edge.smooth = edge.is_manifold and edge.calc_face_angle() < .57
        bm.to_mesh(mesh)
        bm.free()
        mesh.update()
        mesh.materials.clear()
        mesh.materials.append(paints.get(ob.name, steel))
        round_edges(ob, .00025 if ob.name in paints else .00015)
    stage()
    cam = bpy.data.objects.new("Zerix review", bpy.data.cameras.new("Product camera"))
    scene.collection.objects.link(cam)
    cam.data.type = "ORTHO"
    cam.data.clip_start = .001
    scene.camera = cam
    for frame, angle, height, size in [(0, -68, .012, .147), (60, -43, .031, .202), (120, -68, .012, .147)]:
        a = math.radians(angle)
        cam.location = (.32*math.cos(a), .32*math.sin(a), height + .112)
        aim(cam, (0, 0, height))
        cam.data.ortho_scale = size
        cam.keyframe_insert(data_path="location", frame=frame)
        cam.keyframe_insert(data_path="rotation_euler", frame=frame)
        cam.data.keyframe_insert(data_path="ortho_scale", frame=frame)
    for frame, name in [(0, "Assembled"), (60, "Separated"), (120, "Loop")]:
        scene.timeline_markers.new(name, frame=frame)
    scene.frame_start, scene.frame_end = 0, 119
    scene.frame_set(60)
    bpy.ops.object.select_all(action="DESELECT")
    for area in bpy.context.screen.areas:
        if area.type == "VIEW_3D":
            space = area.spaces.active
            space.region_3d.view_distance = .24
            space.region_3d.view_location = (0, 0, .02)
            space.region_3d.view_perspective = "CAMERA"
            space.clip_start = .001
            space.shading.color_type = "MATERIAL"
            space.overlay.show_overlays = False


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--draft", action="store_true")
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    if not bpy.app.background or not args.source.is_file() or args.out.exists():
        parser.error("Use a separate background job, an animated input and a new output directory.")
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.unit_settings.system = "METRIC"
    s.unit_settings.length_unit = "MILLIMETERS"
    s.render.fps = 24
    bpy.ops.import_scene.gltf(filepath=str(args.source.resolve()))
    parts = [ob for ob in s.objects if ob.type == "MESH"]
    shaft = s.objects.get("Output shaft")
    if len(parts) != 9 or not shaft:
        raise ValueError("Expected the nine-part bearing demo.")
    s.frame_set(0)
    z = shaft.location.z
    s.frame_set(60)
    if abs(shaft.location.z - z - .072) > 1.e-6:
        raise ValueError("Expected the 72 mm shaft lift in the motion GLB.")
    shoot(s, parts)
    s.render.engine = "CYCLES"
    s.render.resolution_x, s.render.resolution_y = 1000, 1200
    s.render.resolution_percentage = 44 if args.draft else 100
    s.cycles.samples = 16 if args.draft else 92
    s.cycles.max_bounces = 4
    s.cycles.use_denoising = False
    s.cycles.sample_clamp_indirect = 1.5
    s.cycles.sample_clamp_direct = 5
    s.view_settings.view_transform = "AgX"
    s.view_settings.look = "AgX - Medium High Contrast"
    s.world = bpy.data.worlds.new("Blue studio")
    s.world.color = (.10, .145, .23)
    # Basic edge-preserving filter for portable CPU builds.
    s.use_nodes = True
    nodes = s.node_tree.nodes
    nodes.clear()
    src = nodes.new("CompositorNodeRLayers")
    src.location = (-300, 0)
    blur = nodes.new("CompositorNodeBilateralblur")
    blur.iterations = 2
    blur.sigma_color = .16
    blur.sigma_space = 2
    dest = nodes.new("CompositorNodeComposite")
    dest.location = (260, 0)
    for inp in blur.inputs[:2]:
        s.node_tree.links.new(src.outputs["Image"], inp)
    s.node_tree.links.new(blur.outputs["Image"], dest.inputs["Image"])
    args.out.mkdir(parents=True)
    s.render.image_settings.file_format = "PNG"
    s.render.filepath = "//frames/fit-"
    bpy.ops.wm.save_as_mainfile(filepath=str(args.out.resolve()/"Zerix-fit.blend"), compress=True)
    s.render.filepath = str(args.out.resolve()/"Zerix-fit.png")
    bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    main()
