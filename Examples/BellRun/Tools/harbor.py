"""Run with Blender in background mode. Keep the editable objects in Design/Harbor.blend."""
import sys
import random
from collections import defaultdict
from math import sin, cos, pi, tau
from pathlib import Path

import bpy
import bmesh

sys.path.insert(0, str(Path(__file__).parent))
from funke_kit import ASSETS, PROJECT, gid, meta, write_bytes
from course import HALF_WIDTH, END, BELLS, LIGHTHOUSE, open_edge, lane, deck
from paints import paints

bpy.ops.wm.read_factory_settings(use_empty=True)
random.seed(8)
pick = random.choice
rand = random.uniform
batches = defaultdict(lambda: ([], []))


def part(name, vertices, faces):
    verts, polys = batches[name]
    base = len(verts)
    verts.extend((x, -z, y) for x, y, z in vertices)
    polys.extend(tuple(base + v for v in face) for face in faces)


def block(name, x, y, z, w, h, d, dx=0, dy=0):
    # The far end follows the bend and slope of the pier.
    pts = [(x + a*w/2 - c*dx/2, y + b*h/2 - c*dy/2, z+c*d/2)
           for b in (-1, 1) for a,c in [(-1,-1), (1,-1), (1,1), (-1,1)]]
    part(name, pts, [(0,1,2,3), (7,6,5,4)] +
         [(i,i+4,(i+1)%4+4,(i+1)%4) for i in range(4)])


def lathe(name, p, profile, n=32, depth=1):
    x,y,z = p
    verts = [(x + r*cos(i*tau/n), y+h, z+r*sin(i*tau/n)*depth)
             for h,r in profile for i in range(n)]
    faces = [(j+i,j+i+n,j+(i+1)%n+n,j+(i+1)%n)
             for j in range(0,len(verts)-n,n) for i in range(n)]
    part(name, verts, faces)


def drum(name, p, radius, height, n=24, top=None):
    r = radius if top is None else top
    lathe(name, p, [(0,.001),(0,radius),(height,r),(height,.001)], n)


def oval(name,p,r,h,d,n=9):
    lathe(name,p,[(h*sin(i*pi/6),r*max(.001,cos(i*pi/6))) for i in range(-3,4)],n,d/r)


# Three adjustable local models. The ball's polar axis is tilted to make rolling visible.
for name, lo, hi in [('Ball.Red',-24,-5),('Ball.Cream',-5,5),('Ball.Red',5,24)]:
    lathe(name,(0,0,0),[(.58*sin(i*pi/48),.58*max(.0001,cos(i*pi/48)))
                        for i in range(lo,hi+1)],64)
lathe('Chime.Brass',(0,0,0),[(-.48,.69),(-.54,.8),(-.51,.85),(-.45,.84),
      (-.39,.74),(-.28,.65),(-.1,.56),(.22,.51),(.36,.48),(.47,.4),
      (.54,.28),(.57,.1),(.58,.002)],64)
lathe('Chime.Bronze',(0,0,0),[(-.16,.001),(-.24,.4),(-.48,.69)],48)
drum('Chime.Bronze',(0,-.7,0),.044,.57)
oval('Chime.Brass',(0,-.68,0),.138,.14,.138,24)
drum('Chime.Bronze',(0,.52,0),.115,.38)
for sign in (-1,1):
    x=sign*3.48
    block('Arch.Cedar',x,1.24,0,.4,3.84,.44)
    for h in (.2,2.77):
        block('Arch.Walnut',x,h,0,.55,.37,.57)
    for h in (.45,2.5):
        block('Arch.Cream',x,h,0,.43,.105,.48)
    oval('Arch.Iron',(x,2.78,.29),.105,.105,.05,8)
block('Arch.Cedar',0,2.77,0,7.88,.37,.37)
block('Pivot.Iron',0,2.47,0,.24,.31,.26)
for x in (-.16,.16):
    block('Pivot.Iron',x,2.29,0,.07,.29,.26)

