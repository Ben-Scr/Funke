"""Builds everything that is generated. python Tools/build_all.py [--models] [--ground] [--audio] [--scene] [--reset]

Always written: swatches, faces, Assets/Scenes/Pieces, Assets/Data/Town, Roads and Paths, .meta files.
Written once and then yours: the scene Town, all prefabs, materials, other data. --scene writes the scene Town again, --prefabs the prefabs of people, cars, weapons and effects, --reset all of them; both lose what was changed in the editor.
--models runs the Blender scripts of the models, --ground cuts the ground again (after a change of Tools/plan.py)."""
import json, subprocess, sys
from funke_kit import *
import funke_kit, palette as pal, art, plan, net, portraits, kinds, vehicles as cars
from rooms import ROOMS
RESET = "--reset" in sys.argv; BLENDER = r"C:\Program Files\Blender Foundation\Blender 5.0\blender.exe"
art.swatches(); art.letters(); ARROWS, NEXT = art.arrows(); ICONS = art.icons(); FACES = portraits.write(art.save)
if "--ground" in sys.argv: plan.export()
jobs = [subprocess.Popen([BLENDER, "--background", "--python", str(PROJECT / f"Tools/blender_{n}.py")], stdout=subprocess.DEVNULL) for n in (("town", "city", "sites", "rooms", "props", "cars", "rides", "people", "weapons") if "--models" in sys.argv else ()) + (("ground",) if "--ground" in sys.argv else ())]
if any([j.wait() for j in jobs]): sys.exit("Blender failed")
if not (ASSETS / "Audio/Step1.wav").exists() or "--audio" in sys.argv: import audio; audio.effects()
if not (ASSETS / "Music/Shoreline.ogg").exists() or "--audio" in sys.argv: import subprocess; subprocess.run([sys.executable, str(PROJECT / "Tools/music.py")], check=True)
for f in sorted((ASSETS / "Models").rglob("*.glb")): meta(f, gid("mesh", f.relative_to(ASSETS / "Models").with_suffix("").as_posix()))
for f in sorted((ASSETS / "Shaders").glob("*.wgsl")): meta(f, gid("shader", f.stem))
FONT = meta(ASSETS / "Fonts/PressStart2P.ttf", gid("font", "PressStart2P"))
mesh = lambda n: gid("mesh", n); mat = lambda n: gid("material", n); tex = lambda n: gid("texture", n); LAYERS = ("Default", "UI", "Player", "Car", "World", "Prop", "Person", "Water")
def layer(n): return {"PhysicsLayer": {"mask": 1 << LAYERS.index(n)}}
def box(w, h, d, x=0, y=None, z=0, **k): return {"BoxCollider3D": dict(size=dict(x=w, y=h, z=d), center=dict(x=x, y=h / 2 if y is None else y, z=z), **k)}
def visual(name, material="Swatch", color="#FFFFFF", shadows=True): return {"MeshRenderer": {"mesh": 0, "customMesh": mesh(name), "material": mat(material), "color": rgba(color), "castShadows": shadows}}
def once(p):
    """Prefabs and scenes that people may have changed are left alone."""
    path = ASSETS / (f"Prefabs/{p.path}.prefab" if isinstance(p, Prefab) else f"{p.folder}/{p.name}.scene"); return p.save() if RESET or not path.exists() or "--prefabs" in sys.argv and isinstance(p, Prefab) and p.path.startswith(("Cars/", "People/", "Weapons/", "Effects/")) or isinstance(p, Scene) and "--scene" in sys.argv else p.guid

# ---- materials
SUN = (-.299, .669, .68, 0.)
# Cover is for what can hide the player, buildings and trees: Veils lets it fade. Swatch is for everything else.
for n in ("Swatch", "Cover"): material(n, shader=gid("shader", "Swatch"), overwrite=RESET, swatches=tex("Swatches"), night=0.0, sun=SUN)
material("Sea", shader=gid("shader", "Water"), overwrite=RESET, sun=SUN, shore=0.0); material("Shore", shader=gid("shader", "Water"), overwrite=RESET, sun=SUN, shore=1.0)
material("Picture", shader=gid("shader", "Picture"), overwrite=RESET); material("PixelLook", shader=gid("shader", "PixelLook"), overwrite=RESET); material("DollLook", shader=gid("shader", "PixelLook"), overwrite=RESET, depthRange=19.0)
material("TyreMark", shader=gid("shader", "TyreMark"), overwrite=RESET, sun=SUN); material("Puff", shader=gid("shader", "Puff"), overwrite=RESET); [material(n, shader=gid("shader", "Glow"), overwrite=RESET, tint=t, ring=r) for n, t, r in (("Tracer", "#FFF4BC", 0.), ("Marker", "#FFEDA0", 1.))]
for n, tint in (("Blood", "#8E1A2B"), ("Soot", "#3A3444")): material(n, shader=gid("shader", "Stain"), overwrite=RESET, tint=tint, sun=SUN)

# ---- things of the town, see kinds.py
ids = {}; PEOPLE_AT = {k: gid("prefab", f"People/Standing{k}") for k in ("Street", "Beach", "Office", "Police", "Army")}; hard = lambda m: {"MeshCollider3D": dict(useMeshRenderer=False, customMesh=mesh(m), friction=.6)}
def simple(n, where, boxes, mass):
    p = Prefab(f"{where}/{n}"); more = {"friction": .6} if mass else {}; shape = [box(*b[:3], *b[3:], **more) for b in boxes] if boxes else [hard(f"{where}/{n}")] if n in kinds.SHAPED else []
    r = p.add(n, T3D(), *shape[:1], *([layer("Prop" if mass else "World")] if shape else []), **(dict(Rigidbody3D=dict(type=2, mass=mass, linearDrag=.4, angularDrag=.6)) if mass else {})); v = p.add("Visual", T3D(), visual(f"{where}/{kinds.MODEL.get(n, n)}", "Cover" if where == "Town" or n.startswith(kinds.COVER) else "Swatch"), parent=r)
    for k, s in enumerate(shape[1:]): p.add(f"Step {k + 1}", T3D(), s, layer("World"), parent=r)
    if n in kinds.GROUP: p.script(r, "SignalLamp", Head=f_comp(v, "MeshRenderer"), Group=kinds.GROUP[n])
    if n == "Pier": p.add("Step", T3D(0, .1, -56.5), box(8, .2, 1.2, y=0), layer("World"), parent=r)
    return p, r
def room(n):
    """A house one can walk into. Its shell is what one sees from outside; Room swaps it for the inside with the walls behind it."""
    q = ROOMS[n]; p = Prefab(f"Town/{n}"); r = p.add(n, T3D(), hard(f"Rooms/{n}Solid"), layer("World")); v = p.add("Visual", T3D(), visual(f"Town/{n}", "Cover"), parent=r); into = p.add("Inside", T3D(), visual(f"Rooms/{n}Inside"), parent=r, disabled=True); walls = [p.add(f"Wall {k}", T3D(), visual(f"Rooms/{n}Up{i}"), parent=into) for i, k in enumerate(("front", "right", "back", "left"))]
    gaps = [(x if side == 0 else -x, q["d"] / 2 if side == 0 else -q["d"] / 2, g) for side, l in q["gaps"].items() for x, g in l]; p.script(r, "Room", Shell=f_entity(v), Inside=f_entity(into), Walls=f_entity_list(walls), Size=f_vec(q["w"], q["d"]), Doors=("list", enc_list([tuple(map(float, g)) for g in gaps])))
    for who, x, y, yaw in q.get("folk", ()): p.instance(PEOPLE_AT[who], who, into, {"Transform3D.posX": x, "Transform3D.posZ": -y, "Transform3D.rotY": yaw})
    if n in SHOPS: who, x, y, yaw = q["keeper"]; k = p.add("Keeper", T3D(x, 0, -y, 0, yaw), parent=into); p.script(k, "StandingPlace", Wardrobe=f_data("WardrobeData", dress[who]), Works=True); u = p.add("Counter", T3D(q["use"][0], 0, -q["use"][1]), parent=into); p.script(u, "Counter", Shop=f_data("ShopData", SHOPS[n]), Keeper=f_comp(k, "StandingPlace"))
    if "bed" in q: b = p.add("Bed", T3D(q["bed"][0], 0, -q["bed"][1]), parent=into); p.script(b, "Bed")
    if n == "Police": b = p.add("Evidence", T3D(-15.2, 0, -7.4), visual("Props/Evidence"), parent=into); p.script(b, "EvidenceLocker")
    if "booth" in q: b = p.add("Spray booth", T3D(q["booth"][0], 0, -q["booth"][1]), parent=r); p.script(b, "SprayBooth")
    low = min(q["h"] - .3, 3.3); p.add("Roof", T3D(), box(q["w"], q["h"] + .12 - low, q["d"], 0, (q["h"] + .12 + low) / 2), layer("World"), parent=r)       # one can land on it, and nothing flies through the upper floor
    if "pad" in q: x, y, wide = q["pad"]; p.add("Landing place", T3D(x, 0, -y), box(wide, .5, wide, 0, q["h"] + .17), layer("World"), parent=r)
    for w, x, y in q.get("weapons", ()): p.instance(gid("prefab", f"Weapons/{w}"), w, into, {"Transform3D.posX": x, "Transform3D.posY": .03, "Transform3D.posZ": -y})
    return p, r
