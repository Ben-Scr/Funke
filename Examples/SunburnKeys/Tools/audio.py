"""All sounds of the game as WAV, synthesised in the manner of an old console. The music is in music.py. python Tools/audio.py"""
import io, subprocess, sys, wave
import numpy as np
from scipy.signal import butter, sosfilt
from funke_kit import ASSETS, gid, meta, write_bytes
SR = 44100; TAU = 2 * np.pi; rng = np.random.default_rng(5)
t_ = lambda s: np.arange(int(s * SR)) / SR
filt = lambda x, f, kind: sosfilt(butter(2, f, kind, fs=SR, output="sos"), x)
lp = lambda x, f: filt(x, f, "low"); hp = lambda x, f: filt(x, f, "high"); bp = lambda x, a, b: filt(x, [a, b], "band")
noise = lambda s: rng.standard_normal(int(s * SR)); midi = lambda m: 440 * 2 ** ((m - 69) / 12)
def crunch(x, rate=11025): k = SR // rate; return np.repeat(x[::k], k)[:len(x)]                    # the steps of a slow sound chip
def pulse(f, n, duty=.5): p = np.cumsum(np.broadcast_to(np.asarray(f, float), n)) / SR % 1; return np.where(p < duty, 1., -1.) - (2 * duty - 1)
def tri(f, n): p = np.cumsum(np.broadcast_to(np.asarray(f, float), n)) / SR % 1; return np.round((4 * np.abs(p - .5) - 1) * 7.5) / 7.5
def fade(x, a=.002, r=.02): x = x.copy(); n, m = max(int(a * SR), 1), int(r * SR); x[:n] *= np.linspace(0, 1, n); x[-m:] *= np.linspace(1, 0, m); return x
def seamless(x, f=.25): n = int(f * SR); w = np.linspace(0, 1, n); y = x[:-n].copy(); y[:n] = y[:n] * np.sqrt(w) + x[-n:] * np.sqrt(1 - w); return y
def save(name, x, peak=.7):
    x = np.asarray(x, float); x = x * peak / np.abs(x).max(); b = io.BytesIO()
    with wave.open(b, "wb") as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes((x * 32767).astype("<i2").tobytes())
    p = ASSETS / "Audio" / f"{name}.wav"; meta(p, gid("audio", name)); write_bytes(p, b.getvalue())
def takes(name, x, peak=.7, rates=(1., .92, 1.08)):
    """The same sound a little higher and lower, so it does not wear out: Name1, Name2 …"""
    for k, r in enumerate(rates): save(f"{name}{k + 1}", np.interp(np.arange(0, len(x) - 1, r), np.arange(len(x)), x), peak)
def notes(row, step, duty=.25, decay=6., tail=.12):
    """Notes one after another: [(midi, steps)]."""
    out = np.zeros(int((sum(s for _, s in row) * step + tail) * SR) + 1); at = 0.
    for m, s in row:
        if m: n = int((s * step + tail) * SR); d = np.arange(n) / SR; x = pulse(midi(m), n, duty) * np.exp(-d * decay) * np.clip((s * step + tail - d) * 20, 0, 1); i = int(at * SR); out[i:i + n] += x[:len(out) - i]
        at += s * step
    return lp(out, 9000)