# One shared collision strip, independent from the seams between visible planks.
route = range(-6,END+1)
part('DeckCollision',[(lane(s)+k*HALF_WIDTH, deck(s),-s) for s in route for k in (-1,1)],
     [(i,i+1,i+3,i+2) for i in range(0,2*(len(route)-1),2)])
for s in range(-6,END):
    for start in [s, s+.5]:
        # Interpolate within the same interval as the collision triangles.
        dx,dy = lane(s+1)-lane(s),deck(s+1)-deck(s)
        t = start-s+.25
        block('Pier.'+pick(['Oak','Birch','Honey','Honey']),lane(s)+dx*t,deck(s)+dy*t-.09,
              -start-.25,8,.18,.498,dx*.498,dy*.498)
    for side in (-1,1):
        x=lane(s)+3.84*side
        y=deck(s)
        block('Pier.Walnut',x+dx/2,y+dy/2-.31,-s-.5,.33,.31,1,dx,dy)
        if s%3==1:
            block('Pier.Walnut',x,y/2-1.6,-s,.29,3.2+y,.29)
        if open_edge(s,side):
            continue
        block('Pier.Cedar',x+dx/2,y+dy/2+.56,-s-.5,.22,.21,1,dx,dy)
        if s%3==1:
            block('Pier.Walnut',x,y+.39,-s,.31,.78,.32)
            block('Pier.Cream',x,y+.67,-s,.33,.15,.34)
            block('Pier.Cedar',x,y+.78,-s,.35,.08,.36)
for s in (-6,END):
    block('Pier.Cedar',lane(s),deck(s)+.55,-s,8,.24,.24)
    for dx in [-3.8,0,3.8]:
        block('Pier.Walnut',lane(s)+dx,deck(s)+.37,-s,.34,.74,.34)
for s in (48,107,156):
    # Painted chevrons anticipate each change of direction or height.
    for i in (0,1,2):
        for k in (-1,1):
            x = lane(s+i)
            part('Pier.Cream', [(x+k*a,.012,-s-i+b) for a,b in
                 [(0,-.48),(0,-.2),(1.1,.32),(1.1,.04)]],
                 [(0,1,2,3) if k>0 else (3,2,1,0)])

# Sea, scattered reflections, rocky islands, sails and clouds.
block('Bay.Sea',0,-2.62,-100,720,.2,760)
for _ in range(2700):
    x,z = rand(-88,88),rand(-290,28)
    w=rand(.16,2.3)
    part('Bay.'+pick(['Surf','Teal','Teal','Lagoon']),
         [(x-w,-2.51,z),(x,-2.51,z+.28),(x+w,-2.51,z),(x+.3,-2.51,z-.28)],[(0,1,2,3)])

def island(x,z,r):
    oval('Bay.Stone',(x,-2.55,z),r,r*.49,r*.85)
    oval('Bay.Grass',(x,-2.3,z),r*.85,r*.51,r*.71)
    for j in range(8):
        a=j*tau/8
        k=rand(.14,.37)*r
        oval('Bay.'+pick(['Rock','Stone']),(x+r*.86*cos(a),-2.6,z+r*.74*sin(a)),k,k*1.25,k,6)
    for j in range(4):
        t = rand(.06,.13)*r
        px,pz=x+rand(-.45,.45)*r,z+rand(-.32,.32)*r
        drum('Bay.Walnut',(px,r*.3-2.5,pz),t*.18,t*2,7)
        drum('Bay.Pine',(px,r*.3+t*1.3-2.5,pz),t,t*3,8,.01)

for s in range(0,281,34):
    for k in (-1,1):
        island(lane(s)+k*rand(32,64),-s,rand(6,15))
for i in range(27):
    x,y,z=rand(-140,140),rand(10,29),rand(-340,-15)
    for j in range(3):
        oval('Bay.Cloud',(x+j*5,y,z),6,4 if j==1 else 2.3,4,8)