def things_of_the_town():
    for n, boxes in {**kinds.TOWN, **{k: [] for k in kinds.SHAPED}}.items():
        p, r = room(n) if n in ROOMS else simple(n, "Town", boxes, 0)
        if n in DOOR_SHOPS: x, z = DOOR_SHOPS[n]; u = p.add("Counter", T3D(x, 0, z), parent=r); p.script(u, "Counter", Shop=f_data("ShopData", SHOPS[n]))
        ids[n] = once(p)
    for n in ROOMS:
        if n not in ids: ids[n] = once(room(n)[0])
    for n, high in kinds.LADDERS.items(): p = Prefab(f"Props/{n}"); r = p.add(n, T3D()); p.add("Visual", T3D(), visual(f"Props/{n}"), parent=r); p.script(r, "Ladder", Top=f_vec(0., high, -2.4)); ids[n] = once(p)
    for n, (boxes, mass) in kinds.STREET.items(): ids[n] = once(simple(n, "Props", boxes, mass)[0])

# ---- cars, bikes, boats and aircraft: vehicles.py
DRIVE = cars.DRIVE
# ---- small things that fly: smoke, sparks, flames. One asset for each, Puffs draws them. Shape: 0 square, 1 cloud, 2 ball, 3 flame
def effect(name, colors, life, size, speed, shape=1, **more): return data_asset(f"Effects/{name}", "EffectData", overwrite=RESET or "--effects" in sys.argv, Title=name, Shape=shape, Life=life, Size=size, Speed=speed, Colors=f_list([f_color(*[int(c[i:i + 2], 16) / 255 for i in (1, 3, 5)]) for c in colors.split()]), **more)
BITS = dict(shape=0, SizeAtStart=1., SizeAtMiddle=1., SizeAtEnd=.6, FadesFrom=1., Lift=-14., Bounces=True, Drag=.8); EFFECTS = dict(
    Flash=effect("Flash", "#FFF9DC #FFD766 #FF9A3C", .1, .46, 4., 2, Cone=16., Radius=.02, Drag=2., SizeAtStart=1., SizeAtMiddle=.8, SizeAtEnd=.35, FadesFrom=1.),
    Spark=effect("Spark", "#FFF6C8 #FFD25E #FF8A3A #B9433A", .4, .09, 6.5, Cone=50., **BITS), Glass=effect("Glass", "#EAF7FB #A9D3E2 #DDF0F6", .8, .1, 3.4, Cone=75., **BITS), Debris=effect("Debris", "#5B5168 #3B3446", 1.2, .18, 10., Cone=70., **BITS), Blood=effect("Blood", "#C0263A #8E1A2B", .5, .1, 3.4, Cone=34., **BITS),
    Dust=effect("Dust", "#E4D9BF #CFC2A6", .5, .32, 1.4, Cone=45.), Puff=effect("Puff", "#FFFBF0 #EFE6D6", .34, .26, 1.8, Cone=50.),
    Fireball=effect("Fireball", "#FFFBE0 #FFD75E #FF9A35 #E8502E #7A2A3C #3A3040", .9, 3.1, 11., 1, Radius=.9, Cone=110., Drag=3.8, Lift=1.5, SizeAtStart=.55, SizeAtMiddle=1., SizeAtEnd=.7, FadesFrom=.72), Smoke=effect("Smoke", "#5A5168 #473F54 #3A3346", 2.4, 2.3, 4., Radius=1.4, Cone=70., Drag=1.3, Lift=1.6, FadesFrom=.45),
    Tyre=effect("Tyre", "#F6F1F4 #E2DAE2 #CBC2CE", .75, .62, 1.5, Radius=.12, Lift=.5, SizeAtStart=.35, SizeAtEnd=1.3, FadesFrom=.35), Grass=effect("Grass", "#B9A066 #A08A55 #8A9A4A", .6, .42, 2.4, Radius=.2, Cone=40., Lift=-2.5, FadesFrom=.4), Sand=effect("Sand", "#F7EBC6 #EAD9A8 #D9C48E", .7, .55, 2.2, Radius=.2, Cone=40., Lift=-1.4, SizeAtEnd=1.35, FadesFrom=.4),
    Exhaust=effect("Exhaust", "#C9C2D0 #B3ABBD", .5, .22, .9, Radius=.03, Cone=14., Lift=.6, FadesFrom=.3), Engine=effect("Engine", "#DAD5DF #BDB6C6 #A49CB0", 1.2, .75, 2., Radius=.25, Cone=18., Drag=.6, Lift=.8, SizeAtEnd=1.5, FadesFrom=.45), Soot=effect("Soot", "#4C4458 #3B3446 #2F2939", 1.7, .95, 2.5, Radius=.4, Cone=18., Drag=.5, Lift=1., SizeAtEnd=1.6, FadesFrom=.5),
    Splash=effect("Splash", "#FBFFFC #D6F3EE #9FDCD6", .75, .36, 5.6, Radius=.5, Cone=58., Drag=.5, Lift=-12., SizeAtStart=1., SizeAtMiddle=1., SizeAtEnd=.7, FadesFrom=.8), Foam=effect("Foam", "#FBFFFC #DDF5F1 #B4E3DE", .8, .4, 1.7, Radius=.25, Cone=35., Drag=1.2, Lift=-3.5, SizeAtStart=.5, SizeAtEnd=1.2, FadesFrom=.5),
    Flames=effect("Flames", "#FFF3B0 #FFCB4A #FF8F32 #E04A2E #8A2F3E", .55, .62, 1.8, 3, Radius=.75, Cone=12., Drag=.4, Lift=2., SizeAtStart=.8, SizeAtEnd=.3, FadesFrom=.85))
