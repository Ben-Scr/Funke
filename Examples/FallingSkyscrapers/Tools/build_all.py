"""Regenerate the authored Harbor scene and wheel prefab after editing this file."""
from math import sin, cos, radians
from funke_kit import (ASSETS, PROJECT, KINDS, Prefab, Scene, RECT_FILL, T3D, f_audio, f_comp,
                       f_entity, f_prefab, gid, image, json, meta, rect, rgba, text, write_json)

KINDS[".glb"] = "Mesh"
colors = json.loads((PROJECT / "Design/palette.json").read_text())["tokens"]
scene = Scene("Harbor")


def mesh(name):
    return meta(ASSETS / f"Models/{name}.glb", gid("mesh", name))


def model(name, shadows=True):
    guid = mesh(name)
    return dict(MeshRenderer=dict(customMesh=guid, castShadows=shadows))


def audio(name):
    return f_audio(meta(ASSETS / f"Audio/{name}.wav", gid("audio", name)))


def vec(x, y, z):
    return dict(x=x, y=y, z=z)


def burst(name, x, y, z, tint, speed, size, life, solid=True):
    emitter = scene.add(name, T3D(x,y,z), ParticleSystem3D=dict(
        playOnAwake=False, emitOverTime=0, simulationSpace=1, maxParticles=112, shape=2,
        radius=.65, coneAngle=57, color=rgba(colors[tint]), speed=speed, speedVariation=.4,
        size=size, sizeVariation=.54, lifetime=life, lifetimeVariation=.2, useGravity=solid,
        randomRotation=True, angularVelocity=235, renderMode=2 if solid else 0,
        particleMesh=mesh("Chip") if solid else "0",
        colorOverLifetimeEnabled=True, colorOverLifetimeAlphaKeys=[
            dict(t=0,a=1), dict(t=.55,a=.86), dict(t=1,a=0)]))
    return f_comp(emitter, "ParticleSystem3D")


def sign():
    ui = scene.add("HUD", RECT_FILL)
    panel = scene.add("Destination board", rect((57,-58),(594,150),(0,1)),
                      image(color=colors["ink"],order=2),parent=ui)
    scene.add("Yellow stripe",rect((0,0),(12,150),(0,.5)),
              image(color=colors["sunflower"],order=3),parent=panel)
    def line(name, message, y, size, tint):
        label = text(message,size,colors[tint],align=0,order=4)
        label["TextRenderer"]["bold"] = size > 35
        item = scene.add(name,rect((38,y),(550,64),(0,.5)),label,parent=panel)
        return f_comp(item,"TextRenderer")
    return (f_entity(panel), line("Action","FALLING SKYSCRAPERS",24,45,"sunflower"),
            line("Control","Space or click to start the bus",-30,29,"cream"))


def create_harbor():
    scene.add("City and water", T3D(), model("Bay",False))
    scene.add("Harbor road", T3D(), model("Quay"))
    for side, name in ((-1,"Approach"),(1,"Finish")):
        scene.add(name, T3D(side*14.615,-.26,0), PhysicsLayer=dict(mask=16),
                  BoxCollider3D=dict(size=vec(18,.52,3.8),friction=.25))
    scene.add("Sun", T3D(rx=-46,ry=32), DirectionalLight=dict(color=rgba("#FFF0D7"),
              intensity=2.25, ambient=rgba("#839EC4"),castShadows=True))


