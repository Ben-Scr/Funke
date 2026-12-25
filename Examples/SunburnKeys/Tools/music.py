"""The songs of the game as Ogg, played by an old console with a little more air. python Tools/music.py [Name …]
A song is a list of parts of four bars. A part is four chords and a tune: "step:note:length", 64 steps of a sixteenth."""
import subprocess, sys
import numpy as np
from audio import SR, TAU, bp, crunch, hp, lp, midi, pulse, t_, tri
from funke_kit import ASSETS, gid, meta, write_bytes
RATE = 32000
CH = dict(C7M=(36, (64, 67, 71, 74)), Am9=(33, (60, 64, 67, 71)), Dm9=(38, (60, 64, 65, 69)), G13=(31, (59, 64, 65, 69)), F7M=(41, (60, 64, 67, 69)), Em7=(40, (62, 64, 67, 71)), G6=(43, (62, 64, 67, 71)), Am7=(45, (60, 64, 67, 69)), Dm7=(38, (62, 65, 69, 72)),
          Em9=(40, (62, 66, 67, 71)), A13=(33, (61, 66, 67, 71)), D6=(38, (62, 66, 69, 71)), Bm7=(35, (62, 66, 69, 71)), Dm=(38, (62, 65, 69, 74)), Bb=(34, (62, 65, 70, 74)), C=(36, (60, 64, 67, 72)), Gm=(31, (62, 67, 70, 74)), Eb=(39, (63, 67, 70, 75)), A7=(33, (61, 64, 67, 73)))