def vehicle(n):
    """A car, bike, boat or aircraft from its row in vehicles.py: root with the physics and the scripts, Visual with everything that is only seen, one child for every sound."""
    title, top, acc, brake, turn, grip, mass = DRIVE[n]; i = cars.MEASURES.get(n, {}); kind = cars.KIND.get(n, 0); floats = kind >= 2; fly = lambda k: f_data("EffectData", EFFECTS[k]); color = cars.OWN_COLOR.get(n, "#FFFFFF")
    if floats: front, rear, track, half = cars.HULL[n]; r, over = .4, .8
    else: front, rear, track, r = (float(i[k]) for k in ("front", "rear", "track", "wheel")); old = n in ("Coupe", "Sedan", "Pickup", "Patrol", "Swat", "Army", "Armour"); half = 2.45 if old else round(i["length"] / 2, 2); over = .8 if old else round(max(i["length"] / 2 - (front - rear) / 2, .2), 2)
    if kind == 1: track = .3                                              # its wheels stand in a line; a little width keeps it upright
    data = data_asset(f"Cars/{n}", "CarData", overwrite=RESET, Title=title, Kind=kind, Doors=n not in cars.OPEN_CAR and kind != 2, OwnColor=n in cars.OWN_COLOR, Starts=cars.STARTS.get(n, "EngineStart"), Hint=cars.HINT.get(n, ""), Overhang=over, Half=half, TopSpeed=float(top), Acceleration=float(acc), Braking=float(brake), TurnRate=float(turn), Grip=float(grip), DriftGrip=grip * .3, WheelRadius=r, FrontAxle=front, RearAxle=rear, Track=track, SpringTravel=.24, Official=n in cars.OFFICIAL, **cars.MORE.get(n, {}))
    if floats: shape = cars.BOX[n]
    else: w, l, h, mid = (i[k] for k in ("width", "length", "height", "middle")); shape = (w - .15, h - .4, l - .1, 0, .34 + (h - .4) / 2, -mid)
    p = Prefab(f"Cars/{n}"); root = p.add(n, T3D(), box(*shape, friction=.1, bounciness=.1), layer("Car"), Rigidbody3D=dict(type=2, mass=mass, linearDrag=0. if floats else .02, angularDrag=.3, continuous=True, **(dict(gravityScale=0.) if floats else {})))
    look = p.add("Visual", T3D(), visual(f"Cars/{n}", color=color), parent=root); body = f_comp(root, "CarBody"); sound = lambda name, clip: f_comp(p.add(name, T3D(), parent=root, AudioSource=dict(clipAsset=gid("audio", clip), loop=True, volume=0.0)), "AudioSource")
    places = () if floats else (("front", 0, front), ("rear", 0, rear)) if kind == 1 else (("front left", -1, front), ("front right", 1, front), ("rear left", -1, rear), ("rear right", 1, rear)); wheels = [p.add(f"Wheel {a}", T3D(s * track, r, -z), visual("Cars/" + i["tyre"]), parent=look) for a, s, z in places]
    p.script(root, "CarBody", Data=f_data("CarData", data)); p.script(root, "CarLook", Car=body, Visual=f_entity(look), Body=f_comp(look, "MeshRenderer"), Wheels=f_entity_list(wheels), **(dict(RollDegrees=-24., PitchDegrees=3.5) if kind == 1 else {}))
    if not floats: p.script(root, "Sinking", Car=body); p.script(root, "CarTrail", Car=body, Smoke=fly("Tyre"), Grass=fly("Grass"), Sand=fly("Sand"), Exhaust=fly("Exhaust"))
    p.script(root, "CarDamage", Car=body, Smoke=fly("Engine"), Soot=fly("Soot"), Flames=fly("Flames"), Burning=sound("Burning", "FireLoop"), Health=cars.TOUGH.get(n, 100.), PerSpeed=1.3 if n in cars.OFFICIAL or floats else 1. if kind == 1 else 2.4, **(dict(TyreShare=0.) if floats else {}))
    if n == "Armour": p.script(root, "CarTurret", Tower=f_entity(p.add("Tower", T3D(0, 1.94, 0), visual("Cars/ArmourTower", color=color), parent=look)))
    if kind == 1: p.script(root, "BikeFall", Car=body, Look=f_comp(root, "CarLook"))
    if kind == 2: p.script(root, "BoatRide", Car=body, Draft=.5 if n == "FishingBoat" else .4, Leans=4. if n == "FishingBoat" else 9., Lifts=3. if n == "FishingBoat" else 5.)
    if kind == 3: p.script(root, "HelicopterRide", Car=body); p.script(root, "Rotors", Car=body, Top=f_entity(p.add("Rotor", T3D(0, 3.14, .1), visual("Cars/Rotor"), parent=look)), Tail=f_entity(p.add("Tail rotor", T3D(.1, 2.5, 6.4), visual("Cars/TailRotor"), parent=look)))
    if kind == 4: p.script(root, "PlaneRide", Car=body); p.script(root, "Rotors", Car=body, Nose=f_entity(p.add("Propeller", T3D(0, 1.66, -3.2), visual("Cars/Propeller"), parent=look)), Pace=1700.)
    if n in cars.WAKE: bow, stern, beam = cars.WAKE[n]; p.script(root, "Wake", Car=body, Strip=f_entity(p.add("Wake", T3D(0, .02, stern), visual("Cars/Wake", shadows=False), parent=root, disabled=True)), Foam=fly("Foam"), Bow=bow, Stern=stern, Beam=beam)
    if n in cars.OPEN_CAR:
        doll = p.add("Rider", T3D(*cars.OPEN_CAR[n]), parent=look, disabled=True); worn = {k: f_comp(p.add(k, T3D(), parent=doll, SkinnedMeshRenderer=dict(model=mesh(f"People/{m}"), material=mat("Swatch"), clip="Ride" if kind == 1 else "Sit", speed=0.0, castShadows=True)), "SkinnedMeshRenderer") for k, m in (("Head", "HeadShort"), ("Top", "TopTee"), ("Legs", "LegsLong"), ("Feet", "FeetSneakers"))}
        p.script(root, "Outfit", **worn); p.script(root, "Rider", Car=body, Doll=f_entity(doll), Clothes=f_comp(root, "Outfit"), Clip="Ride" if kind == 1 else "Sit", Parts=f_component_list([tuple(b[1].split(":")) for b in worn.values()]))
    loops = {} if floats else dict(Trail=f_comp(root, "CarTrail"), Tyres=sound("Tyres", "SkidLoop"), Gravel=sound("Gravel", "GravelLoop"), Scrape=sound("Scrape", "ScrapeLoop")); p.script(root, "CarSound", Car=body, Motor=sound("Motor", cars.MOTOR.get(n, "EngineLoop")), **loops, **cars.PITCH.get(n, {})); p.script(root, "CarKnock", Car=body)
    if not floats and n not in cars.OPEN_CAR: p.script(root, "CarDoors", Car=body)
    p.script(root, "WaitsForGround", Body=f_comp(root, "Rigidbody3D"), Visual=f_entity(look)); return once(p)
car_ids = {n: vehicle(n) for n in DRIVE}

# ---- weapons. Each has its data and lies in the town as Weapons/<name>. In the order of the keys 1 to 8
GUN = dict(Kind=1, FromCar=False, Automatic=False); ARSENAL = dict(
    Fists=dict(Title="Fists", Kind=0, Damage=9., OnCars=.15, Range=1.35, Every=.36, Push=1.6, KnockDown=.1, Hold="Guard", Attack="PunchR PunchL", LandsAt=.45, HitSound="Punch", Volume=.6, Kick=.3),
    Bat=dict(Title="Baseball bat", Price=40, RoundsPrice=0, Kind=0, Damage=26., OnCars=.35, Range=1.8, Every=.6, Push=3., KnockDown=.45, Hold="Guard", Attack="Swing", LandsAt=.45, HitSound="Thud", Volume=.8, Kick=.6),
    Knife=dict(Title="Knife", Price=60, RoundsPrice=0, Kind=0, Damage=32., OnCars=.08, Range=1.45, Every=.42, Push=.6, KnockDown=0., Hold="Guard", Attack="Stab", LandsAt=.45, HitSound="Blade", Volume=.6, Kick=.25),
    Pistol=dict(GUN, Title="Pistol", Price=250, RoundsPrice=20, Damage=22., OnCars=.5, Range=42., Every=.22, Push=1.6, KnockDown=.08, Spread=2., Pellets=1, FromCar=True, Magazine=12, Found=24, Most=96, ReloadSeconds=.95, Barrel=.4, Hold="AimOne", Attack="ShotOne", Sound="Pistol", Volume=.7, Loud=32., Kick=.45),
    Revolver=dict(GUN, Title="Revolver", Price=600, RoundsPrice=45, Damage=46., OnCars=.55, Range=46., Every=.48, Push=3.4, KnockDown=.4, Spread=1.1, Pellets=1, FromCar=True, Magazine=6, Found=12, Most=48, ReloadSeconds=1.5, Barrel=.45, Hold="AimOne", Attack="ShotOne", Sound="Revolver", Volume=.85, Loud=36., Kick=.9),
    Smg=dict(GUN, Title="SMG", Price=1200, RoundsPrice=60, Damage=13., OnCars=.45, Range=34., Every=.08, Push=.7, KnockDown=.03, Spread=5., Pellets=1, Automatic=True, FromCar=True, Magazine=30, Found=60, Most=240, ReloadSeconds=1.3, Barrel=.5, Hold="AimTwo", Attack="ShotTwo", Sound="Smg", Volume=.55, Loud=32., Kick=.28),
    Shotgun=dict(GUN, Title="Shotgun", Price=950, RoundsPrice=50, Damage=13., OnCars=.5, Range=22., Every=.82, Push=4.5, KnockDown=.2, Spread=8., Pellets=7, Magazine=6, Found=12, Most=48, ReloadSeconds=1.7, Barrel=.8, Hold="AimTwo", Attack="ShotTwo", Sound="Shotgun", Volume=.95, Loud=38., Kick=1.3),
    Rifle=dict(GUN, Title="Rifle", Price=2400, RoundsPrice=90, Damage=27., OnCars=.5, Range=60., Every=.11, Push=1.4, KnockDown=.08, Spread=2.2, Pellets=1, Automatic=True, Magazine=30, Found=60, Most=180, ReloadSeconds=1.5, Barrel=.75, Hold="AimTwo", Attack="ShotTwo", Sound="Rifle", Volume=.75, Loud=44., Kick=.5))