def police():
    """Stars, radio, handcuffs, sirens, the helicopter."""
    save("Star", notes([(76, 1), (81, 1), (88, 3)], .06, .25, 7, .14), .5); save("StarGone", notes([(81, 1), (76, 2)], .07, .25, 9, .1), .34); save("Clear", notes([(72, 1), (76, 1), (79, 1), (84, 3)], .09, .5, 5, .2), .46)
    t = t_(.42); hiss = bp(noise(.42), 1100, 3300) * np.where(t < .07, 1., np.where(t < .3, .32, 1.)); beep = pulse(1240, len(t), .5) * ((t > .1) & (t < .2)) + pulse(980, len(t), .5) * ((t > .2) & (t < .3)); save("Radio", fade(crunch(.8 * hiss + .28 * beep, 11025), .003, .03), .36)
    t = t_(.36); tone = np.zeros(len(t)); [tone.__iadd__((np.sin(TAU * a * t) + np.sin(TAU * b * t)) * ((t > at) & (t < at + .08))) for at, a, b in ((0., 941, 1477), (.12, 697, 1209), (.24, 697, 1209))]; save("Dial", fade(crunch(tone)), .24)
    tick = lambda at, f: np.exp(-np.maximum(t_(.5) - at, 0) * 75) * (t_(.5) >= at) * (hp(noise(.5), 2600) + .8 * np.sin(TAU * f * t_(.5))); save("Cuffs", fade(crunch(sum(tick(a, f) for a, f in ((0., 1900), (.05, 2100), (.1, 2300), (.26, 1700), (.31, 1900))), 22050)), .5)
    t = t_(1.5); door = np.tanh(2.4 * lp(noise(1.5), 900) * np.exp(-t * 9)) + 1.3 * np.sin(TAU * np.cumsum(70 * np.exp(-t * 8) + 42) / SR) * np.exp(-t * 6) + .35 * sum(np.sin(TAU * f * t) for f in (311, 466, 740, 1109)) * np.exp(-t * 4.5); low = notes([(0, 4), (52, 2), (48, 2), (45, 5)], .1, .5, 3.4, .2); n = max(len(door), len(low)); x = np.zeros(n); x[:len(door)] += door; x[:len(low)] += .8 * low; save("LockedUp", fade(crunch(x), .001, .1), .8)
    n = 2.9; t = t_(n); f = 640 + 520 * (.5 - .5 * np.cos(TAU * t / 1.325)) ** .8; save("SirenLoop", seamless(lp(crunch(pulse(f, len(t), .5) + .35 * pulse(f * 1.006, len(t), .25), 22050), 2600), .25), .42)
    n = 1.25; t = t_(n); beat = np.exp(-(t * 12 % 1) * 5.5); save("HelicopterLoop", seamless(crunch(lp(noise(n), 520) * beat * 1.6 + np.sin(TAU * 48 * t) * beat + .22 * bp(noise(n), 900, 2600) * (.35 + .65 * beat) + .1 * pulse(212, len(t), .3), 11025), .25), .55)
