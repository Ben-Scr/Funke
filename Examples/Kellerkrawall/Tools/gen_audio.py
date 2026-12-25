"""All sounds are synthesised here: short effects and one original looping tune."""
import io, wave
import numpy as np
from kit import *

SR = 22050
rng = np.random.default_rng(4)


def t(d): return np.arange(int(SR * d)) / SR
def env(d, a=.005, k=6.0): x = t(d); return np.minimum(x / a, 1) * np.exp(-k * x)
def noise(d): return rng.uniform(-1, 1, int(SR * d))
def sweep(f0, f1, d, curve=1.0): x = (t(d) / d) ** curve; return np.sin(2 * np.pi * np.cumsum(f0 + (f1 - f0) * x) / SR)


def low(x, fc):
    a = 1 - np.exp(-2 * np.pi * fc / SR); y = np.empty_like(x); s = 0.0
    for i, v in enumerate(x): s += a * (v - s); y[i] = s
    return y


def mix(n, *parts):
    out = np.zeros(int(SR * n))
    for at, x in parts:
        i = int(at * SR); x = x[:len(out) - i]; out[i:i + len(x)] += x
    return out


def pluck(f, d, bright=.5):
    x = t(d); return sum(np.sin(2 * np.pi * f * h * x) * bright ** (h - 1) * np.exp(-(4 + 2.5 * h) * x) for h in range(1, 6)) * np.minimum(x / .003, 1)


def note(n): return 440 * 2 ** ((n - 69) / 12)


