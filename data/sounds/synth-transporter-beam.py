#!/usr/bin/env python3
"""Synthesize Ammonite's quiet transporter shimmer for the desktop icon beam-in.

This is the exact shimmer used in the ammonite-wizard-dystopian-wait-v2.mp4
preview (ammonite-splash scripts/render-boot-preview.py): one 0.9 s voice per
icon, six rising sine partials (700 + 330 k Hz, gliding up 160 %), a sin^1.6
swell and a 13 Hz tremolo, panned left to right by column. Twelve voices, one
every 0.18 s (the beam-in's per-icon stagger), are mixed into one file that
the desktop plays once when the first frame of the beam-in is on screen.
Reproducible: fixed random seed.

Writes ammonite-transporter-beam.wav next to this script (48 kHz, 16-bit
stereo); meson installs the Ogg Vorbis encode of it:
  ffmpeg -i ammonite-transporter-beam.wav -c:a libvorbis -q:a 6 ammonite-transporter-beam.oga

SPDX-License-Identifier: GPL-3.0-or-later
"""
import os
import sys
import wave

import numpy as np

SR = 48000
VOICES = 12
GAP = 0.18          # seconds between voices (BEAM_GAP in nautilus-canvas-view.c)
VOICE_DUR = 0.9
PEAK = 0.30         # about -10 dBFS: quiet, like the preview

rng = np.random.default_rng(7)
total = int(((VOICES - 1) * GAP + VOICE_DUR) * SR) + 1
mix = np.zeros((total, 2), np.float64)
for i in range(VOICES):
    n = int(VOICE_DUR * SR)
    u = np.arange(n) / n
    tt = np.arange(n) / SR
    s = np.zeros(n)
    for k in range(6):
        f = (700 + 330 * k) * (1 + 1.6 * u)
        ph = rng.uniform(0, 6.28)
        s += np.sin(2 * np.pi * np.cumsum(f) / SR + ph) / (1 + 0.4 * k)
    s *= (np.sin(np.pi * u) ** 1.6) * (0.55 + 0.45 * np.sin(2 * np.pi * 13 * tt)) * 0.035
    pan = 0.35 + 0.3 * (i // 6)
    a = int(i * GAP * SR)
    mix[a:a + n, 0] += s * (1 - pan) * 1.4
    mix[a:a + n, 1] += s * pan * 1.4

raw_peak = float(np.max(np.abs(mix)))
mix *= PEAK / raw_peak

path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'ammonite-transporter-beam.wav')
pcm = (np.clip(mix, -1, 1) * 32767).astype('<i2')
with wave.open(path, 'wb') as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes(pcm.tobytes())
print(path, f'{total / SR:.2f}s raw_peak={raw_peak:.3f} peak={PEAK:.2f}')