SONGS = dict(
    # A slow walk along the water
    Shoreline=dict(bpm=82, swing=.16, lead=("soft", .2), bass=((0, 0, 5), (6, 7, 2), (8, 12, 5), (14, 7, 2)), keys="pad", drums=dict(kick="0 10", snare="", rim="4 12", hat="0 2 4 6 8 10 12 14"), loud=.6, form=(
        ("C7M Am9 Dm9 G13", ""), ("C7M Am9 Dm9 G13", "0:79:6 8:76:4 12:74:4 16:72:10 32:77:6 40:76:4 44:72:4 48:71:6 56:74:6"), ("F7M Em7 Dm9 G13", "0:81:6 8:79:4 12:76:4 16:74:6 24:71:8 32:72:4 36:74:4 40:77:8 48:76:6 56:74:4 60:71:4"),
        ("C7M Am9 Dm9 G13", "0:79:6 8:76:4 12:79:4 16:84:10 32:81:6 40:77:4 44:76:4 48:74:12"), ("F7M Em7 Dm9 G13", ""), ("F7M Em7 Dm9 G13", "0:76:4 4:77:4 8:81:8 16:79:12 32:77:4 36:76:4 40:74:4 44:72:4 48:74:6 56:71:8"))),
    # Evening on the highway
    Taillights=dict(bpm=112, swing=0., lead=("bright", .25), bass=tuple((k, 12 if k % 4 == 2 else 0, 2) for k in range(0, 16, 2)), keys="arp", drums=dict(kick="0 4 8 12", snare="4 12", rim="", hat="2 6 10 14"), loud=1., form=(
        ("F7M G6 Am7 Em7", ""), ("F7M G6 Am7 Em7", "0:76:6 6:72:2 8:74:4 12:76:4 16:74:6 22:71:2 24:67:8 32:72:6 38:76:2 40:79:4 44:76:4 48:74:6 54:71:2 56:76:8"), ("F7M G6 Am7 Em7", "0:81:4 4:79:2 6:76:2 8:77:4 12:76:4 16:79:6 22:76:2 24:74:8 32:76:3 35:79:3 38:81:2 40:84:6 46:81:2 48:79:6 54:76:2 56:74:4 60:71:4"),
        ("Dm7 Am7 F7M G6", "0:77:8 8:74:4 12:72:4 16:72:8 24:76:8 32:69:4 36:72:4 40:76:4 44:77:4 48:79:12 60:74:4"), ("Dm7 Am7 F7M G6", "0:81:8 8:79:4 12:77:4 16:76:8 24:72:4 28:74:4 32:76:4 36:77:4 40:81:4 44:84:4 48:83:12 60:79:4"),
        ("F7M G6 Am7 Em7", ""), ("F7M G6 Am7 Em7", "0:76:6 6:72:2 8:74:4 12:76:4 16:74:6 22:71:2 24:67:8 32:72:6 38:76:2 40:79:4 44:76:4 48:74:6 54:71:2 56:76:8"), ("F7M G6 Am7 Em7", "0:81:4 4:79:2 6:76:2 8:77:4 12:76:4 16:79:6 22:76:2 24:74:8 32:76:3 35:79:3 38:81:2 40:84:6 46:81:2 48:79:6 54:76:2 56:74:8"))),
    # Roof down, elbow out
    Boardwalk=dict(bpm=104, low=.34, swing=.1, lead=("bright", .125), bass=((0, 0, 2), (3, 12, 1), (6, 0, 1), (7, 10, 1), (8, 12, 2), (11, 7, 1), (13, 10, 1), (14, 12, 1)), keys="stab", drums=dict(kick="0 7 10", snare="4 12", rim="15", hat="0 2 4 6 8 10 12 14"), loud=1., form=(
        ("Em9 A13 Em9 A13", ""), ("Em9 A13 Em9 A13", "0:71:2 2:74:2 6:76:3 10:74:2 12:71:3 16:73:2 18:76:2 22:78:3 26:76:2 28:73:4 32:71:2 34:74:2 38:79:3 42:78:2 44:76:3 48:73:3 51:71:3 54:69:2 56:71:6"), ("Em9 A13 Em9 A13", "0:79:3 3:78:3 6:76:4 12:74:2 14:71:2 16:73:3 19:76:3 22:78:6 32:79:3 35:83:3 38:81:2 40:79:2 42:78:2 44:76:4 48:78:3 51:76:3 54:73:2 56:76:6"),
        ("C7M D6 Bm7 Em7", "0:76:6 6:79:2 8:83:6 14:79:2 16:81:6 22:78:2 24:74:6 32:78:4 36:74:4 40:69:4 44:74:4 48:76:12"), ("Em9 A13 Em9 A13", "0:71:2 2:74:2 6:76:3 10:74:2 12:71:3 16:73:2 18:76:2 22:78:3 26:76:2 28:73:4 32:71:2 34:74:2 38:79:3 42:78:2 44:76:3 48:73:3 51:71:3 54:69:2 56:71:6"),
        ("C7M D6 Bm7 Em7", "0:76:6 6:79:2 8:83:6 14:79:2 16:81:6 22:78:2 24:74:6 32:78:4 36:74:4 40:69:4 44:74:4 48:76:12"), ("C7M D6 Bm7 Em7", "0:79:6 6:76:2 8:74:6 14:76:2 16:78:6 22:81:2 24:86:4 28:83:4 32:81:4 36:78:4 40:74:4 44:78:4 48:79:6 54:78:2 56:76:8"))),
    # Somebody is after you
    HotPursuit=dict(bpm=140, low=.22, swing=0., lead=("bright", .25), bass=tuple((k, (0, 0, 12, 0, 0, 12, 0, 10)[k // 2], 2 if k % 4 else 1) for k in range(0, 16, 2)) + ((1, 0, 1), (9, 0, 1)), keys="stab", drums=dict(kick="0 3 8 11", snare="4 12", rim="7 15", hat="0 2 4 6 8 10 12 14"), loud=1.1, form=(
        ("Dm Dm Bb C", ""), ("Dm Dm Bb C", "0:74:2 4:74:2 8:77:2 10:76:2 12:74:4 16:69:2 20:74:2 24:77:2 26:79:2 28:77:4 32:82:4 36:81:2 38:79:2 40:77:4 44:74:4 48:76:4 52:79:4 56:72:4 60:76:4"), ("Gm Dm Eb A7", "0:82:6 6:79:2 8:74:8 16:81:6 22:77:2 24:74:8 32:82:4 36:79:4 40:75:4 44:79:4 48:81:6 54:79:2 56:76:4 60:73:4"),
        ("Dm Dm Bb C", ""), ("Dm Dm Bb C", "0:74:2 4:74:2 8:77:2 10:76:2 12:74:4 16:69:2 20:74:2 24:77:2 26:79:2 28:77:4 32:82:4 36:81:2 38:79:2 40:77:4 44:74:4 48:76:4 52:79:4 56:72:4 60:76:4"), ("Gm Dm Eb A7", "0:82:6 6:79:2 8:74:8 16:81:6 22:77:2 24:74:8 32:82:4 36:79:4 40:75:4 44:79:4 48:81:6 54:79:2 56:76:4 60:73:4"))))

rng = np.random.default_rng(21); noise = lambda s: rng.standard_normal(int(s * SR))
KICK = np.sin(TAU * np.cumsum(150 * np.exp(-t_(.17) * 34) + 47) / SR) * np.exp(-t_(.17) * 17); SNARE = crunch(hp(noise(.19), 900) * np.exp(-t_(.19) * 22) + .7 * np.sin(TAU * 190 * t_(.19)) * np.exp(-t_(.19) * 32), 22050); RIM = np.sin(TAU * 1650 * t_(.05)) * np.exp(-t_(.05) * 110) + .4 * bp(noise(.05), 1200, 4000) * np.exp(-t_(.05) * 130)
HAT = {k: crunch(hp(noise(.07), 7000) * np.exp(-t_(.07) * d), 22050) for k, d in (("shut", 85), ("open", 38))}
def tone(m, seconds, duty, decay, cut, attack=90, vibrato=0., wide=0.):
    """One held note. wide: a second voice a little out of tune."""
    n = int((seconds + .08) * SR); d = np.arange(n) / SR; f = midi(m) * (1 + vibrato * .0055 * np.sin(TAU * 5.4 * d) * np.clip(d * 4 - .7, 0, 1)); x = pulse(f, n, duty)
    if wide: x = .6 * x + .6 * pulse(f * (1 + wide), n, duty)
    return lp(x, cut) * np.exp(-d * decay) * np.clip(d * attack, 0, 1) * np.clip((seconds + .07 - d) * 28, 0, 1)

def song(name):
    s = SONGS[name]; step = 60 / s["bpm"] / 4; total = int(len(s["form"]) * 64 * step * SR); mix = np.zeros((2, total)); wet = np.zeros((2, total)); kind, duty = s["lead"]; soft = kind == "soft"
    def put(x, at, pan=0., gain=1., send=0.):
        late = s["swing"] if int(at) % 2 else 0.; i = (int((at + late) * step * SR) + np.arange(len(x))) % total          # past the end it goes on at the beginning: a loop without a seam
        for c, g in ((0, 1 - max(pan, 0)), (1, 1 + min(pan, 0))):
            mix[c][i] += x * g * gain
            if send: wet[1 - c][i] += x * g * gain * send
    for k, (chords, tune) in enumerate(s["form"]):
        base = k * 64
        for e in tune.split(): at, m, l = map(int, e.split(":")); put(tone(m, l * step, duty, 1.1 if soft else 1.5, 2600 if soft else 5200, 40 if soft else 120, 1., .004), base + at, -.1, .2 if soft else .2, .45)
        for b, c in enumerate(chords.split()):
            root, upper = CH[c]; root += 12 if root < 34 else 0; bar = base + b * 16
            for at, up, l in s["bass"]: n = int((l * step + .03) * SR); d = np.arange(n) / SR; put(lp(tri(midi(root + up), n) + .22 * pulse(midi(root + up), n, .5), 1400) * np.clip((n / SR - d) * 40, 0, 1) * np.clip(d * 400, 0, 1) * np.exp(-d * 1.8), bar + at, 0., s.get("low", .4))
            if s["keys"] == "pad": [put(tone(m, 15 * step, .5, .5, 1100, 5, 0., .006), bar, (-.6, .6, -.3, .3)[j], .07, .3) for j, m in enumerate(upper)]
            if s["keys"] == "arp":
                for q in range(16): put(tone(upper[(0, 2, 1, 3, 2, 1, 3, 0)[q % 8]] + (12 if tune == "" or q % 8 > 5 else 0), step, .25, 9, 3600), bar + q, .45 * np.sin(q * TAU / 16), .075, .5)
                [put(tone(m, 15 * step, .5, .3, 900, 6, 0., .006), bar, (-.7, .7, -.4, .4)[j], .05) for j, m in enumerate(upper)]
            if s["keys"] == "stab":
                for at in (2, 5, 10, 13) if b % 2 else (2, 6, 10): [put(tone(m, 1.1 * step, .25, 15, 3400, 200), bar + at, (-.55, -.2, .2, .55)[j], .085, .2) for j, m in enumerate(upper)]
            fill = k % 4 == 3 and b == 3; loud = s["loud"]; hits = {q: [int(v) for v in x.split()] for q, x in s["drums"].items()}
            for at in hits["kick"]: put(KICK, bar + at, 0., .62 * loud)
            for at in hits["snare"] + ([14, 15] if fill and hits["snare"] else []): put(SNARE, bar + at, 0., (.2 if at < 14 else .13) * loud, .12)
            for at in hits["rim"]: put(RIM, bar + at, .2, .15 * loud, .2)
            for at in hits["hat"]: put(HAT["open" if at % 8 == 6 else "shut"], bar + at, .3, (.13 if at % 4 == 2 else .07) * loud)
    # an echo of three steps that goes around as well, darker each time
    for turn in range(3): wet = np.stack([lp(np.roll(w, int(3 * step * SR)), 3000) for w in wet[::-1]]) * (.6 if turn else 1.); mix += wet * .5
    mix -= mix.mean(axis=1, keepdims=True); mix = np.tanh(mix / np.sqrt((mix ** 2).mean()) * .24 * 1.25) ; return mix * .82 / np.abs(mix).max()

def save(name):
    x = song(name); p = ASSETS / "Music" / f"{name}.ogg"; meta(p, gid("music", name))
    r = subprocess.run(["ffmpeg", "-v", "error", "-f", "s16le", "-ac", "2", "-ar", str(SR), "-i", "-", "-ar", str(RATE), "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a", "+bitexact", "-c:a", "libvorbis", "-q:a", "4", "-f", "ogg", "-"], input=(x.T * 32767).astype("<i2").tobytes(), capture_output=True)
    if r.returncode: sys.exit(r.stderr.decode())
    write_bytes(p, r.stdout); b = [np.sqrt((np.fft.rfft(x[0] * np.hanning(x.shape[1]))[int(a * x.shape[1] / SR):int(c * x.shape[1] / SR)].__abs__() ** 2).sum()) for a, c in ((20, 150), (150, 600), (600, 2500), (2500, 12000))]
    print(f"{name:12}{x.shape[1] / SR:6.1f} s {len(r.stdout) // 1024:5} KB  loud {20 * np.log10(np.sqrt((x ** 2).mean())):6.1f} dB  low/mid/high/top " + " ".join(f"{20 * np.log10(v / max(b)):5.1f}" for v in b))
def check():
    """Every long or strong note of a tune has to go with its chord: no semitone against a held note, and nothing outside of the song's scale."""
    for name, s in SONGS.items():
        for k, (chords, tune) in enumerate(s["form"]):
            for e in tune.split():
                at, m, l = map(int, e.split(":")); c = chords.split()[at // 16]; tones = [CH[c][0] % 12] + [u % 12 for u in CH[c][1]]
                if l > 2 and at % 4 == 0 and m % 12 not in tones and any((m - u) % 12 in (1, 11) for u in tones): print(f"  {name} part {k} step {at}: note {m} rubs against {c}")
if __name__ == "__main__":
    from concurrent.futures import ProcessPoolExecutor
    check(); names = [n for n in SONGS if n in sys.argv or len(sys.argv) < 2]
    with ProcessPoolExecutor(4) as pool: list(pool.map(save, names))