part_mesh = lambda n: ("mesh", mesh(n)); weapons, lying = {}, {}
for n, values in ARSENAL.items():
    weapons[n] = data_asset(f"Weapons/{n}", "WeaponData", overwrite=RESET, Icon=ICONS[n], **values, **({} if n == "Fists" else dict(Held=part_mesh(f"People/Hold{n}"), Lying=part_mesh(f"Weapons/{n}"))))
    if n == "Fists": continue
    p = Prefab(f"Weapons/{n}"); r = p.add(n, T3D()); v = p.add("Visual", dict(Transform3D=dict(posX=0, posY=.6, posZ=0, rotX=0, rotY=0, rotZ=0, scaleX=2., scaleY=2., scaleZ=2.)), visual(f"Weapons/{n}"), parent=r); ring = p.add("Marker", dict(Transform3D=dict(posX=0, posY=.03, posZ=0, rotX=0, rotY=0, rotZ=0, scaleX=1.5, scaleY=1., scaleZ=1.5)), MeshRenderer=dict(mesh=2, material=mat("Marker"), castShadows=False), parent=r); p.script(r, "WeaponPickup", Weapon=f_data("WeaponData", weapons[n]), Visual=f_entity(v), Marker=f_entity(ring)); lying[n] = once(p)


# ---- tempers: what somebody does when they are treated badly. Reply: 0 flee, 1 shout, 2 fight. CrashReply: 0 honk, 1 flee, 2 argue, 3 fight, 4 chase
def temper(name, weight, nerve, robbed, attacked, bumped, crashed, fuse, words, **more): return data_asset(f"Tempers/{name}", "TemperData", overwrite=RESET, Title=name, Weight=float(weight), LeastNerve=nerve[0], MostNerve=nerve[1], Robbed=robbed, Attacked=attacked, Bumped=bumped, Crashed=crashed, Fuse=float(fuse), Angry=("list", enc_list(words)), **more)
FLEE, SHOUT, FIGHT = range(3); HONK, AWAY, ARGUE, BRAWL, CHASE = range(5); tempers = [
    temper("Timid", 24, (0., .28), FLEE, FLEE, FLEE, AWAY, 0, ["PLEASE DON'T!", "HELP!"], Health=50.), temper("Careful", 20, (.25, .55), FLEE, FLEE, FLEE, HONK, 5, ["HEY!", "WATCH IT!"], Health=60.),
    temper("Loud", 18, (.5, .8), SHOUT, FLEE, SHOUT, ARGUE, 2, ["ARE YOU BLIND?", "MY CAR!", "I'LL CALL THE COPS!"], Health=65.),
    temper("Hothead", 20, (.65, .95), FIGHT, FIGHT, FIGHT, BRAWL, 3, ["YOU'RE DEAD!", "COME HERE!", "THAT'S IT!"], Health=75., RunSpeed=5.7, Strength=.75, FightSeconds=18., Resists=.45),
    temper("Rager", 18, (.85, 1.), FIGHT, FIGHT, FIGHT, CHASE, 3, ["I'LL GET YOU!", "NOBODY HITS MY CAR!", "BIG MISTAKE!"], Health=85., RunSpeed=6., Strength=.85, FightSeconds=24., ChaseSeconds=26., Rams=3, Resists=.65, ArmedShare=.4, Weapons=f_list([f_data("WeaponData", weapons[w]) for w in ("Bat", "Bat", "Knife", "Pistol")]))]

# ---- people: one prefab, dressed by an outfit or a wardrobe
wear = lambda n: ("mesh", mesh(f"People/{n}")); hue = lambda h: f_color(*tuple(rgba("#" + h).values())); hues = lambda t: ("list", enc_list([tuple(rgba("#" + h).values()) for h in t.split()])); parts = lambda *n: ("list", enc_list([mesh(f"People/{k}") for k in n]))
hero = data_asset("Outfits/Player", "OutfitData", overwrite=RESET, Skin=hue("d99a6c"), Second=hue("f3eee0"), Head=wear("HeadShort"), HeadColor=hue("4a2f2a"), Top=wear("TopOpen"), TopColor=hue("e8553f"), Legs=wear("LegsLong"), LegsColor=hue("4869a3"), Feet=wear("FeetSneakers"), FeetColor=hue("e9e2cf"))
SKIN, HAIR, SHOES = "f0c09a e8b088 d99a6c a86f4a 8d5a3c 6b4230", "2a2027 4a2f2a 8a3f2c b8733a d8a24a 9a9499", "f3eee0 2a2740 d24a3e 75492f 3f74c4"
wardrobe = lambda n, **k: data_asset(f"Wardrobes/{n}", "WardrobeData", overwrite=RESET, Skins=hues(SKIN), Hairs=hues(HAIR), FeetColors=hues(SHOES), **k); allheads = parts("HeadShort", "HeadLong", "HeadBun", "HeadAfro", "HeadBald")
dress = {}; dress["Street"] = wardrobe("Street", Seconds=hues("f3eee0 2a2740 edb53d d24a3e"), Heads=allheads, Hats=parts("HeadCap"), HatColors=hues("d24a3e 33406f f3eee0 4e9a52"), HatShare=.2, Tops=parts("TopTee", "TopOpen", "TopStripes", "TopHoodie", "TopPrint"), Legs=parts("LegsLong", "LegsLong", "LegsCargo", "LegsShort", "LegsSkirt"), Feet=parts("FeetSneakers", "FeetSneakers", "FeetBoots"), TopColors=hues("e8553f 3f74c4 f3eee0 edb53d 4e9a52 9d8cc4 e58f9b 2f9c97 3b3c57"), LegsColors=hues("4869a3 33406f 3b3c57 6c7a4c 9a8a6c 757890"))
dress["Beach"] = wardrobe("Beach", Seconds=hues("f0cf74 f3eee0 e58f9b 9cc7e0"), Heads=allheads, Hats=parts("HeadStraw", "HeadCap"), HatColors=hues("ecd08a f3eee0 e8c878"), HatShare=.45, Tops=parts("TopTank", "TopPrint", "TopTee", "TopDress"), Legs=parts("LegsShort", "LegsBare", "LegsSkirt"), Feet=parts("FeetSandals", "FeetSandals", "FeetSneakers"), TopColors=hues("2f9c97 e8553f f0cf74 e58f9b 3f74c4 f3eee0 ea8c35"), LegsColors=hues("3f74c4 d24a3e efdcb2 2f9c97 f0cf74 e58f9b"))
dress["Office"] = wardrobe("Office", Seconds=hues("d24a3e 3f74c4 edb53d 2f9c97"), Heads=allheads, Tops=parts("TopSuit", "TopSuit", "TopTee"), Legs=parts("LegsLong", "LegsLong", "LegsSkirt"), Feet=parts("FeetBoots"), HatShare=0., TopColors=hues("3b3c57 2a2740 757890 6c5a4c f3eee0"), LegsColors=hues("3b3c57 2a2740 555873"))
dress["Police"] = wardrobe("Police", Seconds=hues("edb53d"), Heads=allheads, Hats=parts("HeadCap"), HatColors=hues("33406f"), HatShare=.7, Tops=parts("TopTee"), Legs=parts("LegsLong"), Feet=parts("FeetBoots"), TopColors=hues("6f9ad0"), LegsColors=hues("33406f"))
uniform = lambda n, head, shirt, vest, legs, top="TopVest", boots="2a2740": data_asset(f"Wardrobes/{n}", "WardrobeData", overwrite=RESET, Skins=hues(SKIN), Hairs=hues(head), FeetColors=hues(boots), Seconds=hues(vest), Heads=parts("HeadVisor" if n == "Swat" else "HeadHelmet"), HatShare=0., Tops=parts(top), Legs=parts("LegsCargo"), Feet=parts("FeetBoots"), TopColors=hues(shirt), LegsColors=hues(legs))
dress["Swat"] = uniform("Swat", "39425f", "4d5a80", "232842", "39425f"); dress["Army"] = uniform("Army", "6c7a4c", "8a9468", "565f3c", "6c7a4c", boots="4f3230")

