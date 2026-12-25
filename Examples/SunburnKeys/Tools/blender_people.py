"""People: one skeleton with its clips (CLIPS below), and clothes in parts that all hang on it. Heads (with hair or hat), tops, legs and feet can be combined freely.
A part takes its main colour from the renderer ("paint"), a second one for prints and hair ("two") and the skin ("skin"). Looks to +Y.
A new piece of clothing is one more function here, added to PARTS. blender --background --python Tools/blender_people.py"""
import sys; sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))
from pix import *
import weapons
FPS = 24; SIDES = ((-1, "L"), (1, "R"))
BONES = dict(Hips=((0, 0, .82), (0, 0, 1.0), None), Chest=((0, 0, 1.0), (0, 0, 1.42), "Hips"), Head=((0, 0, 1.42), (0, 0, 1.9), "Chest"))
for s, n in SIDES:
    BONES |= {f"Arm{n}": ((s * .32, 0, 1.36), (s * .34, 0, 1.08), "Chest"), f"Hand{n}": ((s * .34, 0, 1.08), (s * .35, 0, .8), f"Arm{n}"), f"Leg{n}": ((s * .125, 0, .84), (s * .125, 0, .46), "Hips"), f"Foot{n}": ((s * .125, 0, .46), (s * .125, 0, .06), f"Leg{n}")}
class Wear(dict):
    """Bone -> model of what hangs on it."""
    def __missing__(self, bone): self[bone] = P(); return self[bone]

# ---- heads
def face(w, shades=False):
    d = w["Head"]; d.b(0, 0, 1.42, .16, .16, .08, "skin_d"); d.b(0, .01, 1.48, .36, .36, .34, "skin", "skin")
    if shades: d.b(0, .195, 1.62, .34, .03, .08, "shades")
    else: [d.b(s * .09, .195, 1.61, .075, .03, .085, "shades") for s in (-1, 1)]
def hair(w, c="paint", back=.26): d = w["Head"]; d.b(0, -.17, 1.74 - back, .42, .14, back, c); [d.b(s * .195, -.04, 1.6, .05, .24, .14, c) for s in (-1, 1)]; return d
def head_short(): w = Wear(); face(w, True); d = hair(w); d.b(0, -.03, 1.72, .42, .42, .17, "paint"); d.b(0, .16, 1.71, .36, .1, .08, "paint"); return w
def head_long(): w = Wear(); face(w); d = hair(w, back=.44); d.b(0, -.02, 1.72, .44, .44, .17, "paint"); [d.b(s * .2, -.06, 1.36, .07, .24, .4, "paint") for s in (-1, 1)]; d.b(0, -.2, 1.26, .36, .1, .2, "paint_d"); return w
def head_bun(): w = Wear(); face(w); d = hair(w); d.b(0, -.02, 1.72, .42, .42, .13, "paint"); d.b(0, -.12, 1.84, .2, .2, .16, "paint", "paint_l"); return w
def head_afro(): w = Wear(); face(w); d = w["Head"]; d.frustum(-.24, .24, -.27, .16, 1.56, -.32, .32, -.32, .24, 1.74, "paint"); d.frustum(-.32, .32, -.32, .24, 1.74, -.22, .22, -.22, .15, 1.98, "paint"); return w
def head_bald(): w = Wear(); face(w, True); d = w["Head"]; d.frustum(-.18, .18, -.17, .19, 1.82, -.13, .13, -.12, .13, 1.88, "skin", "skin_l"); d.b(0, .17, 1.48, .37, .08, .1, "paint"); return w
def head_cap(): w = Wear(); face(w); d = hair(w, "two"); d.b(0, -.02, 1.72, .43, .43, .14, "paint"); d.b(0, .28, 1.71, .34, .22, .05, "paint_d"); d.b(0, .2, 1.76, .14, .02, .08, "white"); return w
def head_straw(): w = Wear(); face(w, True); d = hair(w, "two"); d.disc(0, 0, 1.72, .46, .05, "paint", "paint", 10); d.b(0, 0, 1.77, .42, .42, .1, "sole"); d.frustum(-.2, .2, -.2, .2, 1.87, -.16, .16, -.16, .16, 1.98, "paint", "paint_l"); return w
def head_helmet(): w = Wear(); face(w); d = w["Head"]; d.b(0, -.02, 1.68, .48, .5, .12, "paint_d"); d.frustum(-.24, .24, -.27, .23, 1.8, -.17, .17, -.19, .16, 1.94, "paint", "paint_l"); d.b(0, .22, 1.76, .4, .06, .1, "ink"); d.b(0, .25, 1.78, .3, .03, .06, "glass_l"); [d.b(s * .2, .02, 1.46, .03, .06, .24, "ink") for s in (-1, 1)]; return w
def head_visor(): w = Wear(); d = w["Head"]; d.b(0, 0, 1.44, .38, .38, .3, "ink"); d.b(0, .19, 1.6, .3, .03, .08, "skin"); d.b(0, -.02, 1.7, .46, .46, .1, "paint_d"); d.frustum(-.23, .23, -.25, .22, 1.8, -.16, .16, -.18, .15, 1.93, "paint", "paint_l"); d.b(0, .22, 1.58, .36, .05, .16, "glass"); d.b(-.08, .25, 1.64, .1, .02, .07, "glass_l"); [d.b(s * .22, 0, 1.56, .06, .16, .16, "paint_x") for s in (-1, 1)]; return w
# ---- tops
def trunk(w, c="paint", low=1.0): m = w["Chest"]; m.frustum(-.24, .24, -.15, .15, low, -.3, .3, -.17, .17, 1.38, c); m.frustum(-.3, .3, -.17, .17, 1.38, -.2, .2, -.12, .12, 1.45, c, c); return m
def arms(w, upper, lower):
    for s, n in SIDES:
        a, h = w[f"Arm{n}"], w[f"Hand{n}"]; a.b(s * .36, 0, 1.12, .15, .19, .28, upper); a.b(s * .355, 0, 1.03, .12, .14, .1, lower); h.b(s * .355, 0, .86, .115 if lower == "skin" else .14, .13 if lower == "skin" else .16, .23, lower); h.b(s * .355, .01, .74, .13, .15, .13, "skin_d")
