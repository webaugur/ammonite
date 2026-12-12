#!/usr/bin/env python3
"""Synthesize Ammonite's TNG-style transporter beam-in sound.

Writes ammonite-transporter-beam.wav next to this script (48 kHz, 16-bit
stereo); meson installs the Ogg Vorbis encode of it.  Reproducible: fixed
random seed.  Layers: a shimmering, slightly rising chord of detuned partial
pairs with fast flutter, swept band-pass "sparkle" noise, hundreds of tiny
bell grains, a soft sub hum, and a short synthetic reverb tail.

SPDX-License-Identifier: GPL-3.0-or-later
"""
import os
import sys
import wave

import numpy as np
from scipy import signal

SR = 48000
DUR = 1.85
rng = np.random.default_rng(1701)  # NCC-1701-D
t = np.arange(int(SR * DUR)) / SR
n = t.size


def smooth(x):
    x = np.clip(x, 0.0, 1.0)
    return x * x * (3 - 2 * x)


# Master envelope: swell in (0.18 s), hold, long clean fade from 1.05 s.
env = smooth(t / 0.18) * (1 - smooth((t - 1.05) / 0.75))

# 1. Shimmering chord: detuned partial pairs, gentle upward glide, flutter.
glide = 1.0 + 0.035 * smooth(t / 0.6)
chord = np.zeros(n)
base = [523.25, 659.25, 783.99, 1046.5, 1318.5, 1567.98, 2093.0]
for i, f in enumerate(base):
    amp = 0.9 / (1 + 0.55 * i)
    for det in (-2.2, 2.2):
        phase = 2 * np.pi * np.cumsum((f + det) * glide) / SR
        flutter_hz = rng.uniform(11, 23)
        flutter = 0.55 + 0.45 * np.sin(2 * np.pi * flutter_hz * t + rng.uniform(0, 6.28))
        chord += amp * np.sin(phase + rng.uniform(0, 6.28)) * flutter
chord *= env

# 2. Swept band-pass sparkle noise (STFT mask): centre rises 1.2 -> 5.5 kHz
#    while materializing, then sinks a little as it settles.
noise = rng.standard_normal(n)
f_axis, frames, Z = signal.stft(noise, SR, nperseg=1024, noverlap=768)
for k, ft in enumerate(frames):
    centre = 1200 + 4300 * smooth(ft / 0.9) - 1500 * smooth((ft - 1.0) / 0.7)
    width = 900 + 1400 * smooth(ft / 0.9)
    Z[:, k] *= np.exp(-0.5 * ((f_axis - centre) / width) ** 2)
_, sweep = signal.istft(Z, SR, nperseg=1024, noverlap=768)
sweep = sweep[:n]
sweep = np.pad(sweep, (0, n - sweep.size))
grain_flicker = 0.6 + 0.4 * np.sin(2 * np.pi * 31 * t) * np.sin(2 * np.pi * 7.3 * t)
sweep *= env * grain_flicker
sweep /= np.max(np.abs(sweep)) + 1e-9

# 3. Bell grains: short decaying sines, densest mid-beam.
grains = np.zeros(n)
for _ in range(520):
    start = rng.beta(2.2, 3.0) * 1.45
    s = int(start * SR)
    length = int(rng.uniform(0.006, 0.045) * SR)
    if s + length >= n:
        continue
    gt = np.arange(length) / SR
    f = rng.uniform(2400, 8200)
    g = np.sin(2 * np.pi * f * gt) * np.exp(-gt / rng.uniform(0.004, 0.018))
    grains[s:s + length] += g * rng.uniform(0.2, 1.0)
grains *= smooth(t / 0.12)
grains /= np.max(np.abs(grains)) + 1e-9

# 4. Soft sub hum.
hum = (np.sin(2 * np.pi * 110 * t) + 0.5 * np.sin(2 * np.pi * 55 * t)
       + 0.25 * np.sin(2 * np.pi * 165 * t)) * env * 0.5

chord /= np.max(np.abs(chord)) + 1e-9
dry = 0.42 * chord + 0.25 * sweep + 0.26 * grains + 0.14 * hum

# 5. Stereo shimmer + synthetic reverb (decaying noise impulse response).
out = []
for side in (0, 1):
    ir_t = np.arange(int(0.55 * SR)) / SR
    ir = rng.standard_normal(ir_t.size) * np.exp(-ir_t / 0.16)
    ir[0] = 0
    wet = signal.fftconvolve(dry, ir)[:n]
    wet /= np.max(np.abs(wet)) + 1e-9
    pan = 1 + 0.12 * np.sin(2 * np.pi * 0.9 * t + side * np.pi)
    out.append((0.8 * dry + 0.28 * wet) * pan)
stereo = np.stack(out, axis=1)
# Final 40 ms fade so the tail ends at true silence.
stereo *= (1 - smooth((t - (DUR - 0.04)) / 0.04))[:, None]
stereo *= 0.89 / np.max(np.abs(stereo))  # -1 dBFS peak, never clips

path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'ammonite-transporter-beam.wav')
pcm = (stereo * 32767).astype('<i2')
with wave.open(path, 'wb') as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes(pcm.tobytes())
print(path, f'{DUR:.2f}s peak={np.max(np.abs(stereo)):.3f}')