def fight():
    """Weapons, blows, bullets that hit something, fire."""
    def bang(name, len_, body, crack, low, drop, peak):                       # body: how dark the noise is; crack: share of the sharp start; low: Hz of the thump
        t = t_(len_); x = np.tanh(2.6 * lp(noise(len_), body) * np.exp(-t * drop)) + crack * hp(noise(len_), 3500) * np.exp(-t * 70) + 1.4 * np.sin(TAU * np.cumsum(low * np.exp(-t * 26) + 40) / SR) * np.exp(-t * drop * .8); takes(name, fade(crunch(x, 14700), .001, .04), peak, (1., .96, 1.05))
    bang("Pistol", .26, 3700, 1., 195, 22, .62); bang("Revolver", .46, 2900, 1.1, 150, 12, .78); bang("Smg", .15, 4400, 1., 225, 34, .5); bang("Shotgun", .62, 2100, .9, 120, 8.5, .85); bang("Rifle", .3, 5000, 1.4, 165, 17, .7)
    tick = lambda s, at, f, k: np.exp(-np.maximum(t_(s) - at, 0) * k) * (t_(s) >= at) * (bp(noise(s), 900, 4200) + .6 * np.sin(TAU * f * t_(s)))
    save("Reload", fade(crunch(tick(.6, 0., 420, 70) + .8 * tick(.6, .24, 300, 80) + 1.2 * tick(.6, .44, 560, 60))), .5); save("Empty", fade(crunch(tick(.08, 0., 900, 90))), .3); save("PickUp", notes([(72, 1), (79, 1), (84, 2)], .05, .5, 10, .06), .42)
    t = t_(.2); [save(f"Swing{k + 1}", fade(bp(noise(.2), 500 + 160 * k, 2100 + 300 * k) * np.sin(np.pi * t / .2) ** 3), .34) for k in range(3)]
    t = t_(.15); [save(f"Punch{k + 1}", fade(crunch(1.5 * np.sin(TAU * np.cumsum(f * np.exp(-t * 30) + 55) / SR) * np.exp(-t * 30) + lp(noise(.15), 2400) * np.exp(-t * 55))), .66) for k, f in enumerate((170, 200, 145))]
    t = t_(.22); takes("Thud", fade(crunch(1.6 * np.sin(TAU * np.cumsum(130 * np.exp(-t * 24) + 48) / SR) * np.exp(-t * 18) + .8 * np.sin(TAU * 520 * t) * np.exp(-t * 60) + lp(noise(.22), 1800) * np.exp(-t * 40))), .72); takes("Blade", fade(crunch(hp(noise(.22), 2600) * np.exp(-((t - .03) * 40) ** 2) + .5 * lp(noise(.22), 1200) * np.exp(-t * 40), 22050)), .4)
    t = t_(.24); [save(f"Ricochet{k + 1}", fade(crunch(np.sin(TAU * np.cumsum(f * np.exp(-t * 5)) / SR) * np.exp(-t * 15) + .7 * hp(noise(.24), 3000) * np.exp(-t * 80), 22050)), .3) for k, f in enumerate((2900, 3500, 2400))]
    t = t_(.12); [save(f"Metal{k + 1}", fade(crunch(sum(np.sin(TAU * g * t) for g in (f, f * 1.51, f * 2.27)) * np.exp(-t * 48) + 1.2 * bp(noise(.12), 700, 3600) * np.exp(-t * 70))), .45) for k, f in enumerate((640, 760, 540))]
    t = t_(1.9); takes("Explosion", fade(crunch(np.tanh(3 * lp(noise(1.9), 1500) * np.exp(-t * 2.9)) + 1.7 * np.sin(TAU * np.cumsum(95 * np.exp(-t * 5) + 26) / SR) * np.exp(-t * 2.6) + .6 * hp(noise(1.9), 2500) * np.exp(-t * 11)), .001, .3), .95)
    t = t_(.4); takes("Pop", fade(crunch(1.2 * lp(noise(.4), 3000) * np.exp(-t * 45) + .5 * hp(noise(.4), 4200) * np.exp(-np.maximum(t - .03, 0) * 9) * (t > .03))), .55); save("Down", notes([(64, 2), (59, 2), (55, 2), (47, 6)], .1, .25, 3.2, .3), .55)
    n = noise(2.45); c = np.zeros(len(n)); [c.__setitem__(i, rng.uniform(.4, 1)) for i in rng.integers(0, len(n), 60)]; save("FireLoop", seamless(lp(n, 480) * 1.2 + .28 * bp(n, 700, 2600) + 3.4 * bp(np.convolve(c, np.exp(-np.arange(900) / 130.), "same"), 600, 5000), .2), .45)
