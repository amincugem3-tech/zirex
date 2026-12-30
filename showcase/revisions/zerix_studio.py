"""Render a Zerix comparison GLB using Blender 4.3.

blender --background --factory-startup --python-exit-code 1 --python zerix_studio.py -- changes.glb output_folder
Run on an empty Blender session. This demonstration uses the bearing plate's size and Z direction.
"""
import math
import sys
from pathlib import Path
import bpy
import bmesh
from mathutils import Vector

if not bpy.app.background:
    raise RuntimeError("Run as a separate background job so no open Blender work is reset.")

source, dest = [Path(p).resolve() for p in sys.argv[sys.argv.index("--") + 1:]]
assert source.is_file() and dest.is_dir()
for filename in ("Zerix-revisions.blend","Zerix-revisions.png"):
    if (dest / filename).exists():
        raise FileExistsError(filename)
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.unit_settings.system = "METRIC"
scene.unit_settings.length_unit = 'MILLIMETERS'
assert 'FINISHED' in bpy.ops.import_scene.gltf(filepath=str(source))
parts = {p.name:p for p in scene.objects if p.type=="MESH"}
assert set(parts)=={"added","removed","common"}
assert all(abs(d-e)<1e-6 for d,e in zip(parts["common"].dimensions,(.118,.082,.016)))

def material(name, color, metallic=.5, rough=.26):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes.get('Principled BSDF')
    m.diffuse_color = (*color,1)
    b.inputs["Base Color"].default_value = (*color,1)
    b.inputs["Metallic"].default_value = metallic
    b.inputs["Roughness"].default_value = rough
    return m

scene.render.fps = 24
scene.frame_start, scene.frame_end = 1,120
scene.render.resolution_x = 1440
scene.render.resolution_y = 960
scene.render.resolution_percentage = 75
scene.render.engine = 'CYCLES'
scene.cycles.samples = 120
scene.cycles.use_denoising = False
scene.cycles.max_bounces = 4
scene.cycles.sample_clamp_indirect=1.0
scene.cycles.sample_clamp_direct=4
scene.render.film_transparent = False
scene.view_settings.view_transform = "AgX"
scene.view_settings.look = "AgX - Medium High Contrast"
scene.world = bpy.data.worlds.new("Blue hour")
scene.world.color = (.095,.12,.17)
styles = {"common": ("Satin titanium",(.35,.47,.61),.77,.27),
          "added": ("Anodized jade",(.008,.66,.43),.48,.21),
          "removed": ("Coral enamel",(.96,.073,.035),.45,.22)}
for name,obj in parts.items():
    assert not obj.data.validate()
    print(name,len(obj.data.polygons),"triangles",tuple(round(d*1000,4) for d in obj.dimensions))
    # Weld the glTF seam vertices before adding a non-destructive edge finish.
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.remove_doubles(bm, verts=list(bm.verts),dist=1e-8)
    bm.normal_update()
    for f in bm.faces: f.smooth = True
    for e in bm.edges: e.smooth = e.is_manifold and e.calc_face_angle()<.6
    bm.to_mesh(obj.data)
    bm.free()
    obj.data.update()
    obj.data.materials.clear()
    obj.data.materials.append(material(*styles[name]))
    obj.color = obj.data.materials[0].diffuse_color
    bev=obj.modifiers.new("Edge highlights (display only)","BEVEL")
    bev.width=.00022 if name=="common" else .00009
    bev.segments=4
    bev.limit_method='ANGLE'
    bev.angle_limit=.6
    bev.harden_normals=True
    wn=obj.modifiers.new("Face normals","WEIGHTED_NORMAL")
    wn.keep_sharp=True
    obj["Zerix region"]=name
    obj["Neutral pose"]=1
    if name!="common":
        base=obj.location.copy()
        for frame,value in [(1,0),(12,0),(52,1),(70,1),(110,0),(121,0)]:
            obj.location = base+Vector((0,0,(.033 if name=="removed" else .024)*value))
            obj.keyframe_insert(data_path="location",frame=frame)
camera_data=bpy.data.cameras.new("Product camera")
cam=bpy.data.objects.new("Inspection",camera_data)
scene.collection.objects.link(cam)
scene.camera=cam
cam.data.type="ORTHO"
cam.data.ortho_scale=.193
cam.data.clip_start=.001
for frame,angle,height in [(1,24,.009),(61,34,.019),(121,24,.009)]:
    theta=math.radians(angle)
    cam.location=(.22*math.sin(theta),-.22*math.cos(theta),.191+height)
    cam.rotation_euler=(Vector((0,0,height))-cam.location).to_track_quat('-Z','Y').to_euler()
    cam.keyframe_insert(data_path="location",frame=frame)
    cam.keyframe_insert(data_path="rotation_euler",frame=frame)
for frame,name in [(1,"Aligned"),(61,"Exploded"),(111,"Aligned")]:
    scene.timeline_markers.new(name, frame=frame)
def panel(name,pos,wh,power,color):
    light=bpy.data.lights.new(name,"AREA")
    light.shape="RECTANGLE"
    light.size,light.size_y=wh
    light.energy=power*.29
    light.color=color
    obj=bpy.data.objects.new(name,light)
    scene.collection.objects.link(obj)
    obj.location=pos
    obj.rotation_euler=(Vector((0,0,.01))-obj.location).to_track_quat('-Z','Y').to_euler()
panel("Key",(-.10,-.09,.22),(.19,.095),.96,(1,.96,.91))
panel("Soft strip",(.18,-.045,.085),(.04,.18),.58,(.66,.86,1))
panel("Rim",(-.096,.15,.13),(.23,.04),1.35,(.67,.88,1))
panel("Front",(-.055,-.15,.04),(.13,.05),.37,(.89,.93,1))
bpy.ops.mesh.primitive_plane_add(size=1, location=(0,0,-.00015))
floor=bpy.context.object
floor.name="Studio floor"
floor.data.materials.append(material("Blue slate",(.008,.014,.025),.08,.64))
# Gentle edge-preserving filter for builds without OpenImageDenoise.
scene.use_nodes = True
nodes = scene.node_tree.nodes
nodes.clear()
layers = nodes.new("CompositorNodeRLayers")
layers.location = (-290,0)
smooth = nodes.new("CompositorNodeBilateralblur")
smooth.iterations = 2
smooth.sigma_color = .16
smooth.sigma_space = 2
output = nodes.new("CompositorNodeComposite")
output.location = (245,0)
scene.node_tree.links.new(layers.outputs["Image"],smooth.inputs["Image"])
scene.node_tree.links.new(layers.outputs["Image"],smooth.inputs[1])
scene.node_tree.links.new(smooth.outputs["Image"],output.inputs["Image"])
scene.frame_set(61)
bpy.ops.object.select_all(action="DESELECT")
for area in bpy.context.screen.areas:
    if area.type=="VIEW_3D":
        space=area.spaces.active
        space.region_3d.view_distance=.24
        space.region_3d.view_location=(0,0,.018)
        space.region_3d.view_perspective="CAMERA"
        space.region_3d.view_camera_zoom=10
        space.clip_start=.001
        space.shading.color_type="MATERIAL"
        space.overlay.show_overlays=False
scene.render.image_settings.file_format="PNG"
scene.render.filepath="//frames/zerix-"
bpy.ops.wm.save_as_mainfile(filepath=str(dest/"Zerix-revisions.blend"),compress=True)
scene.render.filepath=str(dest/"Zerix-revisions.png")
bpy.ops.render.render(write_still=True)