def top_tee(): w = Wear(); trunk(w); arms(w, "paint", "skin"); return w
def top_print(): w = Wear(); m = trunk(w); arms(w, "paint", "skin"); [m.b(x, y, z, .1, .02, .1, "two") for x, y, z in ((-.15, .165, 1.26), (.12, .17, 1.3), (-.03, .155, 1.12), (.17, .155, 1.1), (-.15, -.165, 1.3), (.1, -.165, 1.2), (-.08, -.155, 1.08), (.02, -.17, 1.32))]; [w[f"Arm{n}"].b(s * .437, 0, 1.22, .02, .1, .1, "two") for s, n in SIDES]; return w
def top_open(): w = Wear(); m = trunk(w); arms(w, "paint", "skin"); m.b(0, .165, 1.02, .15, .03, .38, "two"); return w
def top_stripes(): w = Wear(); m = trunk(w); arms(w, "paint", "skin"); [m.b(0, 0, z, .52 + (z - 1.) * .28, .325 + (z - 1.) * .1, .11, "two") for z in (1.04, 1.24)]; return w
def top_tank(): w = Wear(); trunk(w); arms(w, "skin", "skin"); return w
def top_hoodie(): w = Wear(); m = trunk(w, low=.96); arms(w, "paint", "paint"); m.b(0, -.19, 1.3, .3, .1, .16, "paint_d"); m.b(0, .16, 1.04, .26, .03, .12, "paint_d"); return w
def top_suit(): w = Wear(); m = trunk(w, low=.92); arms(w, "paint", "paint"); m.b(0, .165, 1.1, .14, .03, .3, "white"); m.b(0, .18, 1.12, .06, .02, .27, "two"); return w
def top_dress(): w = Wear(); trunk(w); arms(w, "skin", "skin"); w["Hips"].frustum(-.34, .34, -.27, .27, .52, -.24, .24, -.16, .16, 1.02, "paint"); w["Hips"].b(0, 0, .99, .5, .33, .06, "two"); return w
def top_vest(): w = Wear(); m = trunk(w, low=.95); arms(w, "paint", "paint_d"); m.frustum(-.27, .27, -.2, .2, .98, -.31, .31, -.22, .22, 1.36, "two", "two_d"); [m.b(x, .215, 1.02, .13, .06, .15, "two_d") for x in (-.16, 0, .16)]; m.b(0, -.22, 1.2, .4, .02, .1, "white"); m.b(.17, .215, 1.24, .1, .04, .1, "two_x"); [w[f"Arm{n}"].b(s * .37, 0, 1.33, .17, .22, .09, "two_d") for s, n in SIDES]; return w
# ---- legs
def hips(w, c="paint"): h = w["Hips"]; h.frustum(-.23, .23, -.15, .15, .78, -.24, .24, -.15, .15, 1.0, c); h.b(0, 0, .96, .49, .315, .06, "sole")
def shanks(w, thigh, shin, slim=False): [(w[f"Leg{n}"].b(s * .125, 0, .44, .17 if slim else .2, .2 if slim else .24, .42, thigh), w[f"Foot{n}"].b(s * .125, 0, .1, .15 if shin == "skin" else .18, .17 if shin == "skin" else .21, .38, shin)) for s, n in SIDES]
def legs_long(): w = Wear(); hips(w); shanks(w, "paint", "paint_d"); return w
def legs_short(): w = Wear(); hips(w); shanks(w, "paint", "skin"); return w
def legs_cargo(): w = Wear(); hips(w); shanks(w, "paint", "paint_d"); [w[f"Leg{n}"].b(s * .24, 0, .52, .05, .16, .16, "paint_d") for s, n in SIDES]; return w
def legs_bare(): w = Wear(); shanks(w, "skin", "skin", True); w["Hips"].b(0, 0, .78, .42, .28, .2, "paint"); return w
def legs_skirt(): w = Wear(); shanks(w, "skin", "skin", True); w["Hips"].frustum(-.31, .31, -.25, .25, .6, -.24, .24, -.155, .155, 1.02, "paint"); w["Hips"].b(0, 0, .97, .5, .32, .05, "paint_d"); return w
# ---- feet
def shoes(w, c, sole="sole", high=.13): [(w[f"Foot{n}"].b(s * .125, .05, 0, .2, .36, high, c), w[f"Foot{n}"].b(s * .125, .05, 0, .21, .37, .045, sole)) for s, n in SIDES]; return w
def feet_sneakers(): return shoes(Wear(), "paint", "shoe")
def feet_boots(): w = shoes(Wear(), "paint", "shades"); [w[f"Foot{n}"].b(s * .125, 0, .1, .21, .24, .2, "paint_d") for s, n in SIDES]; return w
def feet_sandals(): w = shoes(Wear(), "skin", "paint_x", .1); [w[f"Foot{n}"].b(s * .125, .09, .08, .21, .08, .04, "paint") for s, n in SIDES]; return w
PARTS = dict(HeadShort=head_short, HeadLong=head_long, HeadBun=head_bun, HeadAfro=head_afro, HeadBald=head_bald, HeadCap=head_cap, HeadStraw=head_straw, HeadHelmet=head_helmet, HeadVisor=head_visor, TopTee=top_tee, TopPrint=top_print, TopOpen=top_open, TopStripes=top_stripes, TopTank=top_tank, TopHoodie=top_hoodie, TopSuit=top_suit, TopDress=top_dress, TopVest=top_vest,
    LegsLong=legs_long, LegsShort=legs_short, LegsCargo=legs_cargo, LegsBare=legs_bare, LegsSkirt=legs_skirt, FeetSneakers=feet_sneakers, FeetBoots=feet_boots, FeetSandals=feet_sandals)

