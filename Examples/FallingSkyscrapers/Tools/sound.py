"""Rebuild the six mono game cues with Python's standard library."""

import io
import math
import random
import struct
import wave
from pathlib import Path

RATE = 32000
OUTPUT = Path(__file__).resolve().parents[1] / "Assets" / "Audio"


class Cue:
    def __init__(self, name, seconds):
        self.path = OUTPUT / f"{name}.wav"
        self.samples = [0.0] * round(RATE * seconds)
        self.rng = random.Random(name)

    def layer(self, start, duration, level, source, attack, decay):
        offset = round(start * RATE)
        frames = round(duration * RATE)
        for i in range(frames):
            t = i / RATE
            fade = min(1, t / attack, (frames - 1 - i) / (RATE * .012))
            self.samples[offset + i] += level * source(t) * fade * math.exp(-decay * t / duration)

    def tone(self, start, duration, level, hz, slide=0, attack=.002, decay=5):
        def oscillator(t):
            return math.sin(math.tau * t * (hz + .5 * slide * t / duration))
        self.layer(start, duration, level, oscillator, attack, decay)

    def noise(self, start, duration, level, low, high, attack=.002, decay=5):
        # Two one-pole filters shape anything from low rubble to high spray.
        a, b = [1 - math.exp(-math.tau * freq / RATE) for freq in (low, high)]
        slow = fast = 0

        def band(_):
            nonlocal slow, fast
            sample = self.rng.uniform(-1, 1)
            slow += a * (sample - slow)
            fast += b * (sample - fast)
            return fast - slow
        self.layer(start, duration, level, band, attack, decay)

    def save(self):
        # Gently saturate the transients before leaving some headroom for mixing.
        signal = [math.tanh(s) for s in self.samples]
        scale = 25800 / max(map(abs, signal))
        pcm = struct.pack(f"<{len(signal)}h", *(round(s * scale) for s in signal))
        data = io.BytesIO()
        with wave.open(data, "wb") as stream:
            stream.setparams((1, 2, RATE, 0, "NONE", "NONE"))
            stream.writeframes(pcm)
        if not self.path.exists() or self.path.read_bytes() != data.getvalue():
            tmp = self.path.with_suffix(".tmp")
            tmp.write_bytes(data.getvalue())
            tmp.replace(self.path)


def start():
    horn = Cue("Start", .46)
    for when, length, pitch in [(0, .13, 392), (.19, .22, 440)]:
        for partial, level in [(1, .31), (2, .26), (3, .11), (4, .04), (1.25, .17)]:
            horn.tone(when, length, level, pitch * partial, -9 * partial, .015, .8)
    horn.save()


def release():
    latch = Cue("Release", .82)
    for when, pitch in [(0, 620), (.09, 390)]:
        latch.noise(when, .09, .6, 450, 4900)
        for ratio, level in [(1, .35), (2.72, .19), (4.11, .13)]:
            latch.tone(when, .23, level, pitch * ratio)
    latch.noise(.09, .71, 2.4, 90, 840, attack=.36, decay=1.5)
    latch.noise(.16, .6, .35, 760, 3400, attack=.34, decay=1.75)
    latch.save()


def collision(crash):
    hit = Cue("Crash" if crash else "Impact", .62 if crash else 1.05)
    duration = .39 if crash else .84
    hit.tone(0, duration, 1.15, 126 if crash else 84, -54)
    hit.tone(0, .16, .5, 245, -165)
    hit.noise(0, duration, 4, 48, 480)
    hit.noise(0, .26, 1.2, 430, 6600)
    if crash:
        hit.tone(.035, .46, .42, 740, -180)
    for _ in range(24 if crash else 46):
        fraction = hit.rng.random()
        when = .03 + duration * fraction**2
        level = hit.rng.uniform(.25, .8) * (1 - .75 * fraction)
        hit.noise(when, .07, level, 1400, 7900)
        hit.tone(when, .14, level * .33, hit.rng.uniform(180, 1250), -70)
    hit.save()


def splash():
    water = Cue("Splash", .98)
    water.tone(0, .32, .55, 190, -125)
    water.noise(0, .48, 2.6, 75, 710, attack=.035)
    water.noise(.03, .94, .96, 330, 5300, attack=.12, decay=3)
    for _ in range(42):
        pitch = water.rng.uniform(260, 1450)
        water.tone(water.rng.uniform(.02, .83), .105, .13, pitch, .76 * pitch)
    water.save()


def win():
    bell = Cue("Win", 1.12)
    for when, pitch in [(0, 523), (.105, 659), (.21, 784), (.37, 1047)]:
        for ratio, level in [(1, .41), (2, .12), (3.01, .05)]:
            bell.tone(when, .74, level, pitch * ratio, attack=.006)
    bell.save()


if __name__ == "__main__":
    OUTPUT.mkdir(parents=True, exist_ok=True)
    start()
    release()
    collision(crash=False)
    collision(crash=True)
    splash()
    win()