# ---- the police, see PoliceData. The numbers of the crimes: Crash, BreakIn, Gunfire, Theft, Assault, Mugging, Robbery, Shooting, Killing, ShootPolice, KillPolice, Trespass. Fire: 0 never, 1 when they are shot at, 2 always
CRIMES = (("CAR CRASH", 5, 6.), ("BREAK-IN", 5, 20.), ("GUNFIRE", 5, 9.), ("STOLEN CAR", 10, 6.), ("ASSAULT", 10, 12.), ("MUGGING", 15, 20.), ("ROBBERY", 25, 30.), ("SHOOTING", 25, 12.), ("KILLING", 40, 1.), ("OFFICER UNDER FIRE", 40, 10.), ("OFFICER DOWN", 70, 1.), ("BREAK-IN AT THE STATION", 15, 30.))
# the boats come from the third star on, see zip below. points | patrols, vans, trucks, armour, seconds between | blocks, spikes, helicopter, it shoots | fire, arrests, rams | seconds until the star goes out inside and outside of the area, radius
STARS = ((10, 1, 0, 0, 0, 3., False, False, False, False, 0, True, False, 16., 7., 60.), (40, 3, 0, 0, 0, 3.5, False, False, False, False, 1, True, False, 22., 9., 80.), (90, 4, 0, 0, 0, 3.5, True, True, True, False, 1, True, True, 28., 12., 105.),
    (170, 3, 1, 0, 0, 4., True, True, True, False, 2, True, True, 34., 14., 125.), (280, 3, 2, 0, 0, 4., True, True, True, True, 2, False, True, 40., 16., 145.), (420, 2, 1, 2, 1, 4., True, True, True, True, 2, False, True, 46., 18., 165.))
police_rules = data_asset("Police/Rules", "PoliceData", overwrite=RESET, Crimes=("list", enc_objects([[k, t, float(v), a] for k, (t, v, a) in enumerate(CRIMES)])), Stars=("list", enc_objects([[float(r[0]), *r[1:10], b, *r[10:]] for r, b in zip(STARS, (0, 0, 1, 2, 2, 2))])))
force = lambda name, health, speed, *guns: temper(name, 0, (1., 1.), FIGHT, FIGHT, SHOUT, HONK, 99, ["STOP!"], Health=float(health), RunSpeed=speed, Strength=.8, FightSeconds=999., Resists=1., ArmedShare=1., Weapons=f_list([f_data("WeaponData", weapons[w]) for w in guns])); WORDS = lambda t: ("list", enc_list(t.split("|")))
def unit(name, title, car, ready, crew, clothes, mind, vest, reach, burst, pause, unsteady, hurry, calm, stop, search, **more): return data_asset(f"Police/{name}", "UnitData", overwrite=RESET, Title=title, Car=f_prefab(car_ids[car]), Ready=ready, Crew=crew, Wardrobe=f_data("WardrobeData", dress[clothes]), Temper=f_data("TemperData", mind), Vest=float(vest), Range=float(reach), Burst=burst, Pause=pause, Unsteady=float(unsteady), Hurry=float(hurry), Calm=float(calm), Stop=WORDS(stop), Search=WORDS(search), **more)
soldier = force("Soldier", 110, 6., "Rifle"); units = [
    unit("Patrol", "PATROL", "Patrol", 6, 2, "Police", force("Officer", 80, 6.1, "Pistol"), 0, 13, 1, 1.1, 7, 25, 9, "STOP! POLICE!|HANDS UP!|DON'T MOVE!|FREEZE!", "WHERE DID THEY GO?|CHECK THE YARDS!|SEEN ANYBODY?|KEEP LOOKING!"),
    unit("Swat", "SWAT", "Swat", 2, 4, "Swat", force("SWAT officer", 100, 5.9, "Smg", "Rifle", "Shotgun"), 60, 16, 4, 1.3, 6, 24, 9, "GO! GO! GO!|TARGET AHEAD!|DROP IT!", "CLEAR!|MOVE UP!|CHECK LEFT!"),
    unit("Army", "ARMY", "Army", 2, 6, "Army", soldier, 80, 19, 5, 1.2, 5, 21, 8, "OPEN FIRE!|CONTACT!|MOVE! MOVE!", "SECTOR CLEAR!|SPREAD OUT!|STAY SHARP!"),
    unit("Armour", "ARMOUR", "Armour", 1, 2, "Army", soldier, 80, 34, 5, 1.2, 5, 17, 7, "TARGET IN SIGHT!", "NOTHING HERE!", Mounted=f_data("WeaponData", weapons["Rifle"]), StaysInside=True, MountedEvery=.13)]
def person(name, **clothes):
    p = Prefab(f"People/{name}"); r = p.add(name, T3D(), layer("Person"), CharacterController3D=dict(radius=.3, height=1.8, center=dict(x=0, y=.9, z=0), maxSlope=45, stepHeight=.3, pushStrength=260, hasBody=True)); v = p.add("Visual", T3D(), parent=r)
    body = {n: f_comp(p.add(n, T3D(), parent=v, SkinnedMeshRenderer=dict(model=mesh(f"People/{m}"), material=mat("Swatch"), clip="Idle", speed=0.0, castShadows=True)), "SkinnedMeshRenderer") for n, m in (("Head", "HeadShort"), ("Top", "TopTee"), ("Legs", "LegsLong"), ("Feet", "FeetSneakers"))}
    p.script(r, "Walker", Body=f_comp(r, "CharacterController3D")); hand = f_comp(p.add("Hand", T3D(), parent=v, SkinnedMeshRenderer=dict(model=mesh("People/HoldPistol"), material=mat("Swatch"), clip="Idle", speed=0.0, castShadows=True)), "SkinnedMeshRenderer"); own = dict(Walker=f_comp(r, "Walker"), Look=f_comp(r, "PersonLook"))
    p.script(r, "PersonLook", Walker=own["Walker"], Visual=f_entity(v), Parts=f_component_list([tuple(b[1].split(":")) for b in (*body.values(), hand)]), Steps=name == "Player"); p.script(r, "PersonFall", **own, Health=f_comp(r, "PersonHealth")); p.script(r, "PersonHealth", **own, Fall=f_comp(r, "PersonFall"), Max=100., Recovery=4. if name == "Player" else 0., Bullets=.42 if name == "Player" else 1.); p.script(r, "Arms", **own, Health=f_comp(r, "PersonHealth"), Hand=hand); p.script(r, "Outfit", **body, **clothes); p.script(r, "Swimmer", **own, Arms=f_comp(r, "Arms")); return once(p)
player_person = person("Player", Data=f_data("OutfitData", hero)); townsperson = person("Townsperson"); places = {}
for k, w in dress.items(): p = Prefab(f"People/Standing{k}"); r = p.add(f"Standing{k}", T3D()); p.script(r, "StandingPlace", Wardrobe=f_data("WardrobeData", w), **({"Unit": f_data("UnitData", units[("Police", "Swat", "Army").index(k)])} if k in ("Police", "Swat", "Army") else {})); places[k] = once(p)