def held(name):
    w = Wear(); m = w["HandR"]; m.at = Matrix.Translation((.355, .02, .78)) @ Matrix.Rotation(math.radians(weapons.HOLD.get(name, -90)), 4, "X"); weapons.SHAPES[name](m); m.at = Matrix(); return w
PARTS |= {f"Hold{n}": (lambda n=n: held(n)) for n in weapons.SHAPES}                  # what is in the hand hangs on the skeleton like clothes

def skeleton():
    a = bpy.data.objects.new("Person", bpy.data.armatures.new("Rig")); bpy.context.collection.objects.link(a); bpy.context.view_layer.objects.active = a; bpy.ops.object.mode_set(mode="EDIT")
    for n, (h, t, up) in BONES.items(): b = a.data.edit_bones.new(n); b.head, b.tail = h, t; b.roll = 0; b.parent = a.data.edit_bones.get(up) if up else None
    bpy.ops.object.mode_set(mode="OBJECT"); return a
def skin(rig, name, wear):
    objs = []
    for n, m in wear.items(): o = m.object(n); g = o.vertex_groups.new(name=n); g.add(range(len(o.data.vertices)), 1., "REPLACE"); objs.append(o)
    body = join(objs, name); body.parent = rig; body.modifiers.new("Rig", "ARMATURE").object = rig; return body