for x,s in [(-11,30),(32,64),(-8,100),(30,129),(-9,162),(8,195)]:
    lathe('Bay.Red',(x,-2.55,-s),[(0,1.32),(.55,2.15),(.64,.01)],10,.41)
    drum('Bay.Walnut',(x,-2,-s),.055,4.7,8)
    for k in (-1,1):
        p=[(x+k*.15,-1.7,-s),(x+k*1.75,-1.7,-s),(x+k*.15,2.48 if k>0 else 1.65,-s)]
        part('Bay.Cream',p,[(0,1,2) if k>0 else (0,2,1)])

x,s=LIGHTHOUSE
oval('Headland.Stone',(x,-3,-s),10,5.4,8)
oval('Headland.Grass',(x,-2.5,-s),9,5.25,7)
for i in range(5):
    drum('Tower.'+('Cream' if i%2==0 else 'Red'),(x,2+2.35*i,-s),3.1-i*.28,2.35,32,2.82-i*.28)
drum('Tower.Iron',(x,13.75,-s),2.36,.42)
drum('Tower.Glass',(x,14.17,-s),1.37,2.55)
for i in range(8):
    drum('Tower.Iron',(x+1.43*cos(i*pi/4),14.16,-s+1.43*sin(i*pi/4)),.085,2.6,8)
drum('Tower.Red',(x,16.72,-s),2.02,1.38,32,.24)
drum('Tower.Iron',(x,18.1,-s),.07,1.2)
oval('Tower.Red',(x,19.28,-s),.26,.26,.26)
drum('Beacon.Light',(0,0,0),1.4,2.52)
for h in (4,8.75,12.6):
    block('Tower.Iron',x,h,-s+3.1-(h-2)*.119,.6,1.05,.2)

# Keep the exported coordinates local to each reusable part. Blender previews are placed on the dock.
preview = {'Arch':(0,12,0),'Pivot':(0,12,0),'Ball':(0,7,.6),'Chime':(0,12,1.42),'Beacon':(x,s,14.18)}
for name,(verts,faces) in batches.items():
    mesh=bpy.data.meshes.new(name)
    mesh.from_pydata(verts,[],faces)
    obj=bpy.data.objects.new(name,mesh)
    bpy.context.collection.objects.link(obj)
    group=name.split('.')[0]
    smooth=group in ('Ball','Chime','Tower','Beacon')
    if group in ('Pier','Arch') and name!='Pier.Cream':
        bm=bmesh.new()
        bm.from_mesh(mesh)
        bmesh.ops.bevel(bm,geom=list(bm.edges),offset=.022,segments=1,affect='EDGES')
        bm.to_mesh(mesh)
        bm.free()
    mesh.update()
    if name!='DeckCollision':
        paint=name.split('.')[1]
        mat=bpy.data.materials.get(paint) or bpy.data.materials.new(paint)
        mat.diffuse_color=(*paints[paint]['rgb'],1)
        mesh.materials.append(mat)
    else:
        obj.hide_render=True
        obj.display_type='WIRE'
    # Export Blender mesh data in Funke's Y-up frame with shared position indices.
    lines=['v %.5f %.5f %.5f'%(v.co.x,v.co.z,-v.co.y) for v in mesh.vertices]
    if smooth:
        lines.extend('vn %.5f %.5f %.5f'%(v.normal.x,v.normal.z,-v.normal.y) for v in mesh.vertices)
    for face in mesh.polygons:
        lines.append('f '+' '.join(f'{v+1}//{v+1}' if smooth else str(v+1) for v in face.vertices))
    path=ASSETS/'Meshes'/(name+'.obj')
    meta(path,gid('mesh',name))
    write_bytes(path, ('\n'.join(lines)+'\n').encode())
    obj.location=preview.get(group,(0,0,0))
    if group=='Ball':
        obj.rotation_euler.y=.55
bpy.ops.wm.save_as_mainfile(filepath=str(PROJECT/'Design'/'Harbor.blend'),compress=True)