# ---- shops: what they sell. Kind: 0 food, 1 weapons, 2 clothes, 3 doctor
def shop(name, title, kind, hello, goods=(), till=(0, 0), **more): return data_asset(f"Shops/{name}", "ShopData", overwrite=RESET, Title=title, Kind=kind, Hello=hello, Goods=("list", enc_objects([list(g) for g in goods])), TillLeast=till[0], TillMost=till[1], **more)
SNACKS = (("CHIPS", 3, 8.), ("SODA", 4, 10.), ("SANDWICH", 9, 30.), ("FIRST AID", 45, 100.)); SHOPS = dict(
    GunShop=shop("BigIron", "BIG IRON", 1, "NO REFUNDS. NO QUESTIONS.", till=(180, 420), Weapons=f_list([f_data("WeaponData", weapons[w]) for w in ("Bat", "Knife", "Pistol", "Revolver", "Smg", "Shotgun", "Rifle")]), VestPrice=300),
    Boutique=shop("Threads", "THREADS", 2, "THAT SHIRT? BRAVE.", till=(120, 300), Wardrobes=f_list([f_data("WardrobeData", dress[w]) for w in ("Street", "Beach", "Office")])), MiniMart=shop("CornerMart", "CORNER MART", 0, "OPEN ALL NIGHT.", SNACKS, (60, 190)), Market=shop("FreshKey", "FRESH KEY", 0, "FISH IS ON SALE!", (("ORANGES", 5, 15.), ("BREAD", 4, 12.), ("FISH", 14, 45.), ("FIRST AID", 40, 100.)), (150, 380)),
    Diner=shop("Pelican", "PELICAN DINER", 0, "COFFEE'S FRESH, HON.", (("COFFEE", 3, 8.), ("KEY LIME PIE", 7, 22.), ("PANCAKES", 11, 40.), ("SHRIMP PLATE", 22, 100.)), (70, 210)), Burger=shop("HotBun", "HOT BUN", 0, "WELCOME TO HOT BUN!", (("FRIES", 4, 12.), ("SHAKE", 5, 15.), ("HOT BUN", 9, 35.), ("DOUBLE BUN", 15, 65.)), (60, 170)),
    Kiosk=shop("Kiosk", "ICE & SNACKS", 0, "WHAT WILL IT BE?", (("ICE CREAM", 4, 12.), ("SODA", 4, 10.), ("HOT DOG", 7, 25.))), Clinic=shop("Clinic", "CLINIC", 3, "PATCHED UP IN A MINUTE.", (("PATCH ME UP", 80, 100.),))); DOOR_SHOPS = dict(Kiosk=(0, 2.6), Clinic=(0, 8.4))
things_of_the_town()

# ---- the pieces of the town: placement only
data_asset("Town", "TownData", overwrite=True, Columns=plan.NX, Rows=plan.NZ, Size=plan.PIECE, Corner=f_vec(plan.X0, plan.Z0), Open=("list", enc_list([i + j * plan.NX for i, j in sorted(plan.OPEN)])), Districts=("list", enc_objects([[n, *map(float, b.bounds)] for n, b in plan.DISTRICTS])), Highway=("list", enc_list([tuple(round(float(v), 2) for v in p) for p in plan.H.p[::5]])), Landmarks=("list", enc_objects(plan.landmarks())), Homes=("list", enc_objects(plan.safe_houses())), Signs=("list", enc_objects(plan.signs())), Ground=("list", enc_list(plan.soil()))); names = []; seen = {k: 0 for k in kinds.TURNS}
for t in plan.things:
    if t["kind"] in seen: n = t["kind"]; t["kind"] = kinds.TURNS[n][seen[n] % len(kinds.TURNS[n])]; seen[n] += 1
for i, j, _ in plan.pieces():
    if (i, j) in plan.OPEN: continue
    tag = f"{i}_{j}"; s = Scene(f"Piece_{tag}", "Scenes/Pieces"); names.append(s.name); x, z = plan.X0 + (i + .5) * plan.PIECE, plan.Z0 + (j + .5) * plan.PIECE; has = lambda n: (ASSETS / f"Models/Ground/{n}_{tag}.glb").exists()
    if has("Ground"): s.add("Ground", T3D(x, 0, z), visual(f"Ground/Ground_{tag}", shadows=False), layer("World"), MeshCollider3D=dict(useMeshRenderer=False, customMesh=mesh(f"Ground/Solid_{tag}"), friction=.6))
    if has("Shore"): s.add("Shore", T3D(x, 0, z), visual(f"Ground/Shore_{tag}", "Shore", shadows=False))
    if has("Extras"): s.add("Grass and wires", T3D(x, 0, z), visual(f"Ground/Extras_{tag}", shadows=False))
    groups = {}
    for t in plan.things:
        if plan.piece_of(t["x"], t["z"]) != (i, j): continue
        k = t["kind"]; g = "Buildings" if k in kinds.TOWN or k in kinds.SHAPED else "Plants" if k.startswith(kinds.GREEN) else "Street"; o = {"Transform3D.posX": t["x"], "Transform3D.posZ": t["z"]}
        if g not in groups: groups[g] = s.add(g, T3D())
        if t["yaw"]: o["Transform3D.rotY"] = t["yaw"]
        y = plan.ground_at(t)
        if y: o["Transform3D.posY"] = round(y, 3)
        s.instance(ids[k], k, groups[g], o, {"1002": {f"MeshRenderer.color.{a}": rgba("#" + t["color"])[a] for a in "rgb"}} if t["color"] else None)
    standing = [p for p in plan.people if plan.piece_of(p["x"], p["z"]) == (i, j)]; g = s.add("People", T3D()) if standing else None
    for p in standing: s.instance(places[p["kind"]], "Standing" + p["kind"], g, {"Transform3D.posX": p["x"], "Transform3D.posY": round(plan.height(p["x"], p["z"]) + .05, 3), "Transform3D.posZ": p["z"], "Transform3D.rotY": p["yaw"]})
    s.save()

CAR_KINDS = cars.PARKED; data_asset("ParkedCars", "ParkedData", overwrite=True, Cars=("list", enc_objects([[CAR_KINDS.index(c["kind"]), round(float(c["x"]), 2), round(float(c["z"]), 2), float(c["yaw"]), *(rgba("#" + c["color"])[a] for a in "rgb"), float(c.get("y", 0.))] for c in plan.cars])))

# ---- lanes, places to park, footpaths
if bad := net.check(): sys.exit("\n".join(bad))
roads, paths = net.tables(); rows = lambda t: ("list", enc_objects(t))
road_data = data_asset("Roads", "RoadNet", overwrite=True, Points=("list", enc_list(roads["Points"])), Lanes=rows(roads["Lanes"]), Next=("list", enc_list(roads["Next"])), Conflicts=rows(roads["Conflicts"]), Spots=rows(roads["Spots"]), Zebras=rows(roads["Zebras"]), Crossed=rows(roads["Crossed"]), Steps=("list", enc_list(roads["Steps"])))
path_data = data_asset("Paths", "PathNet", overwrite=True, Nodes=("list", enc_list(paths["Nodes"])), Edges=rows(paths["Edges"]), Places=rows(paths["Places"]))