def pose(rig, frame, up=0., turns=None, lean=0.):
    """turns: bone -> degrees around x (forward is positive), or (x, z) with a turn to the left on top."""
    for b in rig.pose.bones:
        t = (turns or {}).get(b.name, 0.); x, z = t if isinstance(t, tuple) else (t, 0.); b.rotation_mode = "XYZ"; world = Matrix.Rotation(math.radians(z), 3, "Z") @ Matrix.Rotation(math.radians(x + (lean if b.name == "Chest" else 0.)), 3, "X"); rest = b.bone.matrix_local.to_3x3(); b.rotation_euler = (rest.inverted() @ world @ rest).to_euler("XYZ"); b.keyframe_insert("rotation_euler", frame=frame)
        if b.name == "Hips": b.location = rest.inverted() @ V((0, 0, up)); b.keyframe_insert("location", frame=frame)
def clip(rig, name, length, steps, f):
    rig.animation_data_create(); act = bpy.data.actions.new(name); rig.animation_data.action = act
    for k in range(steps + 1): pose(rig, round(k * length * FPS / steps) + 1, **f(TAU * k / steps))
    act.use_fake_user = True; t = rig.animation_data.nla_tracks.new(); t.name = name; s = t.strips.new(name, 1, act); s.name = name; t.mute = True; rig.animation_data.action = None
def stride(leg, knee, arm, elbow, bounce, lean):
    def f(a):
        s, c = math.sin(a), math.cos(a); t = dict(LegL=leg * s, LegR=-leg * s, FootL=-knee * max(0., c) - 4, FootR=-knee * max(0., -c) - 4, ArmL=-arm * s, ArmR=arm * s, HandL=elbow, HandR=elbow, Head=-lean * .6)
        return dict(up=-bounce * abs(s), turns=t, lean=-lean)
    return f
def both(**k): return {n + s: v for n, v in k.items() for s in "LR"}
def mix(a, b, u): return {k: a.get(k, 0.) * (1 - u) + b.get(k, 0.) * u for k in {*a, *b}}
LYING = dict(Hips=90, Chest=4, Head=-10, ArmL=150, ArmR=70, HandL=20, HandR=30, LegL=8, LegR=-4, FootL=-22, FootR=-6); CROUCH = dict(Hips=20, Chest=-42, Head=10, **both(Arm=40, Hand=30, Leg=75, Foot=-105))
def fall(a): u = min(1., a / TAU); u = u * u; return dict(up=-.64 * u, turns=mix(dict(both(Arm=70, Hand=20)), LYING, u))
def rise(a): u = a / TAU; return dict(up=-.64 + .24 * min(1., u * 2), turns=mix(LYING, CROUCH, min(1., u * 2))) if u < .5 else dict(up=-.40 * (1 - (u - .5) * 2), turns=mix(CROUCH, both(Hand=8), (u - .5) * 2))
def talk(a): s = math.sin(a); return dict(up=-.01 + .01 * math.cos(2 * a), turns=dict(ArmR=38 + 16 * s, HandR=62 + 22 * math.sin(2 * a), ArmL=6, HandL=14, Head=4 * math.sin(2 * a)))
def shout(a): s = math.sin(2 * a); return dict(up=.02 * abs(s), turns=dict(ArmR=142 + 22 * s, HandR=34, ArmL=22 - 10 * s, HandL=50, Head=6, Chest=-7))
def panic(a): f = stride(48, 74, 0, 0, .08, 8)(a); f["turns"].update(ArmL=160 + 16 * math.sin(2 * a), ArmR=160 - 16 * math.sin(2 * a), HandL=18, HandR=18); return f
SEAT = dict(up=-.27, turns=both(Leg=84, Foot=-84, Arm=28, Hand=34))
def sit(a): return dict(up=SEAT["up"], turns=dict(SEAT["turns"], Head=5 * math.sin(a)))
def lie(a): return dict(up=-.70, turns=dict(Hips=90, Head=6 + 4 * math.sin(a), LegL=0, LegR=42, FootL=-4, FootR=-78, ArmL=165, HandL=80, ArmR=165, HandR=80))
RIDING = dict(Chest=-16, Head=12, **{b + n: (x, z * k) for k, n in SIDES for b, x, z in (("Leg", 58, -12), ("Foot", -78, 4), ("Arm", 54, 4), ("Hand", 14, 0))})
def ride(a): return dict(up=.02 + .008 * math.cos(a), turns=RIDING)
def swim(a):
    """Crawl. 0 is the water line: the back is above it."""
    s = math.sin(a); return dict(up=-.80 + .02 * math.cos(2 * a), turns=dict(Hips=(-84, 5 * s), Chest=(4, 8 * s), Head=46, ArmL=(176 - math.degrees(a), -8), ArmR=(-4 - math.degrees(a), 8), HandL=10, HandR=10, LegL=-4 + 15 * math.sin(3 * a), LegR=-4 - 15 * math.sin(3 * a), FootL=-14, FootR=-14))
