#!/usr/bin/env python3
"""Generate original, royalty-free demonstration audio.

The sounds are deterministic formant-synthesis sketches, not recordings of a
performer. The converted preset library is maintained separately by
``convert_exhale_presets.py``. No network access or third-party audio is used.
"""
from __future__ import annotations

import argparse
import json
import math
import random
import struct
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SR = 22050


def write_wav(path: Path, left: list[float], right: list[float] | None = None) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    stereo = right is not None
    with wave.open(str(path), "wb") as output:
        output.setnchannels(2 if stereo else 1)
        output.setsampwidth(2)
        output.setframerate(SR)
        frames = bytearray()
        for index, sample in enumerate(left):
            values = (sample, right[index]) if stereo else (sample,)
            for value in values:
                value = max(-1.0, min(1.0, value))
                frames += struct.pack("<h", int(value * 32767))
        output.writeframes(frames)


def voice(duration: float, f0: float, formants: tuple[float, ...], *,
          stereo: bool = False, reverse: bool = False, rhythm: bool = False,
          seed: int = 1) -> tuple[list[float], list[float] | None]:
    rng = random.Random(seed)
    count = int(duration * SR)
    left: list[float] = []
    right: list[float] = []
    phases = [rng.random() * math.tau for _ in range(8)]
    for index in range(count):
        t = index / SR
        attack = min(1.0, t / 0.08)
        release = min(1.0, (duration - t) / 0.18)
        envelope = max(0.0, attack * release)
        vibrato = 1.0 + 0.006 * math.sin(math.tau * 5.2 * t)
        source = 0.0
        for harmonic in range(1, 9):
            source += math.sin(math.tau * f0 * harmonic * vibrato * t + phases[harmonic - 1]) / (harmonic * 1.4)
        vowel = 0.0
        for formant_index, frequency in enumerate(formants):
            vowel += math.sin(math.tau * frequency * t + phases[formant_index]) * (0.32 / (formant_index + 1))
        gate = 1.0
        if rhythm:
            gate = 0.25 + 0.75 * (1.0 if (t * 2.0) % 1.0 < 0.58 else 0.0)
        noise = rng.uniform(-0.018, 0.018)
        value = envelope * gate * (0.42 * source + vowel + noise) * 0.72
        left.append(value)
        if stereo:
            detuned = 0.0
            for harmonic in range(1, 7):
                detuned += math.sin(math.tau * f0 * 1.003 * harmonic * t + phases[harmonic - 1]) / (harmonic * 1.8)
            right.append(envelope * gate * (0.40 * detuned + vowel * 0.85 + noise) * 0.72)
    if reverse:
        left.reverse()
        if right is not None:
            right.reverse()
    return left, right if stereo else None


def make_samples() -> None:
    samples = {
        "Samples/Vocal/voice01.wav": voice(2.2, 220.0, (730.0, 1090.0, 2440.0), seed=11),
        "Samples/Choir/dark_choir.wav": voice(3.0, 130.81, (420.0, 820.0, 2100.0), stereo=True, seed=22),
        "Samples/Atmosphere/etherium.wav": voice(4.0, 196.0, (510.0, 1430.0, 2800.0), stereo=True, seed=33),
        "Samples/Atmosphere/angel_voice.wav": voice(2.6, 440.0, (850.0, 1220.0, 2900.0), stereo=True, seed=44),
        "Samples/Vocal/reversed_voice.wav": voice(2.2, 220.0, (730.0, 1090.0, 2440.0), reverse=True, seed=11),
        "Samples/Loops/vocal_loop.wav": voice(2.0, 196.0, (650.0, 1100.0, 2500.0), rhythm=True, seed=55),
        "Samples/Vocal/trap_vox.wav": voice(1.8, 174.61, (600.0, 1000.0, 2400.0), rhythm=True, seed=66),
        "Samples/Choir/rnb_choir.wav": voice(2.8, 164.81, (480.0, 900.0, 2200.0), stereo=True, seed=77),
    }
    for name, (left, right) in samples.items():
        write_wav(ROOT / name, left, right)


def sample(file: str, root: int = 60, volume: float = 1.0, **extra) -> dict:
    result = {"file": file, "root_note": root, "volume": volume}
    result.update(extra)
    return result


