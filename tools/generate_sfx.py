#!/usr/bin/env python3
"""Synthesize the demo's sound effects into assets/sounds/ as 16-bit mono WAV.

    python3 tools/generate_sfx.py [output_dir]

Everything is generated from noise, filters and decaying partials, so the sounds are free to use
and reproducible (fixed random seed). Only the standard library is needed.
"""

import math
import os
import random
import struct
import sys
import wave

RATE = 44100
random.seed(1911)


def silence(seconds):
    return [0.0] * int(seconds * RATE)


def noise(seconds):
    return [random.uniform(-1.0, 1.0) for _ in range(int(seconds * RATE))]


def envelope(signal, attack, decay, hold=0.0):
    """Linear attack, optional hold, then exponential decay with time constant decay (seconds)."""
    out = []
    a = max(1, int(attack * RATE))
    h = int(hold * RATE)
    for i, s in enumerate(signal):
        if i < a:
            g = i / a
        elif i < a + h:
            g = 1.0
        else:
            g = math.exp(-(i - a - h) / (decay * RATE))
        out.append(s * g)
    return out


def lowpass(signal, cutoff):
    alpha = 1.0 - math.exp(-2.0 * math.pi * cutoff / RATE)
    y = 0.0
    out = []
    for s in signal:
        y += alpha * (s - y)
        out.append(y)
    return out


def highpass(signal, cutoff):
    low = lowpass(signal, cutoff)
    return [s - l for s, l in zip(signal, low)]


def bandpass(signal, center, q):
    """RBJ biquad band-pass (constant peak gain)."""
    w = 2.0 * math.pi * center / RATE
    alpha = math.sin(w) / (2.0 * q)
    b0, b1, b2 = alpha, 0.0, -alpha
    a0, a1, a2 = 1.0 + alpha, -2.0 * math.cos(w), 1.0 - alpha
    x1 = x2 = y1 = y2 = 0.0
    out = []
    for x in signal:
        y = (b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2) / a0
        x2, x1 = x1, x
        y2, y1 = y1, y
        out.append(y)
    return out


def partials(seconds, freqs, decays, amps, detune=0.0):
    """Sum of decaying sines: a struck metal object."""
    n = int(seconds * RATE)
    out = [0.0] * n
    for f, d, a in zip(freqs, decays, amps):
        f *= 1.0 + random.uniform(-detune, detune)
        phase = random.uniform(0.0, 2.0 * math.pi)
        step = 2.0 * math.pi * f / RATE
        for i in range(n):
            out[i] += a * math.sin(phase + step * i) * math.exp(-i / (d * RATE))
    return out


def sweep(seconds, start, end, decay):
    """Sine whose pitch glides exponentially from start to end Hz."""
    n = int(seconds * RATE)
    out = []
    phase = 0.0
    for i in range(n):
        t = i / n
        f = start * (end / start) ** t
        phase += 2.0 * math.pi * f / RATE
        out.append(math.sin(phase) * math.exp(-i / (decay * RATE)))
    return out


def mix(*layers, length=None):
    """layers: (signal, gain, offset_seconds)."""
    n = length or max(int(o * RATE) + len(s) for s, _, o in layers)
    out = [0.0] * n
    for signal, gain, offset in layers:
        start = int(offset * RATE)
        for i, s in enumerate(signal):
            if start + i < n:
                out[start + i] += s * gain
    return out


def reverb(signal, seconds, mix_level, damping=3500.0):
    """Small Schroeder reverb: parallel combs into allpasses."""
    tail = signal + silence(seconds)
    combs = [(1557, 0.84), (1617, 0.83), (1491, 0.82), (1422, 0.81), (1277, 0.8), (1356, 0.8)]
    wet = [0.0] * len(tail)
    for delay, feedback in combs:
        buf = [0.0] * delay
        idx = 0
        lp = 0.0
        a = 1.0 - math.exp(-2.0 * math.pi * damping / RATE)
        for i, x in enumerate(tail):
            y = buf[idx]
            lp += a * (y - lp)
            buf[idx] = x + lp * feedback
            idx = (idx + 1) % delay
            wet[i] += y / len(combs)
    for delay, g in ((225, 0.5), (556, 0.5), (441, 0.5)):
        buf = [0.0] * delay
        idx = 0
        for i, x in enumerate(wet):
            b = buf[idx]
            y = -x + b
            buf[idx] = x + b * g
            idx = (idx + 1) % delay
            wet[i] = y
    return [d + w * mix_level for d, w in zip(tail, wet)]


def saturate(signal, drive):
    return [math.tanh(s * drive) / math.tanh(drive) for s in signal]