def tread(a):
    """Upright in the water, with head and shoulders above it."""
    s = math.sin(a); return dict(up=-1.18 + .03 * math.cos(a), turns=dict(Hips=-12, Head=12, ArmL=(58, -46 + 22 * s), ArmR=(58, 46 - 22 * s), HandL=24, HandR=24, LegL=30 + 16 * s, LegR=30 - 16 * s, FootL=-40, FootR=-40))
def phone(a): return dict(up=-.01 + .01 * math.cos(a), turns=dict(ArmR=52, HandR=112, ArmL=2, HandL=10 + 6 * math.sin(a), Head=5 + 4 * math.sin(a)))
# ---- fighting. Head and top play these while the legs walk
def keys(a, *rows):
    """Poses at shares of the time: (share, pose), straight in between. A pose is bone -> x or (x, z)."""
    u = min(1., a / TAU); pair = lambda t: t if isinstance(t, tuple) else (t, 0.)
    for (s, p), (e, q) in zip(rows, rows[1:]):
        if u <= e + 1e-6: k = (u - s) / max(e - s, 1e-6); return dict(turns={b: tuple(m * (1 - k) + n * k for m, n in zip(pair(p.get(b, 0.)), pair(q.get(b, 0.)))) for b in {*p, *q}})
GUARD = dict(ArmL=(46, -14), HandL=92, ArmR=(38, 14), HandR=96, Chest=-6, Head=4)
def guard(a): s = math.sin(a); return dict(turns=dict(GUARD, ArmL=(46 + 5 * s, -14), ArmR=(38 - 5 * s, 14)))
def punch_r(a): return keys(a, (0, GUARD), (.22, dict(GUARD, ArmR=(-8, 8), HandR=118, Chest=(-4, -20))), (.5, dict(GUARD, ArmR=(94, 6), HandR=2, Chest=(-12, 30))), (1, GUARD))
def punch_l(a): return keys(a, (0, GUARD), (.22, dict(GUARD, ArmL=(-8, -8), HandL=118, Chest=(-4, 20))), (.5, dict(GUARD, ArmL=(94, -6), HandL=2, Chest=(-12, -30))), (1, GUARD))
def swing(a): return keys(a, (0, dict(ArmR=30, HandR=30, ArmL=20, HandL=40)), (.3, dict(ArmR=(96, -44), HandR=34, ArmL=(60, -40), HandL=40, Chest=(0, -52), Head=(0, 30))), (.58, dict(ArmR=(82, 34), HandR=2, ArmL=(50, 0), HandL=30, Chest=(-14, 46), Head=(6, -26))), (1, dict(ArmR=30, HandR=30, ArmL=20, HandL=40)))
def stab(a): return keys(a, (0, dict(GUARD, HandR=70)), (.28, dict(GUARD, ArmR=(-24, 0), HandR=86, Chest=(-2, -24))), (.54, dict(GUARD, ArmR=(86, 8), HandR=4, Chest=(-14, 26))), (1, dict(GUARD, HandR=70)))
ONE = dict(ArmR=90, HandR=0, ArmL=8, HandL=22); TWO = dict(ArmR=(66, 8), HandR=(24, 0), ArmL=(78, -30), HandL=14, Chest=-4, Head=6)
def shot(p, kick, back): return lambda a: keys(a, (0, p), (.22, dict(p, ArmR=(90 + kick, 0) if p is ONE else (66 + kick, 8), ArmL=p["ArmL"] if p is ONE else (78 + kick, -30), Chest=back)), (1, p))
def reload(a): return keys(a, (0, TWO), (.2, dict(ArmR=(48, 10), HandR=62, ArmL=(20, -10), HandL=60, Head=14)), (.5, dict(ArmR=(48, 10), HandR=62, ArmL=(52, -34), HandL=66, Head=16)), (.7, dict(ArmR=(48, 10), HandR=62, ArmL=(40, -34), HandL=84, Head=16)), (1, TWO))
def flinch(a): return keys(a, (0, {}), (.3, dict(Chest=(16, 14), Head=16, ArmL=34, ArmR=26, HandL=30, HandR=40, LegL=10, LegR=-8)), (1, dict(both(Hand=8))))
def cower(a): return dict(up=-.42 + .008 * math.sin(3 * a), turns=dict(CROUCH, Head=26, ArmL=(150, 30), ArmR=(150, -30), HandL=(88, 0), HandR=(88, 0), Chest=(-46, 2 * math.sin(3 * a))))
FIGHT = dict(Guard=(.7, 6, guard), PunchR=(.34, 8, punch_r), PunchL=(.34, 8, punch_l), Swing=(.48, 10, swing), Stab=(.32, 8, stab), AimOne=(1., 1, lambda a: dict(turns=ONE)), AimTwo=(1., 1, lambda a: dict(turns=TWO)), ShotOne=(.16, 4, shot(ONE, 24, 4)), ShotTwo=(.13, 4, shot(TWO, 9, 3)), Reload=(.9, 12, reload), Flinch=(.32, 6, flinch), Cower=(.5, 6, cower))
# name -> (seconds, steps, pose at 0 .. 2 pi). Fall and Rise are played once, the others go round. A new movement is one more function here
CLIPS = dict(Ride=(1.2, 4, ride), Swim=(1.1, 16, swim), Tread=(1.4, 8, tread), Talk=(1.6, 12, talk), Shout=(.62, 8, shout), Panic=(.5, 12, panic), Sit=(3., 6, sit), Lie=(3., 6, lie), Phone=(2., 8, phone), Fall=(.42, 6, fall), Rise=(.8, 10, rise)) | FIGHT
def tints(shown, colors):
    """Colours of the renderer for the sheet: copies of the material whose swatches are already mixed."""
    for o, (own, two, skin_) in zip(shown, colors):
        c = o.data.color_attributes.new("tint", "FLOAT_COLOR", "CORNER"); uv = o.data.uv_layers["UV"].data
        for k in range(len(o.data.loops)):
            x, y = int(uv[k].uv[0] * 16), int((1 - uv[k].uv[1]) * 16); h = (own if x < 4 else two if x < 8 else skin_) if y == 12 else "ffffff"; c.data[k].color = [(v / 255) ** 2.2 for v in palette.rgb(h)] + [1]