def create_tower():
    piece = Prefab("FloorSection")
    root = piece.add("Floor section", T3D(rz=90), model("Floors"),
        Rigidbody3D=dict(type=2,mass=60,angularDrag=.07),
        BoxCollider3D=dict(size=vec(2.44,2.77,3.26),friction=.18))
    foam = piece.add("Foam",T3D(),parent=root,ParticleSystem3D=dict(
        playOnAwake=False,emitOverTime=0,simulationSpace=1,maxParticles=40,shape=1,
        radius=1.15,color=rgba(colors["surf"]),speed=5.8,size=.21,lifetime=.88,
        speedVariation=.32,sizeVariation=.6,useGravity=True,renderMode=2,particleMesh=mesh("Chip"),
        colorOverLifetimeEnabled=True,colorOverLifetimeAlphaKeys=[dict(t=0,a=1),dict(t=1,a=0)]))
    piece.script(root,"SinkingFloors",WaterY=-4.25,Plunge=audio("Splash"),Foam=f_comp(foam,"ParticleSystem3D"))
    section = piece.save()
    tower = scene.add("Harbor tower", T3D(4.375,5.60,0), model("Tower"), PhysicsLayer=dict(mask=8),
        Rigidbody3D=dict(type=2,mass=240,gravityScale=1.65,angularDrag=.07),
        BoxCollider3D=dict(size=vec(2.45,11.2,3.26),friction=.18),
        HingeJoint3D=dict(anchor=vec(1.225,-5.6,0),axis=vec(0,0,1),enableLimit=True,lowerAngle=0,upperAngle=0))
    scene.script(tower,"TowerDrop",FloorSection=f_prefab(section),HoldSeconds=2.86,PushSpeed=.83,
        Release=audio("Release"),Impact=audio("Impact"),Crack=audio("Crash"),
        Fragments=burst("Masonry",-5.56,0,1.34,"tower",5.2,.19,.85),
        Dust=burst("Dust",-5.5,.1,.7,"cream",1.9,.98,.69,False))
    return tower


def create_bus(tower):
    bus = scene.add("FUNKE bus", T3D(-14.95,.025,0), model("Bus"), PhysicsLayer=dict(mask=4),
        Rigidbody3D=dict(type=2,mass=2,freezeRotX=True,freezeRotY=True,freezePosZ=True,
                         continuous=True,angularDrag=.17,linearDrag=0),
        BoxCollider3D=dict(size=vec(3.35,1.15,1.21), center=vec(0,.82,0),friction=.17))
    wheel = Prefab("Wheel")
    root = wheel.add("Wheel", T3D(0,.31,0), model("Wheel"))
    wheel.script(root,"WheelSpin",Radius=.31)
    asset = wheel.save()
    for x, end in ((-1.05,"Rear"),(1.05,"Front")):
        for z, side in ((-.61,"Left"),(.61,"Right")):
            scene.instance(asset,end+" "+side,bus,{"Transform3D.posX":x, "Transform3D.posZ":z})
        scene.add(end+" axle",T3D(x,.31,0),parent=bus,SphereCollider3D=dict(radius=.31,friction=.065))
    panel, title, hint = sign()
    scene.script(bus,"BusRun",Tower=f_entity(tower),Speed=4.5,GoalX=9.6,WaterY=-4.25,
        Sign=panel,Heading=title,Instruction=hint,Horn=audio("Start"),Crash=audio("Crash"),
        Win=audio("Win"),Water=audio("Splash"),Splash=burst("Spray",0,-4.25,0,"surf",8,.26,1.22),
        Confetti=burst("Confetti",9.6,3,0,"sunflower",4.4,.12,1.33))
    return bus


def create_camera(tower, bus):
    pitch, yaw = radians(14), radians(13)
    cam = scene.add("Harbor camera",
        T3D(-1.6+34*sin(yaw)*cos(pitch),3.65+34*sin(pitch),34*cos(yaw)*cos(pitch),-14,13),
        Camera3D=dict(fov=29.65,near=.1,far=185,background=0,skyTop=rgba(colors["sky"]),
            skyHorizon=rgba(colors["haze"]),skyGround=rgba(colors["surf"]),skyAmbient=.32,
            fog=True,fogColor=rgba(colors["haze"]),fogStart=41,fogEnd=85))
    scene.script(cam,"HarborCamera",Bus=f_comp(bus,"Transform3D"),Tower=f_entity(tower),WidthAtStart=32.0)


create_harbor()
tower = create_tower()
bus = create_bus(tower)
create_camera(tower,bus)
scene.save()
