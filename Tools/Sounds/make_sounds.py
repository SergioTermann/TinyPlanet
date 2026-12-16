"""Synthesizes every sound effect in Tiny Planet (all original: noise, oscillators and envelopes, no samples).

Writes 16-bit mono WAV files to Tools/Sounds/wav/. Content/Python/setup_project.py (step "sounds") imports them
into /Game/Audio as S_<Name>; names ending in a loop marker are imported looping. Loops are built to be seamless:
their noise is shaped in the frequency domain (so it wraps around) and every modulation completes whole cycles.

Usage: python3 -I Tools/Sounds/make_sounds.py
"""
import os
import sys
import wave

import numpy as np
from scipy import signal

SR = 44100
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "wav")
rng = np.random.default_rng(20261216)

# Loops (imported with looping on); everything else is a one-shot
LOOPS = {"TestTone", "Wind", "Waves", "Jetpack", "CarEngine", "BoatMotor", "PlaneEngine", "Rocket", "Tap", "Radio", "Underwater"}


# ---------------------------------------------------------------- helpers
def t_of(sec, sr=SR):
    return np.arange(int(sec * sr)) / sr


def white(n):
    return rng.standard_normal(n)


def band(x, lo, hi, order=2, sr=SR):
    lo = max(lo, 10.0)
    hi = min(hi, sr / 2 * 0.95)
    sos = signal.butter(order, [lo, hi], btype="band", fs=sr, output="sos")
    return signal.sosfilt(sos, x)


def lowpass(x, f, order=2, sr=SR):
    return signal.sosfilt(signal.butter(order, min(f, sr / 2 * 0.95), btype="low", fs=sr, output="sos"), x)


def highpass(x, f, order=2, sr=SR):
    return signal.sosfilt(signal.butter(order, f, btype="high", fs=sr, output="sos"), x)


def env_ad(n, attack, decay_tau, sr=SR):
    t = np.arange(n) / sr
    a = np.clip(t / max(attack, 1e-4), 0, 1)
    return a * np.exp(-np.maximum(t - attack, 0) / decay_tau)


def fade(x, fin=0.003, fout=0.01, sr=SR):
    x = x.copy()
    a, b = int(fin * sr), int(fout * sr)
    if a:
        x[:a] *= np.linspace(0, 1, a)
    if b:
        x[-b:] *= np.linspace(1, 0, b)
    return x


def norm(x, peak=0.89):
    m = np.max(np.abs(x))
    return x * (peak / m) if m > 0 else x


def loop_noise(sec, shape, sr=SR):
    """Periodic noise: random phases with a magnitude shape(f) -> wraps around with no seam."""
    n = int(sec * sr)
    f = np.fft.rfftfreq(n, 1 / sr)
    mag = shape(np.maximum(f, 1.0))
    mag[0] = 0
    ph = rng.uniform(0, 2 * np.pi, len(f))
    x = np.fft.irfft(mag * np.exp(1j * ph), n)
    return x / np.max(np.abs(x))


def bandshape(lo, hi, tilt=0.0):
    def s(f):
        g = 1.0 / np.sqrt(1 + (lo / f) ** 4) / np.sqrt(1 + (f / hi) ** 4)
        return g * f ** tilt
    return s


def periodic_lfo(n, cycles, phase=0.0):
    return np.sin(2 * np.pi * cycles * np.arange(n) / n + phase)


def tone(freq, sec, sr=SR, shape="sine"):
    """freq: number or array (per-sample Hz)."""
    n = int(sec * sr)
    f = np.full(n, freq, float) if np.isscalar(freq) else np.asarray(freq, float)[:n]
    ph = 2 * np.pi * np.cumsum(f) / sr
    if shape == "sine":
        return np.sin(ph)
    if shape == "tri":
        return 2 / np.pi * np.arcsin(np.sin(ph))
    if shape == "saw":
        return 2 * ((ph / (2 * np.pi)) % 1.0) - 1
    if shape == "square":
        return np.sign(np.sin(ph))
    raise ValueError(shape)