if __name__ == "__main__":
    bpy.context.scene.render.fps = FPS; rig = skeleton()
    clip(rig, "Idle", 1.5, 6, lambda a: dict(up=-.012 + .012 * math.cos(a), turns=dict(ArmL=2 * math.cos(a), ArmR=-2 * math.cos(a), HandL=8, HandR=8)))
    clip(rig, "Walk", .72, 12, stride(30, 38, 26, 14, .045, 3)); clip(rig, "Run", .5, 12, stride(48, 74, 52, 78, .08, 13)); [clip(rig, n, *c) for n, c in CLIPS.items()]; body = {}
    for name, f in PARTS.items():
        o = body[name] = skin(rig, name, f()); bpy.ops.object.select_all(action="DESELECT"); rig.select_set(True); o.select_set(True); p = ROOT / f"Assets/Models/People/{name}.glb"; p.parent.mkdir(parents=True, exist_ok=True)
        bpy.ops.export_scene.gltf(filepath=str(p), export_format="GLB", use_selection=True, export_yup=True, export_animations=True, export_animation_mode="NLA_TRACKS", export_force_sampling=True)
    looks = [("HeadShort", "4a2f2a", "TopOpen", "e8553f", "LegsLong", "4869a3", "FeetSneakers", "e9e2cf", "f3eee0", "d99a6c"), ("HeadLong", "d8a24a", "TopDress", "e58f9b", "LegsBare", "e58f9b", "FeetSandals", "9a6842", "f3eee0", "f0c09a"), ("HeadCap", "d24a3e", "TopTank", "f3eee0", "LegsShort", "3f74c4", "FeetSneakers", "d24a3e", "2a2740", "8d5a3c"), ("HeadStraw", "ecd08a", "TopPrint", "2f9c97", "LegsShort", "efdcb2", "FeetSandals", "6c4438", "f0cf74", "d99a6c"),
        ("HeadAfro", "2a2027", "TopStripes", "f3eee0", "LegsSkirt", "33406f", "FeetSneakers", "f3eee0", "3f74c4", "6b4230"), ("HeadBald", "8a7f7a", "TopSuit", "3b3c57", "LegsLong", "3b3c57", "FeetBoots", "2a2740", "d24a3e", "f0c09a"), ("HeadBun", "8a3f2c", "TopHoodie", "9d8cc4", "LegsCargo", "6c7a4c", "FeetBoots", "75492f", "f3eee0", "e8b088"), ("HeadVisor", "2a2f45", "TopVest", "33406f", "LegsCargo", "2a2f45", "FeetBoots", "2a2740", "2a2740", "d99a6c"), ("HeadHelmet", "6c7a4c", "TopVest", "7d8a58", "LegsCargo", "6c7a4c", "FeetBoots", "4f3230", "565f3c", "a86f4a"), ("HeadCap", "33406f", "TopHoodie", "edb53d", "LegsLong", "2a2740", "FeetSneakers", "f3eee0", "4a2f2a", "a86f4a")]
    shown, colors = [], []; dg = bpy.context.evaluated_depsgraph_get()
    for k, (head, hc, top, tc, legs, lc, feet, fc, two, sk) in enumerate((looks * 5)[:16 + len(CLIPS)]):
        for t in rig.animation_data.nla_tracks: t.mute = t.name != ("Idle" if k < 8 else "Walk" if k < 12 else "Run" if k < 16 else [*CLIPS][k - 16])
        bpy.context.scene.frame_set(1 if k < 8 else 1 + k * 5 % 16 if k < 16 else 11 if [*CLIPS][k - 16] not in FIGHT else 1 + round(FIGHT[[*CLIPS][k - 16]][0] * FPS * .55)); bpy.context.view_layer.update(); dg.update(); group = []; at = Matrix.Rotation(math.radians(170 + 45 * k if k >= 8 else 200 - 12 * k), 4, "Z")
        for name, c in ((head, hc), (top, tc), (legs, lc), (feet, fc), *([("Hold" + dict(Swing="Bat", Stab="Knife", AimOne="Pistol", AimTwo="Rifle", ShotOne="Revolver", ShotTwo="Shotgun", Reload="Smg")[[*CLIPS][k - 16]], tc)] if k >= 16 and [*CLIPS][k - 16] in ("Swing", "Stab", "AimOne", "AimTwo", "ShotOne", "ShotTwo", "Reload") else [])): me = bpy.data.meshes.new_from_object(body[name].evaluated_get(dg)); me.transform(at); o = bpy.data.objects.new("pose", me); bpy.context.collection.objects.link(o); tints([o], [(c, two, sk)]); group.append(o)
        shown.append(join(group, "look"))
    for o in body.values(): o.hide_render = True
    mt = bpy.data.materials["Swatch"]; mt.use_nodes = True; nt = mt.node_tree; bs = nt.nodes["Principled BSDF"]; im = nt.nodes.new("ShaderNodeTexImage"); im.image = bpy.data.images.load(str(ROOT / "Assets/Textures/Swatches.png")); im.interpolation = "Closest"; at = nt.nodes.new("ShaderNodeVertexColor"); at.layer_name = "tint"; mx = nt.nodes.new("ShaderNodeMix"); mx.data_type = "RGBA"; mx.blend_type = "MULTIPLY"; mx.inputs[0].default_value = 1; nt.links.new(im.outputs[0], mx.inputs[6]); nt.links.new(at.outputs[0], mx.inputs[7]); nt.links.new(mx.outputs[2], bs.inputs["Base Color"]); bs.inputs["Roughness"].default_value = 1; bs.inputs["Specular IOR Level"].default_value = 0
    sheet("ArtSource/sheet_people.png", shown, 200, 215)
    for o in shown: bpy.data.objects.remove(o)
    for o in body.values(): o.hide_render = False
    store("people")