def preset(name: str, category: str, engine: str, samples: list[dict], **extra) -> dict:
    result = {
        "format": "M35_NKA",
        "version": 1,
        "name": name,
        "category": category,
        "author": "M35",
        "description": f"Original M35 demonstration preset: {name}",
        "engine": engine,
        "playback": "ONE_SHOT",
        "samples": samples,
        "slices": [],
        "midi_mapping": {},
        "effects": {
            "reverb": 0.0, "delay": 0.0, "chorus": 0.0, "phaser": 0.0,
            "flanger": 0.0, "distortion": 0.0, "eq_low": 0.0, "eq_mid": 0.0,
            "eq_high": 0.0, "low_pass": 0.0, "high_pass": 0.0, "compressor": 0.0,
        },
        "envelope": {"attack": 0.01, "decay": 0.2, "sustain": 0.8, "release": 0.35},
        "master_volume": 0.9,
        "pitch_shift": 0.0,
        "time_stretch": 1.0,
        "loop_beats": 1.0,
        "slice_count": 8,
        "favorite": False,
    }
    result.update(extra)
    return result


def make_presets() -> None:
    presets = {
        "Presets/Ambient/Etherium.nka": preset(
            "Etherium", "Ambient", "LOOPS",
            [sample("Samples/Atmosphere/etherium.wav", 60, 0.82, loop=True)],
            playback="LOOP", loop_beats=2.0,
            effects={"reverb": 0.55, "delay": 0.25, "chorus": 0.18, "phaser": 0.0,
                     "flanger": 0.0, "distortion": 0.0, "eq_low": -0.1, "eq_mid": 0.0,
                     "eq_high": 0.15, "low_pass": 0.0, "high_pass": 0.08, "compressor": 0.0},
            envelope={"attack": 0.4, "decay": 0.5, "sustain": 0.75, "release": 1.8},
        ),
        "Presets/Choir/Dark Choir.nka": preset(
            "Dark Choir", "Choir", "NOTES", [sample("Samples/Choir/dark_choir.wav", 48, 0.9)],
            effects={"reverb": 0.5, "delay": 0.08, "chorus": 0.22, "phaser": 0.0,
                     "flanger": 0.0, "distortion": 0.0, "eq_low": 0.15, "eq_mid": -0.1,
                     "eq_high": -0.15, "low_pass": 0.12, "high_pass": 0.05, "compressor": 0.15},
            envelope={"attack": 0.08, "decay": 0.4, "sustain": 0.8, "release": 1.2},
        ),
        "Presets/Ambient/Vocal Atmosphere.nka": preset(
            "Vocal Atmosphere", "Ambient", "LOOPS", [sample("Samples/Atmosphere/angel_voice.wav", 72, 0.65, loop=True)],
            playback="LOOP", loop_beats=4.0, time_stretch=1.35,
            effects={"reverb": 0.65, "delay": 0.18, "chorus": 0.12, "phaser": 0.08,
                     "flanger": 0.0, "distortion": 0.0, "eq_low": 0.0, "eq_mid": 0.1,
                     "eq_high": 0.2, "low_pass": 0.0, "high_pass": 0.12, "compressor": 0.0},
            envelope={"attack": 0.6, "decay": 0.8, "sustain": 0.7, "release": 2.0},
        ),
        "Presets/Choir/Angel Voice.nka": preset(
            "Angel Voice", "Choir", "NOTES", [sample("Samples/Atmosphere/angel_voice.wav", 72, 0.72)],
            effects={"reverb": 0.62, "delay": 0.12, "chorus": 0.1, "phaser": 0.0,
                     "flanger": 0.0, "distortion": 0.0, "eq_low": -0.1, "eq_mid": 0.0,
                     "eq_high": 0.25, "low_pass": 0.0, "high_pass": 0.08, "compressor": 0.0},
            envelope={"attack": 0.12, "decay": 0.35, "sustain": 0.82, "release": 1.5},
        ),
        "Presets/Experimental/Reversed Voice.nka": preset(
            "Reversed Voice", "Experimental", "SLICES",
            [sample("Samples/Vocal/reversed_voice.wav", 60, 0.85, reverse=True)],
            slices=[
                {"note": 60, "sample_index": 0, "root_note": 60, "start": 0.0, "end": 0.25},
                {"note": 62, "sample_index": 0, "root_note": 62, "start": 0.25, "end": 0.5},
                {"note": 64, "sample_index": 0, "root_note": 64, "start": 0.5, "end": 0.75},
                {"note": 65, "sample_index": 0, "root_note": 65, "start": 0.75, "end": 1.0},
            ],
            midi_mapping={"60": 0, "62": 1, "64": 2, "65": 3}, slice_count=4,
            effects={"reverb": 0.35, "delay": 0.28, "chorus": 0.0, "phaser": 0.18,
                     "flanger": 0.12, "distortion": 0.0, "eq_low": 0.0, "eq_mid": 0.0,
                     "eq_high": 0.1, "low_pass": 0.08, "high_pass": 0.1, "compressor": 0.0},
            envelope={"attack": 0.005, "decay": 0.15, "sustain": 0.65, "release": 0.5},
        ),
        "Presets/Vocal Chops/Vocal Chops.nka": preset(
            "Vocal Chops", "Vocal Chops", "SLICES", [sample("Samples/Loops/vocal_loop.wav", 60, 0.9)],
            slice_count=8, midi_mapping={"60": 0, "62": 2, "64": 4, "65": 6},
            effects={"reverb": 0.18, "delay": 0.32, "chorus": 0.0, "phaser": 0.0,
                     "flanger": 0.08, "distortion": 0.08, "eq_low": 0.0, "eq_mid": 0.1,
                     "eq_high": 0.0, "low_pass": 0.0, "high_pass": 0.08, "compressor": 0.2},
            envelope={"attack": 0.0, "decay": 0.08, "sustain": 0.55, "release": 0.12},
        ),
        "Presets/Loops/Vocal Loop.nka": preset(
            "Vocal Loop", "Loops", "LOOPS", [sample("Samples/Loops/vocal_loop.wav", 60, 0.85, loop=True)],
            playback="LOOP", loop_beats=4.0,
            effects={"reverb": 0.22, "delay": 0.2, "chorus": 0.08, "phaser": 0.0,
                     "flanger": 0.0, "distortion": 0.0, "eq_low": 0.0, "eq_mid": 0.0,
                     "eq_high": 0.1, "low_pass": 0.0, "high_pass": 0.05, "compressor": 0.15},
            envelope={"attack": 0.01, "decay": 0.1, "sustain": 0.9, "release": 0.2},
        ),
        "Presets/Trap/Trap Vox.nka": preset(
            "Trap Vox", "Trap", "NOTES", [sample("Samples/Vocal/trap_vox.wav", 57, 0.9)],
            effects={"reverb": 0.28, "delay": 0.35, "chorus": 0.0, "phaser": 0.0,
                     "flanger": 0.0, "distortion": 0.12, "eq_low": 0.15, "eq_mid": 0.0,
                     "eq_high": -0.1, "low_pass": 0.08, "high_pass": 0.12, "compressor": 0.35},
            envelope={"attack": 0.0, "decay": 0.12, "sustain": 0.7, "release": 0.25},
        ),
        "Presets/R&B/RnB Choir.nka": preset(
            "RnB Choir", "R&B", "NOTES", [sample("Samples/Choir/rnb_choir.wav", 52, 0.82)],
            effects={"reverb": 0.42, "delay": 0.16, "chorus": 0.25, "phaser": 0.0,
                     "flanger": 0.0, "distortion": 0.0, "eq_low": 0.2, "eq_mid": 0.05,
                     "eq_high": 0.1, "low_pass": 0.05, "high_pass": 0.05, "compressor": 0.22},
            envelope={"attack": 0.06, "decay": 0.3, "sustain": 0.82, "release": 0.9},
        ),
    }
    for name, value in presets.items():
        path = ROOT / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--demo-presets", action="store_true",
        help="Also write the original nine demo presets; do not use this for the converted default library",
    )
    args = parser.parse_args()
    make_samples()
    if args.demo_presets:
        make_presets()
    for directory in [
        "Presets/Custom", "Samples/Choir", "Samples/Vocal", "Samples/Atmosphere",
        "Samples/Loops", "Samples/Custom",
    ]:
        path = ROOT / directory
        path.mkdir(parents=True, exist_ok=True)
        (path / ".gitkeep").touch()
    preset_count = len(list((ROOT / "Presets").rglob("*.nka")))
    print(
        f"Generated {len(list((ROOT / 'Samples').rglob('*.wav')))} original demo samples; "
        f"preset library contains {preset_count} presets"
    )


if __name__ == "__main__":
    main()