# ---- conversations: the mood, the text, what the player has to do (TalkWait) and where. Written once; after that the files are the ones to change
CALM, HAPPY, ANGRY, WORRIED = range(4); NOTHING, WALK, RUN, GET_IN, DRIVE_, HANDBRAKE, ARRIVE, GET_OUT = range(8); yard = plan.H.at(plan.GARAGE + 9, plan.WALK1 + 12)[0]
nell = data_asset("Speakers/Nell", "SpeakerData", overwrite=RESET, Name="NELL", Faces=("list", enc_list(FACES["Nell"])), Voice="Talk")
def talk(name, who, *lines, **more): return data_asset(f"Talks/{name}", "TalkData", overwrite=RESET, Id=name, Speaker=who, Lines=rows([[m, t, w, *(p or (0., 0., 7.))] for m, t, w, p in ((*l, NOTHING, None)[:4] if len(l) == 2 else (*l, None)[:4] for l in lines)]), **more)
welcome = talk("Welcome", nell, (HAPPY, "Morning! Nell here, from the garage. So you're the new one in town."), (CALM, "Let's see if you can stand up straight. Walk a bit with W A S D.", WALK), (CALM, "In a hurry? Hold SHIFT and run.", RUN), (HAPPY, "Good. Now find yourself a car. Go up to a door and press E.", GET_IN),
    (CALM, "W is gas, S is brake, A and D steer. Get it rolling.", DRIVE_), (HAPPY, "SPACE pulls the handbrake. Try it in a corner!", HANDBRAKE), (CALM, "Bring it over to my garage, south of the highway. Just follow the pink arrow.", ARRIVE, (round(float(yard[0]), 1), round(float(yard[1]), 1), 9.)), (HAPPY, "There you are! Nice car. I won't ask where you got it."), (CALM, "Come back when you need work. Until then: the Keys are all yours."))
theft = talk("Theft", nell, (WORRIED, "Did you just pull somebody out of their own car?!"), (ANGRY, "People remember a face. And a car. Next time make sure nobody is looking."))

