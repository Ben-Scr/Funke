"""Levels of all sounds: python Tests/sounds.py. Peak and loudness, a click at the seam of loops, a constant offset."""
import sys, wave, pathlib, numpy as np
rows = []
for p in sorted(pathlib.Path("Assets/Audio").glob("*.wav")):
    with wave.open(str(p)) as w: x = np.frombuffer(w.readframes(w.getnframes()), "<i2").astype(float) / 32768; sr = w.getframerate()
    n = sr // 20; e = np.sqrt(np.convolve(x * x, np.ones(n) / n, "valid").max()) if len(x) > n else np.sqrt((x * x).mean())
    f = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2; hz = np.fft.rfftfreq(len(x), 1 / sr); mid = (f * hz).sum() / f.sum()
    seam = abs(x[0] - x[-1]) / (np.abs(np.diff(x)).max() + 1e-9) if "Loop" in p.stem else 0
    rows.append((p.stem, len(x) / sr, np.abs(x).max(), 20 * np.log10(e + 1e-9), mid, seam, x.mean(), max(abs(x[0]), abs(x[-1])) if "Loop" not in p.stem else 0))
print(f"{'sound':14}{'s':>6}{'peak':>6}{'dB':>7}{'Hz':>7}{'seam':>6}{'offset':>8}{'edge':>6}")
for r in rows: print(f"{r[0]:14}{r[1]:6.2f}{r[2]:6.2f}{r[3]:7.1f}{r[4]:7.0f}{r[5]:6.2f}{r[6]:8.3f}{r[7]:6.2f}" + ("  <-- clipped" if r[2] > .98 else "") + ("  <-- seam" if r[5] > 1 else "") + ("  <-- edge" if r[7] > .06 else ""))