def rides():
    """Splashes, swimming, getting onto a saddle, the starters of bikes and helicopters. The motors are in effects()."""
    t = t_(.62); takes("Splash", fade(crunch(1.2 * bp(noise(.62), 350, 3200) * np.exp(-t * 7.5) * (1 - np.exp(-t * 70)) + .5 * hp(noise(.62), 3600) * np.exp(-np.maximum(t - .05, 0) * 11) * (t > .05) + 1.1 * np.sin(TAU * np.cumsum(150 * np.exp(-t * 12) + 60) / SR) * np.exp(-t * 14) + .35 * sum(np.sin(TAU * np.cumsum(f + 900 * np.maximum(t - a, 0)) / SR) * np.exp(-np.maximum(t - a, 0) * 45) * (t >= a) for a, f in ((.2, 420), (.29, 560), (.36, 380), (.45, 640)))), .003, .08), .62)
    t = t_(.42); [save(f"Swim{k + 1}", fade(crunch(bp(noise(.42), 260 + 40 * k, 1500 + 260 * k) * np.exp(-((t - .12) * 11) ** 2) + .4 * hp(noise(.42), 3000) * np.exp(-((t - .16) * 16) ** 2), 22050), .01, .08), .3) for k in range(4)]
    t = t_(.2); takes("Mount", fade(crunch(1.2 * np.sin(TAU * np.cumsum(150 * np.exp(-t * 26) + 62) / SR) * np.exp(-t * 28) + .5 * lp(noise(.2), 1400) * np.exp(-t * 36) + .22 * pulse(520 + 260 * t / .2, len(t), .3) * np.exp(-((t - .09) * 40) ** 2))), .5)
    t = t_(.62); crank = t < .22; f = np.where(crank, 84 + 14 * np.sign(np.sin(TAU * 17 * t)), 96 + 260 * np.exp(-np.maximum(t - .22, 0) * 7)); save("BikeStart", fade(lp(crunch(pulse(f, len(t), .35) * np.where(crank, .55 + .45 * np.sign(np.sin(TAU * 17 * t)), 1.) + .25 * noise(.62) * ~crank), 3000), .01, .16), .5)
    t = t_(1.9); f = 70 + 420 * (t / 1.9) ** 1.6; beat = .5 + .5 * np.sign(np.sin(TAU * np.cumsum(2 + 10 * t / 1.9) / SR)); save("RotorStart", fade(crunch(.35 * lp(pulse(f, len(t), .3), 2600) * (.3 + .7 * t / 1.9) + 1.3 * lp(noise(1.9), 480) * beat * (t / 1.9), 11025), .05, .4), .5)
def weather():
    """Rain on roofs and leaves, and thunder in three takes. It has a noise of its own, so nothing else changes."""
    own = np.random.default_rng(23); n = own.standard_normal(int(6.5 * SR)); t = t_(6.5); x = .55 * bp(n, 700, 6500) + .5 * lp(n, 420)
    for at, f, v in zip(own.uniform(0, 6.4, 420), own.uniform(1500, 5200, 420), own.uniform(.4, 1.6, 420)): i = int(at * SR); k = min(int(.02 * SR), len(x) - i); d = np.arange(k) / SR; x[i:i + k] += v * np.sin(TAU * f * d) * np.exp(-d * 260)
    save("RainLoop", seamless(crunch(x, 22050), .5), .5)
    for k, (s, near) in enumerate(((3.4, 1.), (4.2, .35), (3.8, .6))): t = t_(s); n = own.standard_normal(len(t)); roll = np.interp(t, np.linspace(0, s, 14), own.uniform(.25, 1., 14)) * np.exp(-t * 1.05) * np.clip(t * 30, 0, 1); save(f"Thunder{k + 1}", fade(crunch(lp(n, 130) * 5 * roll + near * bp(n, 180, 2400) * np.exp(-t * 9) * np.clip(t * 200, 0, 1), 11025), .004, .4), .75)