def finish(signal, peak=0.89, fade=0.01):
    m = max(1e-9, max(abs(s) for s in signal))
    out = [s / m * peak for s in signal]
    f = int(fade * RATE)
    for i in range(min(f, len(out))):
        out[-1 - i] *= i / f
    return out


def trim(signal, threshold=0.0008):
    """Drop the silent end of a clip."""
    end = len(signal)
    while end > 1 and abs(signal[end - 1]) < threshold:
        end -= 1
    return signal[: end + int(0.01 * RATE)]


def write(directory, name, signal):
    path = os.path.join(directory, name)
    with wave.open(path, "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(RATE)
        f.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s)) * 32767)) for s in signal))
    print(f"{path}: {len(signal) / RATE:.2f} s")


# --- Sounds -------------------------------------------------------------------------------------


def click(freq, seconds=0.012, q=4.0, decay=0.002):
    return envelope(bandpass(noise(seconds), freq, q), 0.0002, decay)


def pistol_shot():
    crack = envelope(highpass(noise(0.03), 2500.0), 0.0001, 0.0025)
    body = envelope(lowpass(noise(0.25), 1800.0), 0.0004, 0.035)
    blast = envelope(lowpass(noise(0.5), 500.0), 0.001, 0.09)
    boom = sweep(0.4, 140.0, 38.0, 0.09)
    slide = mix((click(3200.0, 0.02, 3.0, 0.004), 1.0, 0.0), (click(1900.0, 0.02, 4.0, 0.005), 0.8, 0.045))
    dry = mix((crack, 1.2, 0.0), (body, 1.0, 0.0), (blast, 1.4, 0.002), (boom, 1.6, 0.0), (slide, 0.12, 0.018))
    dry = saturate(dry, 2.5)
    return trim(finish(lowpass(reverb(dry, 1.1, 0.55, 2500.0), 9000.0)))


def dry_fire():
    return trim(finish(mix((click(4200.0, 0.02, 5.0, 0.0025), 1.0, 0.0), (click(2400.0, 0.03, 6.0, 0.004), 0.8, 0.004),
                           (click(5200.0, 0.02, 5.0, 0.002), 0.35, 0.09)), 0.6))


def scrape(seconds, start, end):
    """Metal sliding on metal: band-passed noise gliding between two centres."""
    n = int(seconds * RATE)
    source = noise(seconds)
    out = []
    chunk = 256
    for c in range(0, n, chunk):
        t = c / n
        f = start * (end / start) ** t
        out.extend(bandpass(source[c : c + chunk], f, 6.0))
    return [s * (0.4 + 0.6 * math.sin(math.pi * i / n)) for i, s in enumerate(out)]


def ring(freqs, seconds, decay):
    return partials(seconds, freqs, [decay * (1.0 - 0.12 * i) for i in range(len(freqs))],
                    [1.0 / (1 + i) for i in range(len(freqs))], detune=0.01)


def mag_out():
    button = click(3800.0, 0.02, 5.0, 0.003)
    slide = scrape(0.12, 2600.0, 1500.0)
    clatter = mix((ring([1850.0, 3120.0, 4630.0], 0.25, 0.04), 0.4, 0.0), (click(2100.0, 0.03, 3.0, 0.006), 1.0, 0.0))
    return trim(finish(reverb(mix((button, 0.9, 0.0), (slide, 0.35, 0.03), (clatter, 0.6, 0.14)), 0.3, 0.2)))


def mag_in():
    slide = scrape(0.16, 1300.0, 2400.0)
    thump = envelope(sweep(0.12, 220.0, 90.0, 0.03), 0.0005, 0.03)
    seat = mix((click(2900.0, 0.03, 3.0, 0.005), 1.0, 0.0), (ring([1520.0, 2760.0, 4120.0], 0.2, 0.035), 0.35, 0.0),
               (thump, 0.9, 0.0))
    latch = click(4500.0, 0.02, 6.0, 0.002)
    return trim(finish(reverb(mix((slide, 0.3, 0.0), (seat, 1.0, 0.16), (latch, 0.5, 0.19)), 0.3, 0.2)))


def slide_release():
    spring = envelope(scrape(0.05, 3500.0, 2000.0), 0.002, 0.02)
    slam = mix((click(2300.0, 0.03, 2.5, 0.006), 1.0, 0.0), (ring([1280.0, 2410.0, 3570.0, 5230.0], 0.35, 0.06), 0.5, 0.0),
               (envelope(sweep(0.1, 180.0, 80.0, 0.025), 0.0005, 0.025), 0.8, 0.0))
    return trim(finish(reverb(mix((spring, 0.3, 0.0), (slam, 1.0, 0.04)), 0.35, 0.22)))