def save(name, x, vol=.8):
    x = x / (np.max(np.abs(x)) + 1e-9) * vol
    b = io.BytesIO()
    with wave.open(b, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes((x * 32767).astype("<i2").tobytes())
    asset(f"Audio/{name}.wav", b.getvalue())


def music():
    """32 bars of a sneaking pizzicato walk in D minor, 112 bpm swing."""
    beat = 60 / 112; bars = 16; total = bars * 4 * beat
    roots = [38, 38, 43, 38, 34, 41, 45, 38, 38, 36, 34, 45, 43, 38, 45, 38]
    parts = []
    lead = {0: [(0, 74), (1.5, 77), (2, 76), (3, 69)], 1: [(0.5, 72), (1.5, 74)], 2: [(0, 79), (1.5, 77), (2, 74), (3, 70)], 3: [(1, 69), (2, 74)],
            4: [(0, 77), (1, 74), (2, 70), (3.5, 74)], 5: [(0, 72), (1.5, 69), (2.5, 72)], 6: [(0, 73), (1, 76), (2, 79), (3, 81)], 7: [(0, 74)],
            8: [(0, 81), (.5, 80), (1, 81), (3, 77)], 9: [(0, 79), (1.5, 76), (3, 72)], 10: [(0, 77), (.5, 76), (1, 77), (3, 74)], 11: [(0, 73), (2, 69)],
            12: [(0, 70), (1, 74), (2, 79), (3, 77)], 13: [(0, 74), (1.5, 69), (2, 65)], 14: [(0, 73), (.5, 74), (1, 76), (2, 79)], 15: [(0, 74), (2, 62)]}
    for b in range(bars):
        for q in range(4):
            at = (b * 4 + q) * beat
            n = roots[b] + (0 if q % 2 == 0 else 7)
            parts.append((at, pluck(note(n), .6, .45) * .8))
            if q % 2 == 1:
                minor = roots[b] in (38, 43)
                for iv in (12, 15 if minor else 16, 19): parts.append((at, pluck(note(roots[b] + iv + 12), .22, .3) * .16))
            parts.append((at + beat * .66, noise(.04) * env(.04, .001, 90) * .10))
            if q in (1, 3): parts.append((at, noise(.09) * env(.09, .001, 45) * .13))
        for q, n in lead[b]: parts.append(((b * 4 + q) * beat, pluck(note(n), .5, .62) * .42))
    x = mix(total + 1, *parts); n = int(total * SR); tail = x[n:]; x = x[:n]; x[:len(tail)] += tail
    save("Music", x, .55)


def main():
    save("Kick", mix(.5, (0, sweep(170, 45, .22, .5) * env(.22, .002, 14)), (0, low(noise(.3), 1800) * env(.3, .001, 16) * 1.4), (.05, low(noise(.4), 500) * env(.4, .001, 9))))
    save("Creak", mix(.6, (0, np.sign(np.sin(2 * np.pi * np.cumsum(70 + 40 * np.sin(t(.55) * 9) + rng.normal(0, 14, len(t(.55)))) / SR)) * np.sin(np.pi * t(.55) / .55) * .3)), .35)
    save("Hit", mix(.35, (0, sweep(320, 70, .16, .5) * env(.16, .001, 16)), (0, low(noise(.12), 3500) * env(.12, .001, 34)), (.01, pluck(196, .3, .8) * .5)))
    save("Bonk", mix(.6, (0, pluck(523, .6, .85)), (0, sweep(260, 120, .1) * env(.1, .001, 25)), (0, pluck(784, .5, .7) * .4)), .7)
    save("Whoosh", low(noise(.35), 2400) * np.sin(np.pi * t(.35) / .35) ** 2, .5)
    save("Card", mix(.18, (0, low(noise(.1), 5200) * env(.1, .002, 38)), (.05, sweep(900, 1500, .05) * env(.05, .002, 50) * .3)), .5)
    save("Click", mix(.09, (0, pluck(880, .09, .5)), (0, noise(.02) * env(.02, .001, 120) * .4)), .4)
    save("Dice", mix(.8, *[(at, (sweep(900 + 300 * (i % 3), 420, .03) + noise(.03) * .8) * env(.03, .001, 90) * (1 - at)) for i, at in enumerate([0, .09, .16, .26, .33, .42, .5, .55, .59, .62])]), .6)
    save("Star", mix(.9, *[(i * .075, pluck(note(n), .6, .45)) for i, n in enumerate([74, 78, 81, 86])]), .6)
    save("Loot", mix(.7, *[(i * .06, pluck(note(n), .4, .6)) for i, n in enumerate([69, 73, 76])], (.2, pluck(note(88), .5, .3) * .6)), .55)
    save("Lose", mix(1.2, *[(i * .2, (pluck(note(n), .5, .8) + .3 * np.sign(sweep(note(n) / 2, note(n) / 2.1, .5)) * env(.5, .02, 6))) for i, n in enumerate([62, 61, 60, 57])]), .55)
    save("Roar", low(np.sign(sweep(120, 62, .7) + .5 * np.sin(t(.7) * 170)) + noise(.7) * .7, 900) * np.sin(np.pi * np.minimum(t(.7) / .7, 1)) ** .7, .6)
    save("Squeak", mix(.4, (0, sweep(620, 1150, .12) * env(.12, .01, 8)), (.14, sweep(760, 1300, .14) * env(.14, .01, 9))), .4)
    save("Poof", low(noise(.5), 1300) * env(.5, .01, 9), .7)
    save("Boom", mix(1, (0, sweep(120, 30, .6, .4) * env(.6, .002, 6)), (0, low(noise(.9), 900) * env(.9, .002, 5) * 1.6)), .8)
    save("Step", low(noise(.07), 700) * env(.07, .003, 50), .3)
    chords = [(0, [62, 66, 69]), (.18, [62, 66, 69]), (.36, [62, 66, 69]), (.54, [67, 71, 74]), (.9, [69, 73, 76]), (1.26, [74, 78, 81, 86])]
    save("Fanfare", mix(3, *[(a, sum((pluck(note(n), 1.4 if a > 1 else .5, .75) for n in c), np.zeros(int(SR * (1.4 if a > 1 else .5))))) for a, c in chords]), .7)
    music()
    print("audio ok")


if __name__ == "__main__":
    main()