def effects():
    # one second of a motor: evenly or unevenly spaced firings that ring in the exhaust. Everything wraps around, so the loop has no seam
    def motor(name, firings, rings, uneven, clatter, drive, peak=.5):
        n = SR; e = np.zeros(n); c = np.zeros(n); d = np.arange(n // 5) / SR
        for k in range(firings): i = int((k + uneven[k % len(uneven)]) / firings * n) % n; e[i] = 1 - .22 * (k % len(uneven)) / len(uneven); c[i] = rng.uniform(.5, 1)
        body = sum(a * np.exp(-d * k) * np.sin(TAU * f * d) for f, a, k in rings); tick = np.exp(-d * 420) * rng.standard_normal(len(d)); wrap = lambda x, h: np.fft.irfft(np.fft.rfft(x) * np.fft.rfft(h, n), n)
        x = wrap(e, body); x = np.tanh(drive * x / np.abs(x).max()); q = wrap(c, tick); f = np.fft.rfftfreq(n, 1 / SR); y = np.fft.rfft(x + clatter * q / np.abs(q).max()) / (1 + (f / 3400) ** 4); y[f < 28] = 0; save(name, crunch(np.fft.irfft(y, n), 22050), peak)
    motor("EngineLoop", 60, ((92, 1, 60), (235, .9, 75), (470, .55, 95), (980, .3, 130)), (0,), .1, 1.9); motor("EngineCoupeLoop", 64, ((74, 1.1, 46), (168, 1, 60), (360, .7, 80), (760, .42, 110), (1500, .2, 150)), (0, .13, -.06, .08), .08, 2.8); motor("EnginePickupLoop", 48, ((66, 1, 50), (150, .8, 65), (410, .6, 85), (1150, .3, 140)), (0, .05), .34, 2.2)
    n = np.arange(int(1.85 * SR)) / SR; v = lambda f, w: lp(rng.standard_normal(len(n)), w) * np.sin(TAU * f * n + 1.6 * np.sin(TAU * 6.4 * n)); x = sum(a * (y / np.abs(y).max()) for a, y in ((1, v(905, 26)), (.8, v(1290, 34)), (.45, v(1830, 48)))); q = rng.standard_normal(len(n))
    save("SkidLoop", seamless(crunch(np.tanh(1.7 * x) + .16 * bp(q, 700, 4200), 22050)), .42)
    q = noise(2.25); c = np.zeros(len(q)); [c.__setitem__(i, rng.uniform(.3, 1)) for i in rng.integers(0, len(q), 900)]; save("GravelLoop", seamless(crunch(.55 * bp(q, 180, 900) + .2 * bp(q, 900, 3200) + 2.2 * bp(np.convolve(c, np.exp(-np.arange(500) / 90) * rng.standard_normal(500), "same"), 500, 4200), 22050)), .5)
    q = noise(1.65); m = np.arange(len(q)) / SR; g = .55 + .45 * np.abs(lp(rng.standard_normal(len(q)), 24)) / .05; x = sum(a * np.sin(TAU * f * m + p) for f, a, p in ((612, .6, 0), (947, .5, 1), (1433, .5, 2), (2210, .35, 3), (3170, .2, 4))); save("ScrapeLoop", seamless(crunch(np.clip(g, 0, 2.4) * (.5 * x * (1 + bp(q, 200, 2400)) + 1.5 * bp(q, 1200, 5200)), 22050)), .4)
    for k, (len_, low) in enumerate(((.32, 130), (.38, 105), (.3, 155))): t = t_(len_); save(f"Hit{k + 1}", fade(crunch(lp(noise(len_), 3200) * np.exp(-t * 17) + 1.3 * np.sin(TAU * np.cumsum(low * np.exp(-t * 14) + 45) / SR) * np.exp(-t * 12) + .4 * sum(np.sin(TAU * g * t) for g in (613 + 90 * k, 1130 - 70 * k, 1790)) * np.exp(-t * 26))), .8)
    t = t_(.8); takes("Crash", fade(crunch(np.tanh(2 * lp(noise(.8), 2400) * np.exp(-t * 7)) + 1.5 * np.sin(TAU * np.cumsum(110 * np.exp(-t * 9) + 38) / SR) * np.exp(-t * 6) + .5 * hp(noise(.8), 4000) * np.exp(-np.maximum(t - .06, 0) * 16) * (t > .06))), .85)
    t = t_(.16); [save(f"Prop{k + 1}", fade(crunch((bp(noise(.16), 500, 3800) + .9 * np.sin(TAU * f * t)) * np.exp(-t * 32))), .55) for k, f in enumerate((310, 430, 250))]
    t = t_(.4); takes("Land", fade(crunch(lp(noise(.4), 700) * np.exp(-t * 16) + 1.5 * np.sin(TAU * np.cumsum(120 * np.exp(-t * 18) + 42) / SR) * np.exp(-t * 11))), .75)
    save("UiMove", notes([(76, 1)], .03, .5, 30, .03), .3); save("UiOk", notes([(76, 1), (83, 2)], .045, .5, 14, .05), .4); save("Start", notes([(60, 1), (67, 1), (72, 1), (79, 1), (84, 4)], .06, .25, 4), .55)
    # money, shops, spray, camera
    save("UiNo", notes([(52, 2), (47, 3)], .05, .5, 9, .05), .4); t = t_(.34); save("Cash", fade(crunch(sum(np.where(t > a, np.sin(TAU * f * t) * np.exp(-np.maximum(t - a, 0) * 16), 0) for a, f in ((0, 1568), (.06, 2093), (.12, 2637))) + .25 * hp(noise(.34), 4500) * np.exp(-t * 30))), .42)
    t = t_(.5); save("Till", fade(crunch(.9 * bp(noise(.5), 900, 4200) * np.exp(-((t - .02) * 70) ** 2) + np.where(t > .07, (np.sin(TAU * 2349 * t) + .6 * np.sin(TAU * 3520 * t)) * np.exp(-np.maximum(t - .07, 0) * 8), 0))), .42); t = t_(.42); save("Bell", fade(crunch(sum(np.where(t > a, np.sin(TAU * f * t) * np.exp(-np.maximum(t - a, 0) * 11), 0) for a, f in ((0, 1319), (.11, 1047))))), .3)
    t = t_(1.3); save("Spray", fade(crunch(hp(noise(1.3), 3200) * (.6 + .4 * np.sign(np.sin(TAU * 2.4 * t))) * np.exp(-t * .8), 22050), .02, .2), .36); t = t_(.16); save("Camera", fade(crunch(hp(noise(.16), 2400) * (np.exp(-((t - .012) * 190) ** 2) + .8 * np.exp(-((t - .085) * 150) ** 2)))), .5)
    # doors, starter, steps
    t = t_(.2); takes("DoorOpen", fade(crunch(bp(noise(.2), 900, 3400) * np.exp(-((t - .02) * 60) ** 2) + .8 * bp(noise(.2), 400, 1500) * np.exp(-((t - .1) * 34) ** 2) + .4 * np.sin(TAU * 240 * t) * np.exp(-t * 40))), .5)
    t = t_(.26); takes("DoorShut", fade(crunch(1.6 * np.sin(TAU * np.cumsum(150 * np.exp(-t * 20) + 60) / SR) * np.exp(-t * 26) + lp(noise(.26), 1500) * np.exp(-t * 34) + .5 * hp(noise(.26), 3500) * np.exp(-t * 90))), .7)
    t = t_(.62); f = np.where(t < .36, 52 + 6 * np.sign(np.sin(TAU * 11 * t)), 60 + 130 * np.exp(-(np.maximum(t - .36, 0)) * 9)); save("EngineStart", fade(lp(crunch(pulse(f, len(t), .35) * (.55 + .45 * np.sign(np.sin(TAU * 11 * t)) * (t < .36)) + .3 * noise(.62) * (t > .36)), 2300), .01, .16), .55)
    t = t_(.13); [save(f"StepSoft{k + 1}", fade(crunch(bp(noise(.13), 220, 1500 + 200 * k) * np.exp(-((t - .035) * 38) ** 2) + .35 * bp(noise(.13), 1800, 5200) * np.exp(-((t - .05) * 34) ** 2), 22050)), .4) for k in range(4)]
    t = t_(.09); [save(f"Step{k + 1}", fade(crunch(lp(noise(.09), 1700 + 260 * k) * np.exp(-t * 60) + .7 * np.sin(TAU * (118 + 14 * k) * t) * np.exp(-t * 55))), .5) for k in range(4)]
    # the street: horns, glass, alarm, voices without words
    def horn(f, s, name, peak=.5): t = t_(s); save(name, fade(lp(crunch(pulse(f, len(t), .5) + .8 * pulse(f * 1.255, len(t), .4)), 3400), .012, .05), peak)
    horn(370, .3, "Horn1"); horn(415, .34, "Horn2"); horn(330, .28, "Horn3"); horn(392, 1.1, "HornLong"); t = t_(.42); save("Alarm", fade(lp(crunch(pulse(np.where(t < .21, 880, 660), len(t), .5)), 5200), .004, .03), .42)
    t = t_(.55); x = hp(noise(.55), 3800) * np.exp(-t * 22); [x.__setitem__(slice(int(a * SR), None), x[int(a * SR):] + np.sin(TAU * f * t[:len(t) - int(a * SR)]) * np.exp(-t[:len(t) - int(a * SR)] * 30) * .5) for a, f in ((.02, 4200), (.05, 5600), (.09, 3700), (.14, 6100), (.2, 4900), (.28, 5300), (.35, 4400))]; takes("Glass", fade(crunch(x, 22050)), .6)
    def voice(name, f, s, buzz=.3, peak=.45): n = int(s * SR); t = np.arange(n) / SR; g = np.interp(t / s, np.linspace(0, 1, len(f)), f); g = g * (1 + .035 * np.sin(TAU * 13 * t)); x = pulse(g, n, .32); x = bp(x, 500, 2900) + buzz * bp(noise(n / SR)[:n], 1200, 3600); save(name, fade(crunch(x), .01, .06), peak)
    voice("Scream1", (700, 1150, 1080, 720), .62); voice("Scream2", (900, 1350, 1300, 1250, 800), .8); voice("Scream3", (560, 880, 860, 500), .55); voice("Shout1", (250, 330, 210), .26, .15); voice("Shout2", (210, 290, 300, 180), .34, .15); voice("Shout3", (330, 420, 280), .24, .15); voice("Ouch1", (420, 260, 190), .2, .2); voice("Ouch2", (330, 230, 150), .22, .2)
    t = t_(.045); [save(f"Talk{k + 1}", fade(lp(pulse(f, len(t), .5) * np.exp(-t * 30), 2600), .002, .015), .28) for k, f in enumerate((262, 294, 247, 277))]; t = t_(.8); save("Ring", fade(lp(crunch(pulse(np.where((t * 22).astype(int) % 2, 1046, 1318), len(t), .5) * (((t % .4) < .3) * 1.)), 5000)), .35)
    fight()
    police()
    # the coast
    n = noise(8.5); t = t_(8.5); w = .42 + .58 * (.5 - .5 * np.cos(TAU * t / 4.125)) ** 1.6; save("SeaLoop", seamless(lp(n, 900) * w + .35 * bp(n, 1500, 5200) * w ** 2, .25), .45)
    n = 6.; x = np.zeros(int(n * SR))
    for at, f0, k in ((.4, 3300, 3), (1.7, 4100, 5), (2.9, 2900, 2), (3.8, 3700, 4), (5.0, 4300, 3)):
        for q in range(k): t = t_(.085); i = int((at + q * .13) * SR); x[i:i + len(t)] += np.sin(TAU * np.cumsum(f0 + 700 * np.sin(np.pi * t / .085) * (-1) ** q) / SR) * np.sin(np.pi * t / .085) ** 2
    save("BirdsLoop", lp(crunch(x, 22050), 9000), .25)
    # bikes, boats, aircraft. New sounds go to the end: what comes before keeps its noise
    motor("EngineBikeLoop", 88, ((132, 1, 60), (298, 1, 72), (640, .7, 95), (1320, .42, 120)), (0, .24), .06, 2.7, .46); motor("EngineScooterLoop", 70, ((310, 1, 110), (705, .8, 125), (1480, .5, 150)), (0, .04), .2, 1.6, .36)
    motor("EngineBoatLoop", 42, ((58, 1.1, 36), (122, 1, 50), (262, .5, 70), (540, .28, 90)), (0, .1, -.05), .14, 2.2, .5); motor("EngineDieselLoop", 34, ((52, 1, 40), (118, .9, 55), (300, .6, 80), (900, .35, 130)), (0,), .5, 2.0, .5); motor("PropellerLoop", 72, ((88, 1, 48), (198, 1, 60), (420, .55, 80), (900, .3, 110)), (0, .06), .22, 2.5, .5)
    rides(); weather()
if __name__ == "__main__": weather() if "--weather" in sys.argv else effects()