def write(name, x, sr=SR, peak=0.89):
    os.makedirs(OUT, exist_ok=True)
    x = norm(x, peak)
    if name not in LOOPS:
        x = fade(x)
    d = np.clip(x * 32767, -32768, 32767).astype("<i2")
    with wave.open(os.path.join(OUT, name + ".wav"), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(d.tobytes())
    print(f"{name:14s} {len(x) / sr:5.2f}s {'loop' if name in LOOPS else ''}")


# ---------------------------------------------------------------- footsteps
def step_grass(i):
    n = int(0.16 * SR)
    x = band(white(n), 900 + 200 * i, 5000) * env_ad(n, 0.004, 0.035)
    x += 0.5 * band(white(n), 200, 900) * env_ad(n, 0.002, 0.02)
    crunch = band(white(n), 3000, 9000) * (rng.random(n) < 0.02) * env_ad(n, 0.001, 0.05)
    return x + 0.6 * crunch


def step_wood(i):
    n = int(0.18 * SR)
    t = np.arange(n) / SR
    f0 = 150 + 18 * i
    body = np.sin(2 * np.pi * f0 * t) * np.exp(-t / 0.035) + 0.5 * np.sin(2 * np.pi * f0 * 2.7 * t) * np.exp(-t / 0.015)
    click = band(white(n), 1500, 6000) * env_ad(n, 0.0005, 0.006)
    return body + 0.7 * click


def step_hard(i):
    n = int(0.14 * SR)
    t = np.arange(n) / SR
    click = band(white(n), 2500 + 300 * i, 9000) * env_ad(n, 0.0003, 0.008)
    thud = np.sin(2 * np.pi * (110 + 10 * i) * t) * np.exp(-t / 0.02)
    return click + 0.6 * thud


def step_sand(i):
    n = int(0.2 * SR)
    grains = band(white(n), 1500, 7000) * (0.4 + (rng.random(n) < 0.08))
    return grains * env_ad(n, 0.012, 0.05)


def step_water(i):
    n = int(0.3 * SR)
    x = band(white(n), 400, 3500) * env_ad(n, 0.01, 0.07)
    t = np.arange(n) / SR
    for k in range(3):
        t0 = 0.03 + 0.05 * k + 0.02 * rng.random()
        f = 700 + 500 * rng.random()
        m = t >= t0
        tt = t[m] - t0
        x[m] += 0.5 * np.sin(2 * np.pi * (f + 2500 * tt) * tt) * np.exp(-tt / 0.02)
    return x


# ---------------------------------------------------------------- body
def jump():
    n = int(0.28 * SR)
    t = np.arange(n) / SR
    x = white(n)
    # a short breathy whoosh that rises
    out = np.zeros(n)
    for a, b in ((0, n // 2), (n // 2, n)):
        out[a:b] = band(x[a:b], 500 + 1600 * a / n, 2500 + 3000 * a / n)
    return out * env_ad(n, 0.04, 0.08)


def land(hard=False):
    n = int((0.45 if hard else 0.3) * SR)
    t = np.arange(n) / SR
    thud = np.sin(2 * np.pi * (70 if hard else 95) * t * (1 - 0.3 * t)) * np.exp(-t / (0.09 if hard else 0.05))
    dust = band(white(n), 300, 3000) * env_ad(n, 0.002, 0.06 if hard else 0.035)
    return thud + (0.8 if hard else 0.5) * dust


def splash(big=True):
    n = int((1.1 if big else 0.5) * SR)
    t = np.arange(n) / SR
    x = band(white(n), 300, 6000) * env_ad(n, 0.005, 0.18 if big else 0.08)
    # bubbles: little rising chirps
    for _ in range(18 if big else 7):
        t0 = rng.uniform(0.03, 0.6 if big else 0.25)
        f = rng.uniform(500, 1500)
        m = (t >= t0) & (t < t0 + 0.06)
        tt = t[m] - t0
        x[m] += 0.35 * np.sin(2 * np.pi * (f + 6000 * tt) * tt) * np.exp(-tt / 0.015)
    return x


def swim_stroke(i):
    n = int(0.5 * SR)
    x = band(white(n), 250 + 60 * i, 2200) * env_ad(n, 0.08, 0.12)
    return x + 0.3 * splash(False)[:n] * 0.5


# ---------------------------------------------------------------- objects
def pickup():
    t = t_of(0.22)
    n = len(t)
    a = np.sin(2 * np.pi * 660 * t) * env_ad(n, 0.002, 0.05)
    b = np.zeros(n)
    k = int(0.07 * SR)
    b[k:] = np.sin(2 * np.pi * 990 * t[: n - k]) * env_ad(n - k, 0.002, 0.07)
    return a + b + 0.3 * band(white(n), 2000, 6000) * env_ad(n, 0.001, 0.01)


def drop():
    t = t_of(0.25)
    n = len(t)
    return np.sin(2 * np.pi * 180 * t) * np.exp(-t / 0.04) + 0.5 * band(white(n), 400, 2500) * env_ad(n, 0.001, 0.02)


def throw():
    n = int(0.35 * SR)
    x = white(n)
    out = np.zeros(n)
    seg = n // 6
    for k in range(6):
        out[k * seg:(k + 1) * seg] = band(x[k * seg:(k + 1) * seg], 600 + 500 * k, 2500 + 800 * k)
    return out * env_ad(n, 0.05, 0.1)


def door(opening=True):
    n = int(0.9 * SR)
    t = np.arange(n) / SR
    # the latch, then the swing (air + a faint wooden creak), then (closing) a thump
    latch = np.zeros(n)
    m = int(0.02 * SR)
    latch[m:] = (band(white(n - m), 1800, 7000) * env_ad(n - m, 0.0003, 0.006))
    f = 240 + 40 * np.sin(2 * np.pi * 3 * t) + (60 * t if opening else -60 * t)
    creak = tone(f, 0.9, shape="saw")
    creak = band(creak, 300, 2000) * np.clip((t - 0.08) / 0.1, 0, 1) * np.exp(-np.maximum(t - 0.2, 0) / 0.25) * 0.18
    air = band(white(n), 200, 1200) * np.clip((t - 0.05) / 0.15, 0, 1) * np.exp(-t / 0.3) * 0.4
    x = latch + creak + air
    if not opening:
        k = int(0.55 * SR)
        tt = t[: n - k]
        x[k:] += 1.2 * np.sin(2 * np.pi * 90 * tt) * np.exp(-tt / 0.05) + 0.6 * band(white(n - k), 800, 5000) * env_ad(n - k, 0.0005, 0.012)
    return x


def garage_door():
    sec = 3.2
    t = t_of(sec)
    n = len(t)
    motor = tone(60, sec, shape="saw") * 0.5 + tone(120, sec, shape="saw") * 0.3
    motor = lowpass(motor, 600) * (1 + 0.15 * np.sin(2 * np.pi * 7 * t))
    rattle = band(white(n), 1500, 5000) * (0.3 + 0.7 * (np.sin(2 * np.pi * 11 * t) > 0.6))
    e = np.clip(t / 0.25, 0, 1) * np.clip((sec - t) / 0.3, 0, 1)
    return (motor + 0.25 * rattle) * e


def switch():
    n = int(0.06 * SR)
    t = np.arange(n) / SR
    return band(white(n), 2500, 9000) * env_ad(n, 0.0002, 0.004) + 0.5 * np.sin(2 * np.pi * 1800 * t) * np.exp(-t / 0.006)


def ui_click():
    n = int(0.05 * SR)
    t = np.arange(n) / SR
    return np.sin(2 * np.pi * 1400 * t) * np.exp(-t / 0.008) + 0.3 * band(white(n), 3000, 9000) * env_ad(n, 0.0002, 0.003)


def ui_open(up=True):
    t = t_of(0.18)
    f = np.linspace(500, 900, len(t)) if up else np.linspace(800, 450, len(t))
    return tone(f, 0.18, shape="tri") * env_ad(len(t), 0.005, 0.05)


def key(i):
    n = int(0.05 * SR)
    t = np.arange(n) / SR
    return band(white(n), 2000 + 400 * i, 8000) * env_ad(n, 0.0002, 0.005) + 0.4 * np.sin(2 * np.pi * (400 + 60 * i) * t) * np.exp(-t / 0.01)


def chime():
    t = t_of(1.4)
    n = len(t)
    x = np.zeros(n)
    for k, f in enumerate((784, 988, 1175, 1568)):
        s = int(k * 0.09 * SR)
        tt = t[: n - s]
        x[s:] += (np.sin(2 * np.pi * f * tt) + 0.3 * np.sin(2 * np.pi * f * 2.01 * tt)) * np.exp(-tt / 0.45)
    return x


def teleport():
    t = t_of(1.2)
    n = len(t)
    x = np.zeros(n)
    for k in range(12):
        s = int(k * 0.06 * SR)
        f = 400 * 2 ** (k / 5)
        tt = t[: n - s]
        x[s:] += np.sin(2 * np.pi * f * tt) * np.exp(-tt / 0.15) * (1 - k / 14)
    shimmer = band(white(n), 4000, 12000) * np.sin(np.pi * t / 1.2) ** 2 * 0.25
    return x + shimmer


def whoosh():
    n = int(0.7 * SR)
    t = np.arange(n) / SR
    x = white(n)
    out = np.zeros(n)
    seg = n // 10
    for k in range(10):
        c = 400 + 2500 * np.sin(np.pi * k / 9)
        out[k * seg:(k + 1) * seg] = band(x[k * seg:(k + 1) * seg], c * 0.6, c * 1.6)
    return out * np.sin(np.pi * t / t[-1]) ** 2


def boing():
    t = t_of(0.8)
    f = 180 + 260 * np.exp(-t / 0.12) + 25 * np.sin(2 * np.pi * 14 * t) * np.exp(-t / 0.3)
    return tone(f, 0.8, shape="tri") * env_ad(len(t), 0.003, 0.25)


def hiss():
    n = int(2.2 * SR)
    t = np.arange(n) / SR
    x = band(white(n), 1800, 10000) * np.clip(t / 0.08, 0, 1) * np.exp(-np.maximum(t - 0.8, 0) / 0.4)
    rumble = lowpass(white(n), 180) * np.exp(-t / 0.6) * 2
    return x + rumble


def ring():
    # a phone ring: two soft tones trilling, twice
    sec = 2.4
    t = t_of(sec)
    trill = (np.sin(2 * np.pi * 20 * t) > 0).astype(float)
    on = ((t % 1.2) < 0.8).astype(float)
    x = (np.sin(2 * np.pi * 880 * t) + 0.6 * np.sin(2 * np.pi * 1320 * t)) * (0.6 + 0.4 * trill) * on
    return lowpass(x, 4000) * 0.8


def bird(i):
    t = t_of(0.9)
    n = len(t)
    x = np.zeros(n)
    notes = [(0.0, 3200, 4200, 0.08), (0.12, 3800, 3000, 0.07), (0.24, 3400, 4600, 0.1)] if i == 0 else \
            [(0.0, 2500, 3900, 0.05), (0.07, 2500, 3900, 0.05), (0.14, 2500, 3900, 0.05), (0.3, 4200, 2800, 0.14)] if i == 1 else \
            [(0.0, 4500, 3500, 0.12), (0.2, 3600, 4800, 0.06), (0.3, 3600, 4800, 0.06), (0.4, 3600, 4800, 0.06)]
    for t0, f0, f1, d in notes:
        s = int(t0 * SR)
        m = int(d * SR)
        f = np.linspace(f0, f1, m) + 200 * np.sin(2 * np.pi * 45 * np.arange(m) / SR)
        seg = tone(f, d) * np.sin(np.pi * np.arange(m) / m) ** 2
        x[s:s + m] += seg[: len(x[s:s + m])]
    return x


def rocket_launch():
    sec = 4.0
    t = t_of(sec)
    n = len(t)
    roar = lowpass(white(n), 900) * 2 + band(white(n), 900, 4000) * 0.5
    crackle = band(white(n), 2000, 8000) * (rng.random(n) < 0.01) * 3
    e = np.clip(t / 0.6, 0, 1) * np.clip((sec - t) / 1.2, 0, 1)
    ign = np.zeros(n)
    k = int(0.4 * SR)
    ign[:k] = band(white(k), 200, 3000) * env_ad(k, 0.002, 0.1) * 2
    return (roar + crackle) * e + ign


def coin():
    t = t_of(0.35)
    n = len(t)
    x = np.sin(2 * np.pi * 1320 * t) * np.exp(-t / 0.05)
    k = int(0.06 * SR)
    x[k:] += np.sin(2 * np.pi * 1760 * t[: n - k]) * np.exp(-t[: n - k] / 0.12)
    return x


def eat():
    n = int(0.35 * SR)
    x = np.zeros(n)
    for k in range(3):
        s = int((0.02 + 0.1 * k) * SR)
        m = int(0.06 * SR)
        x[s:s + m] += band(white(m), 1500, 6000) * env_ad(m, 0.001, 0.015)
    return x


def pour():
    n = int(1.2 * SR)
    t = np.arange(n) / SR
    x = band(white(n), 800, 4000) * np.clip(t / 0.1, 0, 1) * np.clip((1.2 - t) / 0.2, 0, 1)
    gl = tone(500 + 600 * t, 1.2, shape="sine") * 0.2 * (np.sin(2 * np.pi * 9 * t) > 0.3)
    return x + gl


def camera():
    n = int(0.25 * SR)
    t = np.arange(n) / SR
    a = band(white(n), 2000, 9000) * env_ad(n, 0.0003, 0.006)
    k = int(0.08 * SR)
    a[k:] += band(white(n - k), 1500, 7000) * env_ad(n - k, 0.0003, 0.01)
    return a + 0.3 * np.sin(2 * np.pi * 900 * t) * np.exp(-t / 0.01)


def sweep():
    n = int(0.5 * SR)
    t = np.arange(n) / SR
    return band(white(n), 1500, 7000) * np.sin(np.pi * t / t[-1]) ** 1.5


def strum():
    """A guitar chord (G major), plucked string by string with a Karplus-Strong string model."""
    sec = 2.5
    n = int(sec * SR)
    x = np.zeros(n)
    for k, midi in enumerate((43, 47, 50, 55, 59, 67)):
        f = 440 * 2 ** ((midi - 69) / 12)
        p = int(SR / f)
        buf = rng.uniform(-1, 1, p)
        out = np.zeros(n)
        s0 = int(k * 0.018 * SR)
        for i in range(s0, n):
            j = (i - s0) % p
            nxt = 0.996 * 0.5 * (buf[j] + buf[(j + 1) % p])
            out[i] = buf[j]
            buf[j] = nxt
        x += out * (1.0 - 0.08 * k)
    return lowpass(x, 5000) * np.exp(-t_of(sec) / 1.2)


def page():
    n = int(0.35 * SR)
    t = np.arange(n) / SR
    x = band(white(n), 1200, 8000) * (np.sin(np.pi * t / t[-1]) ** 0.7)
    flick = band(white(n), 2500, 9000) * env_ad(n, 0.0005, 0.01)
    return x * 0.6 + np.roll(flick, int(0.22 * SR))


def shatter():
    sec = 1.0
    t = t_of(sec)
    n = len(t)
    x = band(white(n), 2500, 12000) * env_ad(n, 0.0005, 0.05)
    for _ in range(40):
        t0 = rng.uniform(0.0, 0.45)
        f = rng.uniform(2500, 7500)
        m = (t >= t0) & (t < t0 + 0.15)
        tt = t[m] - t0
        x[m] += rng.uniform(0.2, 0.6) * np.sin(2 * np.pi * f * tt) * np.exp(-tt / rng.uniform(0.01, 0.05))
    return x


def test_tone():
    sec = 2.0
    return np.sin(2 * np.pi * 1000 * t_of(sec))


# ---------------------------------------------------------------- loops
def wind():
    sec = 12.0
    x = loop_noise(sec, bandshape(120, 900, -0.5))
    n = len(x)
    gust = 0.6 + 0.25 * periodic_lfo(n, 2) + 0.15 * periodic_lfo(n, 5, 1.3)
    whistle = loop_noise(sec, lambda f: np.exp(-((f - 700) / 120) ** 2)) * (0.15 + 0.15 * periodic_lfo(n, 3, 0.4))
    return x * gust + whistle


def waves():
    sec = 16.0
    n = int(sec * SR)
    base = loop_noise(sec, bandshape(150, 2500, -0.3))
    hiss_ = loop_noise(sec, bandshape(1500, 8000))
    t = np.arange(n) / n
    # four waves per loop, each a slow rise and a hissing fall (wraps: the fall ends where the next rise starts)
    ph = (t * 4) % 1.0
    fall = np.exp(-(ph - 0.55) / 0.15)
    swell = 0.25 + 0.75 * np.where(ph < 0.55, (ph / 0.55) ** 2, (fall - fall.min()) / (1 - fall.min()) * 1.0)
    return base * swell + 0.35 * hiss_ * swell ** 2


def engine(base, sec, harmonics, rough, lp):
    n = int(sec * SR)
    t = np.arange(n) / SR
    # base is rounded so the loop holds whole cycles
    f = round(base * sec) / sec
    x = np.zeros(n)
    for k, a in harmonics:
        x += a * np.sin(2 * np.pi * f * k * t + rng.uniform(0, 6.28))
    firing = (np.sin(2 * np.pi * f * t) > 0.7).astype(float)
    x += rough * lowpass(firing, lp)
    x += 0.15 * loop_noise(sec, bandshape(200, lp * 2)) * (0.6 + 0.4 * firing)
    return x


def car_engine():
    return engine(42, 4.0, [(1, 1.0), (2, 0.6), (3, 0.35), (4, 0.25), (6, 0.12)], 0.6, 900)


def boat_motor():
    return engine(30, 4.0, [(1, 0.8), (2, 0.7), (3, 0.3), (5, 0.2)], 0.9, 700) + 0.3 * loop_noise(4.0, bandshape(300, 2500)) * (0.7 + 0.3 * periodic_lfo(int(4.0 * SR), 8))


def plane_engine():
    sec = 4.0
    n = int(sec * SR)
    prop = engine(55, sec, [(1, 0.7), (2, 0.5), (4, 0.3), (8, 0.15)], 0.4, 1500)
    air = loop_noise(sec, bandshape(300, 3000))
    return prop + 0.5 * air


def jetpack():
    sec = 3.0
    n = int(sec * SR)
    roar = loop_noise(sec, bandshape(80, 1800, -0.6))
    hiss_ = loop_noise(sec, bandshape(2000, 9000))
    flutter = 0.85 + 0.15 * periodic_lfo(n, 33)
    return roar * flutter + 0.35 * hiss_


def rocket_loop():
    sec = 4.0
    n = int(sec * SR)
    roar = loop_noise(sec, bandshape(40, 1200, -0.8))
    crack = loop_noise(sec, bandshape(1500, 7000)) * (0.5 + 0.5 * (periodic_lfo(n, 47) > 0.5))
    return roar + 0.3 * crack


def tap():
    sec = 4.0
    x = loop_noise(sec, bandshape(500, 6000, -0.2))
    n = len(x)
    return x * (0.85 + 0.15 * periodic_lfo(n, 13)) + 0.3 * loop_noise(sec, lambda f: np.exp(-((f - 1200) / 300) ** 2))


def underwater():
    sec = 8.0
    n = int(sec * SR)
    return loop_noise(sec, bandshape(40, 350, -0.5)) * (0.8 + 0.2 * periodic_lfo(n, 2))


def radio():
    """A short original lo-fi tune for the radio: C - Am - F - G, soft keys, a bass and a brushed beat.
    Exactly 8 bars at 90 bpm so it loops."""
    bpm = 90
    beat = 60 / bpm
    bars = 8
    sec = bars * 4 * beat
    n = int(round(sec * SR))
    t = np.arange(n) / SR
    x = np.zeros(n)

    def note(f, start, dur, amp, shape="tri", tau=0.5):
        s = int(start * SR)
        m = min(int(dur * SR), n - s)
        if m <= 0:
            return
        tt = np.arange(m) / SR
        v = tone(f, m / SR, shape=shape)[:m] * np.exp(-tt / tau) * np.clip(tt / 0.01, 0, 1)
        v[-200:] *= np.linspace(1, 0, min(200, m))
        x[s:s + m] += amp * v

    def hz(midi):
        return 440 * 2 ** ((midi - 69) / 12)

    chords = [[60, 64, 67], [57, 60, 64], [53, 57, 60], [55, 59, 62]]
    bass = [36, 33, 29, 31]
    melody = [72, 74, 76, 79, 76, 74, 72, 69, 72, 71, 69, 67, 69, 71, 72, 74,
              76, 74, 72, 74, 72, 69, 67, 69, 72, 74, 76, 74, 72, 71, 67, 72]
    for b in range(bars):
        c = chords[b % 4]
        t0 = b * 4 * beat
        for k in range(4):
            for m in c:
                note(hz(m), t0 + k * beat, beat * 0.9, 0.12, "tri", 0.35)
        note(hz(bass[b % 4]), t0, beat * 1.8, 0.45, "sine", 0.9)
        note(hz(bass[b % 4] + 7), t0 + 2 * beat, beat * 1.8, 0.35, "sine", 0.9)
        for k in range(4):
            mi = melody[(b * 4 + k) % len(melody)]
            note(hz(mi), t0 + k * beat, beat * 0.95, 0.22, "sine", 0.4)
        for k in range(8):
            s = int((t0 + k * beat / 2) * SR)
            m = int(0.06 * SR)
            if s + m <= n:
                x[s:s + m] += (0.25 if k % 2 else 0.12) * band(white(m), 3000, 10000) * env_ad(m, 0.001, 0.02)
        for k in (0, 2):
            s = int((t0 + k * beat) * SR)
            m = int(0.15 * SR)
            if s + m <= n:
                tt = np.arange(m) / SR
                x[s:s + m] += 0.5 * np.sin(2 * np.pi * (60 + 80 * np.exp(-tt / 0.02)) * tt) * np.exp(-tt / 0.08)
    # a little radio colour: band-limited, with a quiet hiss
    x = band(x, 120, 5000)
    x += 0.01 * loop_noise(sec, bandshape(2000, 8000))[:n]
    return x


def main():
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, "loops.txt"), "w") as f:
        f.write("\n".join(sorted(LOOPS)) + "\n")
    for i in range(4):
        write(f"StepGrass{i + 1}", step_grass(i))
        write(f"StepWood{i + 1}", step_wood(i))
        write(f"StepHard{i + 1}", step_hard(i))
        write(f"StepSand{i + 1}", step_sand(i))
    for i in range(2):
        write(f"StepWater{i + 1}", step_water(i))
        write(f"Swim{i + 1}", swim_stroke(i))
    for i in range(3):
        write(f"Key{i + 1}", key(i), peak=0.6)
        write(f"Bird{i + 1}", bird(i), peak=0.7)
    write("Jump", jump())
    write("Land", land())
    write("LandHard", land(True))
    write("Splash", splash())
    write("SplashSmall", splash(False))
    write("Pickup", pickup(), peak=0.7)
    write("Drop", drop())
    write("Throw", throw())
    write("DoorOpen", door(True))
    write("DoorClose", door(False))
    write("GarageDoor", garage_door())
    write("Switch", switch(), peak=0.7)
    write("Click", ui_click(), peak=0.5)
    write("UIOpen", ui_open(True), peak=0.5)
    write("UIClose", ui_open(False), peak=0.5)
    write("Chime", chime(), peak=0.7)
    write("Teleport", teleport(), peak=0.8)
    write("Whoosh", whoosh())
    write("Boing", boing())
    write("Hiss", hiss())
    write("Ring", ring(), peak=0.6)
    write("RocketLaunch", rocket_launch())
    write("Coin", coin(), peak=0.6)
    write("Eat", eat(), peak=0.7)
    write("Pour", pour(), peak=0.7)
    write("Camera", camera(), peak=0.7)
    write("Sweep", sweep(), peak=0.6)
    write("Wind", wind())
    write("Waves", waves())
    write("CarEngine", car_engine())
    write("BoatMotor", boat_motor())
    write("PlaneEngine", plane_engine())
    write("Jetpack", jetpack())
    write("Rocket", rocket_loop())
    write("Tap", tap())
    write("Underwater", underwater())
    write("Radio", radio(), peak=0.7)
    write("Strum", strum(), peak=0.8)
    write("Page", page(), peak=0.6)
    write("Shatter", shatter(), peak=0.8)
    write("TestTone", test_tone(), peak=0.5)


if __name__ == "__main__":
    main()