hints = talk("Hints", nell, (HAPPY, "Me again! Lost already? M opens the map. Click on it and follow the orange line."), (CALM, "Short of cash? Shopkeepers get very generous when you point something at them. You didn't hear that from me."), (CALM, "Sleep in a bed of your own and the day is saved. The room at the motel is yours."), (HAPPY, "And my booth sprays any car in a color nobody remembers. Drive right in."))
# ---- the scene that stays: player, cars, light, camera, interface
s = Scene("Town"); s.add("Sea", dict(Transform3D=dict(posX=0, posY=plan.SEA - .02, posZ=plan.Z0 + plan.NZ * plan.PIECE / 2, rotX=0, rotY=0, rotZ=0, scaleX=1700, scaleY=1, scaleZ=1200)), MeshRenderer=dict(mesh=2, material=mat("Sea"), castShadows=False))
s.add("Floor for swimmers", T3D(0, plan.SEA - .75, plan.Z0 + plan.NZ * plan.PIECE / 2), box(1700, 1, 1200, 0, -.5), layer("Water"))
sun = s.add("Sun", T3D(0, 40, 0, -42, -23.7), DirectionalLight=dict(color=rgba("#FFFF9C"), intensity=1.0, ambient=rgba("#9593E4"), castShadows=True, angularSize=0.0))
pic = s.add("Picture", rect(size=(1920, 1080)), Image=dict(**rgba("#FFFFFF"), sortOrder=-100, materialAsset=mat("Picture")))
cam = s.add("Camera", T3D(-20, 40, 100, -30, 45), Camera3D=dict(projection=1, orthoSize=20, near=1, far=150, background=1, clearColor=rgba("#2B9FA0"), skyAmbient=0.0), PostProcessing2D=dict(customEffects=[mat("PixelLook")]))
s.script(cam, "PixelCamera", View=f_comp(cam, "Camera3D"), Picture=f_entity(pic), Look=f_material(mat("PixelLook")), Surfaces=f_list([f_material(mat(n)) for n in ("Swatch", "Cover")]), Patterns=f_list([f_material(mat(n)) for n in ("Sea", "Shore", "Puff")])); s.script(cam, "CameraFollow", View=f_comp(cam, "PixelCamera")); s.script(cam, "Veils", View=f_comp(cam, "PixelCamera"), Solid=f_material(mat("Cover")))
marks = s.add("Tyre marks", T3D(), visual("Props/Cone", "TyreMark", shadows=False)); s.script(marks, "TyreMarks"); stains = []
for n, y in (("Soot", .034), ("Blood", .042)): e = s.add(n, T3D(), visual("Props/Cone", n, shadows=False)); s.script(e, "Stains", Height=y); stains.append(f_comp(e, "Stains"))
lines = s.add("Tracers", T3D(), visual("Props/Cone", "Tracer", shadows=False)); s.script(lines, "Tracers"); fx = s.add("Effects"); air = s.add("Puffs", T3D(), visual("Props/Cone", "Puff", shadows=False)); s.script(air, "Puffs"); s.script(fx, "Effects", List=f_list([f_data("EffectData", g) for g in EFFECTS.values()]), Soot=stains[0], Blood=stains[1])
guns = s.add("Weapons", T3D()); s.script(guns, "Armoury", Weapons=f_list([f_data("WeaponData", w) for w in weapons.values()]), Pickup=f_prefab(lying["Pistol"]))
for n, x, z in plan.weapons(): s.instance(lying[n], n, guns, {"Transform3D.posX": x, "Transform3D.posY": .03, "Transform3D.posZ": z})
at, _ = plan.H.at(plan.DINER + 5, -plan.WALK1 - 14.5); me = s.instance(player_person, "Player's person", None, {"Transform3D.posX": round(float(at[0]), 2), "Transform3D.posY": .05, "Transform3D.posZ": round(float(at[1]), 2)})
player = s.add("Player"); follow = f_comp(cam, "CameraFollow"); s.script(player, "Player", Person=f_comp(me, "Walker"), Look=f_comp(me, "PersonLook"), Fall=f_comp(me, "PersonFall"), Health=f_comp(me, "PersonHealth"), Arms=f_comp(me, "Arms"), Entry=f_comp(player, "PlayerEntry"), View=follow, Clothes=f_comp(me, "Outfit")); s.script(player, "PlayerEntry", Player=f_comp(player, "Player")); s.script(player, "PlayerOnFoot", Player=f_comp(player, "Player")); s.script(player, "PlayerDriver", Player=f_comp(player, "Player")); s.script(player, "PlayerArms", Player=f_comp(player, "Player"), Crosshairs=f_list([f_texture(c) for c in ICONS["Cursors"]])); s.script(player, "PlayerFate", Player=f_comp(player, "Player")); s.script(player, "PlayerTrail", Player=f_comp(player, "Player"))
s.script(player, "Wallet"); s.script(player, "Holdup", Player=f_comp(player, "Player")); s.script(player, "Rest", Player=f_comp(player, "Player")); cash = Prefab("Props/Cash"); r = cash.add("Cash", T3D()); v = cash.add("Visual", T3D(s=1.5), visual("Props/Cash"), parent=r); cash.script(r, "CashPickup", Visual=f_entity(v)); drops = s.add("Cash"); s.script(drops, "CashDrops", Notes=f_prefab(once(cash))); saves = s.add("Saved game"); s.script(saves, "SaveGame", Player=f_comp(player, "Player"))
loader = s.add("Town loader"); s.script(loader, "TownLoader", Town=f_data("TownData", gid("data", "Town")), View=follow); parked = s.add("Parked cars"); s.script(parked, "ParkedCars", Data=f_data("ParkedData", gid("data", "ParkedCars")), Kinds=("list", enc_list([f"prefab:{car_ids[k]}" for k in CAR_KINDS]), {"itemType": "entity"}))
streets = s.add("Traffic"); s.script(streets, "RoadMap", Net=f_data("RoadNet", road_data)); s.script(streets, "Signals"); s.script(streets, "Traffic", Kinds=("list", enc_list([f"prefab:{car_ids[k]}" for k in cars.TRAFFIC]), {"itemType": "entity"}), Paints=hues("f3eee0 e8553f 3f74c4 2f9c97 edb53d 9a9499 3b3c57 e58f9b 7a5a8c 4e9a52 c96f25"), Patrol=f_prefab(car_ids["Patrol"]))
folk = s.add("Town people"); s.script(folk, "PathMap", Net=f_data("PathNet", path_data)); s.script(folk, "TownPeople", Person=f_prefab(townsperson), Wardrobes=f_list([f_data("WardrobeData", dress[w]) for w in ("Street", "Beach", "Office")]), Tempers=f_list([f_data("TemperData", t) for t in tempers]), Uniforms=f_list([f_data("WardrobeData", dress[w]) for w in ("Police", "Swat", "Army")])); sounds = s.add("Sounds"); s.script(sounds, "Sfx", Clips=("list", enc_list([gid("audio", f.stem) for f in sorted((ASSETS / "Audio").glob("*.wav")) if not f.stem.endswith("Loop")]), {"itemType": "audio"}))
# ---- the police
strip = Prefab("Police/Spikes"); r = strip.add("Spikes", T3D()); strip.add("Visual", T3D(), visual("Police/Spikes"), parent=r); strip.script(r, "SpikeStrip"); strip = once(strip)
fly = Prefab("Police/Helicopter"); r = fly.add("Helicopter", T3D()); v = fly.add("Visual", T3D(), visual("Police/Helicopter"), parent=r, disabled=True); blades = fly.add("Rotor", T3D(0, 3.14, .1), visual("Police/Rotor"), parent=v); small = fly.add("Tail rotor", T3D(.1, 2.5, 6.4), visual("Police/TailRotor"), parent=v); beam = fly.add("Search lamp", T3D(0, .06, 0), visual("Police/Beam", shadows=False), parent=r, disabled=True); hum = fly.add("Sound", T3D(), parent=r, AudioSource=dict(clipAsset=gid("audio", "HelicopterLoop"), loop=True, volume=0.0))
fly.script(r, "PoliceHelicopter", Visual=f_entity(v), Rotor=f_entity(blades), Tail=f_entity(small), Lamp=f_entity(beam), Sound=f_comp(hum, "AudioSource"), Gun=f_data("WeaponData", weapons["Rifle"]), Smoke=f_data("EffectData", EFFECTS["Soot"]), Flames=f_data("EffectData", EFFECTS["Flames"])); fly = once(fly)
law = s.add("Police"); s.script(law, "Wanted", Rules=f_data("PoliceData", police_rules)); s.script(law, "Dispatch", Units=f_list([f_data("UnitData", u) for u in units])); s.script(law, "Handcuffs", Player=f_comp(player, "Player")); s.script(law, "RoadBlocks", Spikes=f_prefab(strip))
s.script(law, "PoliceBoats", Boat=f_prefab(car_ids["PoliceBoat"]), Gun=f_data("WeaponData", weapons["Smg"])); wails = [(s.add(f"Siren {k}", parent=law, AudioSource=dict(clipAsset=gid("audio", "SirenLoop"), loop=True, volume=0.0)), "AudioSource") for k in (1, 2)]; s.script(law, "Sirens", Voices=f_component_list(wails)); s.instance(fly, "Helicopter", law)
sx, sz = 260., -83.5                                                              # the station: behind the desk, the rooms to the left and right of the hall, cars in the yard
roof = s.add("Roof of the station", T3D(sx, 8.3, sz), parent=law); s.script(roof, "ForbiddenPlace", Size=f_vec(34., 20.), Stars=2, After=4.)
for n, x, z, w, d, stars, more in (("Behind the desk", sx, sz - 5.2, 33.6, 9.2, 1, {}), ("Lockers", sx - 12.05, sz + 4.55, 9.7, 10.3, 1, {}), ("Meeting room", sx + 12.05, sz + 4.55, 9.7, 10.3, 1, {}), ("Yard of the station", 260., -118.5, 68., 41., 2, dict(OnlyCars=True, After=.6)), ("Army base", -523., -210., 150., 252., 4, dict(After=3., Name="THE ARMY BASE"))): e = s.add(n, T3D(x, 0, z), parent=law); s.script(e, "ForbiddenPlace", Size=f_vec(w, d), Stars=stars, **more)
coast = s.add("Coast"); loops = [(s.add(n, parent=coast, AudioSource=dict(clipAsset=gid("audio", n + "Loop"), loop=True, volume=0.0)), "AudioSource") for n in ("Sea", "Birds")]; s.script(coast, "Ambience", Loops=f_component_list(loops), Volumes=f_list([f_float(.16), f_float(.1)]))
air = s.add("Weather"); wet = s.add("Rain", parent=air, AudioSource=dict(clipAsset=gid("audio", "RainLoop"), loop=True, volume=0.0)); s.script(air, "Weather", View=f_comp(cam, "PixelCamera"), Sun=f_comp(sun, "DirectionalLight"), Rain=f_comp(wet, "AudioSource"))
songs = [data_asset(f"Songs/{n}", "SongData", overwrite=RESET, Title=title, Clip=f_audio(gid("music", n)), Place=place, Volume=v) for n, title, place, v in (("Shoreline", "Shoreline", 0, .5), ("Taillights", "Taillights", 1, .62), ("Boardwalk", "Boardwalk", 1, .6), ("HotPursuit", "Hot Pursuit", 2, .66))]
band = s.add("Music"); decks = [(s.add(n, parent=band, AudioSource=dict(loop=True, volume=0.0)), "AudioSource") for n in ("On foot", "Radio", "Trouble")]; s.script(band, "Mix"); s.script(band, "Music", Player=f_comp(player, "Player"), Songs=f_list([f_data("SongData", x) for x in songs]), Players=f_component_list(decks))
story = s.add("Story"); s.script(story, "Talks", Player=f_comp(player, "Player")); s.script(story, "FirstSteps", Talks=f_comp(story, "Talks"), Entry=f_comp(player, "PlayerEntry"), Welcome=f_data("TalkData", welcome), Theft=f_data("TalkData", theft))
stand = s.add("Changing room", T3D(0, 400, 0)); stage = s.add("Stage", T3D(), parent=stand, disabled=True); doll = s.add("Doll", T3D(), parent=stage); worn = {n: f_comp(s.add(n, T3D(), parent=doll, SkinnedMeshRenderer=dict(model=mesh(f"People/{m}"), material=mat("Swatch"), clip="Idle", speed=1.0, castShadows=False)), "SkinnedMeshRenderer") for n, m in (("Head", "HeadShort"), ("Top", "TopTee"), ("Legs", "LegsLong"), ("Feet", "FeetSneakers"))}
s.script(stand, "Outfit", **worn); glass = s.add("Mirror", T3D(0, 3.72, 7.6, -20), parent=stage, Camera3D=dict(projection=1, orthoSize=1.12, near=1, far=20, background=1, clearColor=rgba("#3B3670"), skyAmbient=0.0), PostProcessing2D=dict(customEffects=[mat("DollLook")]))
s.script(stand, "ChangingRoom", Stage=f_entity(stage), Doll=f_entity(doll), Clothes=f_comp(stand, "Outfit"), View=f_comp(glass, "Camera3D"))
face = s.add("Interface"); s.script(face, "Screens", Hints=f_data("TalkData", hints), Player=f_comp(player, "Player"), Art=f_data("UiArt", data_asset("InterfaceArt", "UiArt", overwrite=RESET or "--scene" in sys.argv, Font=("ulong", FONT), Next=NEXT, Heart=ICONS["Heart"], Aim=ICONS["Aim"], Arrows=("list", enc_list(ARROWS))))); once(s)
p = PROJECT / "project.json"; d = json.loads(p.read_text(encoding="utf8"))
d.update(startupScene="Town", lastOpenedScene="Town", buildScenes=["Town", *names], productName="Sunburn Keys", uiScaleMode="Fit", physicsTickRate=60); full, person_, water_ = (1 << 64) - 1, 1 << LAYERS.index("Person"), 1 << LAYERS.index("Water"); d["physicsLayers"] = dict(names=list(LAYERS), visibleCount=len(LAYERS), collisionMasks=[person_ if n == "Water" else full if n == "Person" else full & ~water_ for n in LAYERS])      # the floor of the sea carries swimmers and nothing else
d["graphics"] = dict(renderScale=1, upscaleFilter="Point", postProcessingEnabled=True, postProcessingQuality="High", particleQuality="High", shadowQuality="High", shadowDistance=125, shadowCascades=1, maxLights=64, exposure=1.0, toneMapping="None", ambientOcclusion="Off", screenSpaceReflections="Off", hdrSceneColor=False, softShadows="Off", volumetricFog="Off", indirectDiffuse="Off", textureQuality="Full", anisotropicFiltering="Off", antiAliasing="Off")
write_json(p, d); print(len(names), "pieces,", len(plan.things), "things,", len(plan.cars), "cars")
