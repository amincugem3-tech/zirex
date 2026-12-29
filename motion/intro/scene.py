"""Build the editable Zerix ident and render it with Blender 4.3 / Cycles."""
import argparse
from math import cos, sin, pi, radians
from pathlib import Path
import sys
import struct

import bpy
import bmesh
from mathutils import Vector

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("out", type=Path)
parser.add_argument("--width", type=int, default=1280)
parser.add_argument("--samples", type=int, default=6)
parser.add_argument("--frames", type=int, nargs="+")
parser.add_argument("--save", action="store_true")
parser.add_argument("--blur", action="store_true")
parser.add_argument("--geometry", action="store_true", help="Export evaluated geometry for the CPU ident renderer")
args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
out = args.out.resolve()
out.mkdir(parents=True, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.name = "ZERIX  /  Assembly"
scene.render.engine = "CYCLES"
scene.cycles.samples = args.samples
scene.cycles.use_denoising = bool(getattr(bpy.app.build_options, "openimagedenoise", False))
scene.cycles.max_bounces = 3
scene.cycles.diffuse_bounces = 1
scene.cycles.glossy_bounces = 2
scene.cycles.use_adaptive_sampling = False
scene.cycles.sample_clamp_indirect = 3
scene.render.use_persistent_data = True
scene.render.use_motion_blur = args.blur
scene.render.motion_blur_shutter = .34
scene.render.resolution_percentage = 100
scene.render.resolution_x = args.width
scene.render.resolution_y = args.width*9//16
scene.render.fps = 30
scene.frame_start, scene.frame_end = 1, 84
scene.view_settings.view_transform = "AgX"
scene.view_settings.look = "AgX - Medium High Contrast"
scene.view_settings.exposure = 0
scene.render.image_settings.file_format = "PNG"
scene.render.image_settings.color_mode = "RGB"
scene.render.image_settings.compression = 12
scene.world = bpy.data.worlds.new("Midnight studio")
scene.world.color = (.025, .04, .065)


def material(name, color, metal, rough, emit=0):
    m = bpy.data.materials.new(name)
    m.diffuse_color = (*color, 1)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    for k, v in [("Base Color", (*color, 1)), ("Metallic", metal), ("Roughness", rough),
                 ("Emission Color", (*color, 1)), ("Emission Strength", emit)]:
        b.inputs[k].default_value = v
    return m


amber = material("01 / Saffron", (1, .40, .025), .59, .25, .23)
blaze = material("02 / Tangerine", (1, .182, .008), .57, .235, .24)
fire = material("03 / Ember", (.96, .081, .004), .52, .23, .21)
teal = material("04 / Ice", (.035, .82, .96), .52, .19, .65)
steel = material("Brushed blue steel", (.101, .175, .236), .91, .27)
titanium = material("Bright titanium", (.64, .77, .87), .75, .27, .32)
black = material("Graphite", (.009, .018, .031), .78, .35)
base = material("Night enamel", (.009, .022, .037), .48, .55)
engrave = material("Engraved scale", (.09, .19, .23), .73, .37, .1)
cyan = material("Cool inlay", (.008, .62, .83), .38, .25, 2.4)
lamp = material("Amber inlay", (1, .15, .005), .45, .23, 1.25)


def put(data, name, parent=None):
    ob = bpy.data.objects.new(name, data)
    scene.collection.objects.link(ob)
    ob.parent = parent
    return ob


def mesh(name, verts, faces, mat, bevel=0, parent=None):
    data = bpy.data.meshes.new(name)
    data.from_pydata(verts, [], faces)
    data.materials.append(mat)
    if bevel or name=="Counter":
        bm = bmesh.new()
        bm.from_mesh(data)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
        bm.to_mesh(data)
        bm.free()
    ob = put(data, name, parent)
    if bevel:
        mod = ob.modifiers.new("Machined edge", "BEVEL")
        mod.width, mod.segments = bevel, 4
        mod.harden_normals = True
        mod.limit_method = "ANGLE"
        mod.angle_limit = .36
        ob.modifiers.new("Face normals", "WEIGHTED_NORMAL")
    return ob


def extrude(name, pts, z, height, mat, bevel, parent=None):
    n = len(pts)
    verts = [(x,y,z+h) for h in (0,height) for x,y in pts]
    faces = [list(range(n-1,-1,-1)),list(range(n,2*n))]
    faces += [(i,(i+1)%n,n+(i+1)%n,n+i) for i in range(n)]
    return mesh(name, verts, faces, mat, bevel, parent)


def ring(name, low, high, z, depth, mat, parent, start=0, end=360, bevel=0):
    closed = end-start==360
    n = max(4, int((end-start)*1.3))
    vertices, faces = [], []
    for i in range(n + (not closed)):
        a = radians(start+(end-start)*i/n)
        for r,h in ((low,0),(high,0),(high,depth),(low,depth)):
            vertices.append((r*cos(a),r*sin(a),z+h))
    for i in range(n):
        k = i*4
        j = ((i+1)%n)*4 if closed else k+4
        for u in range(4):
            v = (u+1)%4
            faces.append((k+u,k+v,j+v,j+u))
    if not closed:
        faces.extend([(3,2,1,0),(4*n,4*n+1,4*n+2,4*n+3)])
    return mesh(name,vertices,faces,mat,bevel,parent)


def ticks(parent, radius, count, z):
    verts, faces = [], []
    for i in range(count):
        a = 2*pi*i/count
        w, d = (.009,.090) if i%5==0 else (.004,.038)
        k = len(verts)
        for x,y in [(radius,-w),(radius+d,-w),(radius+d,w),(radius,w)]:
            verts.append((x*cos(a)-y*sin(a), x*sin(a)+y*cos(a), z))
        faces.append((k,k+1,k+2,k+3))
    return mesh("Vernier / "+str(count), verts, faces, engrave, parent=parent)


def area(name, xyz, target, size, height, color, power):
    lamp = bpy.data.lights.new(name,"AREA")
    lamp.energy, lamp.color = power, color
    lamp.shape, lamp.size, lamp.size_y = "RECTANGLE",size,height
    light = put(lamp,name)
    light.location = xyz
    light.rotation_euler = (Vector(target)-light.location).to_track_quat("-Z","Y").to_euler()
    return light


# Original mark, from assets/zerix.svg. The XY plane is the front face.
outlines = [
    [(37,53),(215,53),(191,91),(62,91)],
    [(191,91),(100,165),(49,165),(140,91)],
    [(49,165),(190,165),(215,203),(25,203)],
    [(211,102),(211,153),(176,129)]
]
logo = put(None,"Z / Assembly")
rigs = []
centers = []
for k,(outline,coat) in enumerate(zip(outlines,[amber,blaze,fire,teal])):
    points = [((u-120)/59, (128-v)/59) for u,v in outline]
    x,y = [sum(a)/len(a) for a in zip(*points)]
    centers.append((x,y))
    pts = [(u-x,v-y) for u,v in points]
    rig = put(None,["Crown","Web","Foot","Index"][k],logo)
    rigs.append(rig)
    for name,z,h,m,b in [("Shoe",0,.215,black,.038),("Chamfer",.195,.078,steel,.016),
                         ("Core",.269,.026,cyan if k==3 else lamp,.006),
                         ("Face",.293,.205,coat,.032)]:
        part = extrude(rig.name+" / "+name,pts,z,h,m,b,rig)

# Five custom letter outlines with matching angled terminals.
letters = {
 "Z":[(0,1),(1,1),(1,.81),(.35,.19),(1,.19),(.89,0),(0,0),(0,.19),(.65,.81),(0,.81)],
 "E":[(0,0),(0,1),(1,1),(.89,.81),(.22,.81),(.22,.595),(.84,.595),(.74,.41),(.22,.41),(.22,.19),(1,.19),(.89,0)],
 "R":[(0,0),(0,1),(.81,1),(.96,.865),(.96,.517),(.82,.385),(.71,.385),(1.02,0),(.75,0),(.45,.38),(.225,.38),(.225,0)],
 "I":[(0,0),(0,1),(.225,1),(.225,0)],
 "X":[(0,1),(.27,1),(.51,.667),(.76,1),(1.03,1),(.648,.507),(1.04,0),(.76,0),(.51,.343),(.26,0),(-.02,0),(.37,.507)]
}
word = []
left = -1.61
size = 1.245
for i,(char,points) in enumerate(letters.items()):
    width = max(x for x,y in points)
    pts = [((x-width/2)*size,(y-.5)*size) for x,y in points]
    pivot = put(None,char+" / Lockup")
    pivot.location.x = left+width*size/2
    word.append(pivot)
    ob = extrude(char,pts,-.075,.15,titanium,.014,pivot)
    if char=="R":
        hole = [(.225,.81),(.69,.81),(.739,.766),(.739,.613),(.69,.57),(.225,.57)]
        tool = extrude("Counter",[((x-width/2)*size,(y-.5)*size) for x,y in hole],-.3,.6,black,0,pivot)
        mod=ob.modifiers.new("Counter","BOOLEAN")
        mod.operation,mod.object="DIFFERENCE",tool
        ob.modifiers.move(len(ob.modifiers)-1,0)
        tool.hide_render=True
        tool.hide_set(True)
    left += width*size+.275

# Rotating tooling bed. The engraved scale and inset strips are real meshes.
extrude("Backplate",[(-80,-80),(80,-80),(80,80),(-80,80)],-1.6,.6,base,0)
table = put(None,"Tooling spindle")
ring("Insert",.005,2.24,-.99,.23,black,table,bevel=.035)
ring("Bearing",2.26,2.34,-.99,.19,steel,table,bevel=.016)
ring("Crown",2.365,2.80,-.99,.18,black,table,bevel=.028)
ring("Outside race",2.84,2.92,-.99,.13,steel,table,bevel=.012)
ticks(table,2.45,180,-.807)
for i in range(3):
    ring("Travel",2.65,2.668,-.806,.006,cyan,table,17+i*120,47+i*120)
    ring("Datum",2.72,2.748,-.806,.006,lamp,table,49+i*120,54+i*120)
    ring("Track",2.65,2.668,-.806,.006,steel,table,53+i*120,130+i*120)
for r in (3.15,3.21,4.52,4.62,6.04):
    ring("Lathe pass",r,r+.012,-.999,.004,black,table)
ticks(table,4.32,240,-.994)

area("Key",(-4,3.8,6),(0,0,0),6,2.6,(1,.86,.75),690)
area("Rim",(2,5,2),(0,0,0),7,.54,(.31,.8,1),680)
area("Kicker",(-6.5,-1,1),(-1,0,0),1.2,5,(.22,.58,.96),430)
area("Honey",(4,-4,.4),(0,0,.4),4,.72,(1,.47,.23),340)
strip=area("Softbox",(0,0,6),(0,0,0),1.55,7,(1,1,1),500)
cam = put(bpy.data.cameras.new("Portrait lens"),"Camera")
scene.camera = cam
cam.data.lens = 52
cam.data.clip_end = 300

def fade(t,a,b):
    v=max(0,min(1,(t-a)/(b-a)))
    return v*v*(3-2*v)

def animate(ob, xyz, angles, scale=(1,1,1)):
    ob.location,ob.rotation_euler,ob.scale=xyz,angles,scale
    for attr in ("location","rotation_euler","scale"):
        ob.keyframe_insert(attr,frame=frame)

origins = [ob.location.x for ob in word]
for frame in range(1,85):
    t = frame-1
    pull = 1-(1-min(t/60,1))**2.25
    reveal = fade(t,24,57)
    flat = fade(t,-8,55)
    aim = Vector((.13*(1-flat),0,.12+1.00*(1-flat)))
    angle = radians(54*(1-flat)+3)
    heading = radians(-25*(1-flat))
    distance = 6.65+6.25*pull+6.6*reveal
    v = Vector((sin(heading)*sin(angle),-cos(heading)*sin(angle),cos(angle)))
    xyz=aim+distance*v
    animate(cam,xyz,(-v).to_track_quat("-Z","Y").to_euler())
    animate(logo,(-3.71*reveal,0,0),(0,0,radians(-13*(1-flat))), (1-.11*reveal,)*3)
    for i,rig in enumerate(rigs):
        delay = [6,3,0,14][i]
        f = 1-fade(t,delay-9,delay+21)
        x,y = centers[i]
        dx,dy,dz,roll = [(-.62,.46,1.18,-7),(.35,.03,.87,10),(-.62,-.51,.45,-8),(1.47,.05,.72,22)][i]
        animate(rig,(x+dx*f,y+dy*f,dz*f),(radians(-11*f),radians(roll*f),radians(-roll*f)))
    for i,ob in enumerate(word):
        a=fade(t,37+2.6*i,52+2.6*i)
        animate(ob,(origins[i]+3.45*(1-reveal),-.14*(1-a),.34-1.25*(1-a)),(1.32*(1-a),0,0),(1,a*.999+.001,1))
    animate(table,(-3.71*reveal,0,-.8*fade(t,31,54)),(0,0,2.8*pull))
    sx=-7+15*fade(t,20,71)
    animate(strip,(sx,0,6),(0,.10,.26))
scene.frame_set(1)
scene.timeline_markers.new("Machined faces",frame=1)
scene.timeline_markers.new("Triangular index",frame=35)
scene.timeline_markers.new("Logotype",frame=43)
scene.timeline_markers.new("Lockup",frame=66)
def geometry():
    # A single static triangle buffer and the evaluated world transforms on
    # every frame. Blender supplies split normals (including bevel normals).
    import numpy as np
    resolved = bpy.context.evaluated_depsgraph_get()
    obs = [o for o in scene.objects if o.type=="MESH" and not o.hide_render]
    mats = [amber,blaze,fire,teal,steel,titanium,black,base,engrave,cyan,lamp]
    with (out/"scene.bin").open("wb") as file:
        file.write(struct.pack("<II",len(obs),scene.frame_end*2))
        for obj in obs:
            m=obj.evaluated_get(resolved).data
            m.calc_loop_triangles()
            verts=np.empty((len(m.vertices),3),dtype=np.float32)
            vi=np.empty(len(m.loops),dtype=np.int32)
            normals=np.empty((len(m.loops),3),dtype=np.float32)
            faces=np.empty((len(m.loop_triangles),3),dtype=np.int32)
            m.vertices.foreach_get("co",verts.ravel())
            m.loops.foreach_get("vertex_index",vi)
            m.corner_normals.foreach_get("vector",normals.ravel())
            m.loop_triangles.foreach_get("loops",faces.ravel())
            idx=mats.index(obj.data.materials[0])
            group=1 if obj.parent==table else 2 if obj.parent in word else 3 if obj.parent in rigs else 0
            file.write(struct.pack("<IIII",idx,group,len(vi),len(faces)))
            file.write(np.column_stack([verts[vi],normals]).astype("<f4").tobytes())
            file.write(faces.astype("<i4").tobytes())
            print(obj.name,len(faces))
        for sample in range(scene.frame_end*2):
            scene.frame_set(1+sample//2, subframe=.5*(sample%2))
            for item in [cam]+obs:
                file.write(np.array(item.matrix_world,dtype="<f4").tobytes())
    scene.frame_set(1)

if args.geometry:
    geometry()
if args.save:
    bpy.ops.wm.save_as_mainfile(filepath=str(out/"Zerix-intro.blend"),compress=True)
for f in args.frames or ([] if args.geometry else range(1,85)):
    scene.frame_set(f)
    scene.render.filepath=str(out/f"f{f:03d}.png")
    bpy.ops.render.render(write_still=True)