def casing():
    layers = []
    t = 0.0
    for gain, gap in ((1.0, 0.11), (0.55, 0.085), (0.32, 0.06), (0.18, 0.0)):
        layers.append((ring([4310.0, 6720.0, 9050.0], 0.18, 0.05), gain, t))
        layers.append((click(6000.0, 0.01, 2.0, 0.001), gain * 0.6, t))
        t += gap
    return trim(finish(mix(*layers), 0.5))


def steel_hit():
    impact = envelope(highpass(noise(0.04), 1500.0), 0.0001, 0.004)
    plate = partials(1.4, [612.0, 1187.0, 1843.0, 2491.0, 3320.0], [0.55, 0.4, 0.3, 0.22, 0.15],
                     [1.0, 0.7, 0.55, 0.4, 0.25], detune=0.03)
    return trim(finish(reverb(mix((impact, 1.0, 0.0), (plate, 0.8, 0.0)), 0.6, 0.25)))


def dirt_hit():
    thud = envelope(lowpass(noise(0.15), 700.0), 0.0008, 0.025)
    debris = [s * (random.random() < 0.02) for s in envelope(highpass(noise(0.25), 3000.0), 0.002, 0.06)]
    return trim(finish(mix((thud, 1.0, 0.0), (bandpass(debris, 5000.0, 1.0), 2.0, 0.005)), 0.7))


def target_reset():
    spring = scrape(0.25, 900.0, 1800.0)
    clunk = mix((envelope(sweep(0.15, 140.0, 70.0, 0.04), 0.001, 0.04), 1.0, 0.0),
                (ring([780.0, 1530.0, 2240.0], 0.4, 0.09), 0.25, 0.0))
    return trim(finish(reverb(mix((spring, 0.25, 0.0), (clunk, 1.0, 0.22)), 0.4, 0.25), 0.7))


def footstep():
    return trim(finish(mix((envelope(lowpass(noise(0.12), 900.0), 0.003, 0.02), 1.0, 0.0),
                           (envelope(highpass(noise(0.08), 2500.0), 0.002, 0.012), 0.25, 0.01)), 0.5))


def pump():
    """Pump action: the forend racks back and slams forward, two clacks with a scrape between."""

    def clack(freq, ring_freqs):
        return mix((click(freq, 0.03, 2.0, 0.005), 1.0, 0.0), (ring(ring_freqs, 0.2, 0.04), 0.35, 0.0),
                   (envelope(sweep(0.08, 160.0, 90.0, 0.02), 0.0005, 0.02), 0.6, 0.0))

    back = mix((envelope(scrape(0.09, 1800.0, 2600.0), 0.004, 0.04), 0.35, 0.0),
               (clack(2100.0, [1150.0, 2280.0, 3410.0]), 1.0, 0.08))
    forward = mix((envelope(scrape(0.08, 2600.0, 1700.0), 0.004, 0.035), 0.35, 0.0),
                  (clack(2500.0, [1320.0, 2560.0, 3900.0]), 1.0, 0.07))
    return trim(finish(reverb(mix((back, 1.0, 0.0), (forward, 1.0, 0.2)), 0.3, 0.2)))


def shell_in():
    """A shell thumbed into the tube: plastic scuff, then the click of the carrier."""
    scuff = envelope(bandpass(noise(0.07), 1400.0, 1.2), 0.005, 0.025)
    latch = mix((click(3100.0, 0.02, 3.0, 0.003), 1.0, 0.0), (ring([1900.0, 3700.0], 0.12, 0.03), 0.25, 0.0))
    return trim(finish(mix((scuff, 0.5, 0.0), (latch, 1.0, 0.055)), 0.6))


def start_beep():
    """Shot timer start signal: a short, loud square-ish beep."""
    n = int(0.3 * RATE)
    tone = [math.tanh(3.0 * math.sin(2.0 * math.pi * 2400.0 * i / RATE)) for i in range(n)]
    return finish(envelope(tone, 0.003, 1.0, hold=0.25), 0.6)


SOUNDS = {
    "pistol_shot.wav": pistol_shot,
    "dry_fire.wav": dry_fire,
    "mag_out.wav": mag_out,
    "mag_in.wav": mag_in,
    "slide_release.wav": slide_release,
    "casing.wav": casing,
    "steel_hit.wav": steel_hit,
    "dirt_hit.wav": dirt_hit,
    "target_reset.wav": target_reset,
    "footstep.wav": footstep,
    "pump.wav": pump,
    "shell_in.wav": shell_in,
    "start_beep.wav": start_beep,
}

if __name__ == "__main__":
    out_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "assets", "sounds")
    os.makedirs(out_dir, exist_ok=True)
    for name, make in SOUNDS.items():
        write(out_dir, name, make())
