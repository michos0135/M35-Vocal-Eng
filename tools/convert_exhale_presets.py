#!/usr/bin/env python3
"""Create approximate M35 presets from EXHALE NKA names and mode metadata.

The source NKA files are Kontakt arrays, not M35 JSON. This tool deliberately
reads only the preset names and the mode bits in their category mask. It does
not copy the arrays, instruments, samples, or resource containers into the
output. The generated presets use existing local samples and are approximations,
not reproductions of the original EXHALE audio.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from collections import Counter
from pathlib import Path

SCAN_FILE = "--- SCAN ---.nka"
AUDIO_EXTENSIONS = {".wav", ".aif", ".aiff"}
MODE_BY_CATEGORY_MASK = {
    0x10000000: "NOTES",
    0x20000000: "SLICES",
    0x40000000: "LOOPS",
}
INVALID_FILENAME_CHARACTERS = re.compile(r'[\\/:*?"<>|\x00-\x1f]')


def read_source_values(path: Path) -> list[int]:
    """Read and validate the small, integer-only EXHALE preset array."""
    if path.stat().st_size > 16 * 1024 * 1024:
        raise ValueError(f"Source preset is too large: {path}")
    lines = path.read_text(encoding="ascii").splitlines()
    if not lines or lines[0].strip() != "%presets__buffer":
        raise ValueError(f"Not an EXHALE %presets__buffer array: {path}")
    values: list[int] = []
    for line in lines[1:]:
        if not line.strip():
            continue
        try:
            values.append(int(line.strip()))
        except ValueError as error:
            raise ValueError(f"Non-integer value in {path}: {line!r}") from error
    if len(values) < 22:
        raise ValueError(f"Source preset has no complete header: {path}")
    return values


def read_metadata_names(path: Path) -> list[str]:
    lines = path.read_text(encoding="utf-8").splitlines()
    if not lines or lines[0].lstrip("%!") != "presets__name":
        raise ValueError(f"Not an EXHALE preset-name array: {path}")
    names = [line for line in lines[1:] if line]
    if not names:
        raise ValueError(f"Preset-name array is empty: {path}")
    if len(names) != len(set(names)):
        raise ValueError(f"Preset-name array contains duplicate entries: {path}")
    return names


def mode_for(values: list[int], source: Path) -> str:
    # EXHALE stores the play mode in the high nibble of the category mask.
    # The low bits are tags and are not needed for this approximate conversion.
    mode = MODE_BY_CATEGORY_MASK.get(values[4] & 0xF0000000)
    if mode is None:
        raise ValueError(f"Unknown EXHALE mode/category mask in {source}: 0x{values[4]:08X}")
    return mode


def category_for(name: str, mode: str) -> str:
    if name.startswith("AMB "):
        return "EXHALE Ambient"
    if name.startswith("IND "):
        return "EXHALE Indie"
    return f"EXHALE {mode.title()}"


def safe_filename(value: str) -> str:
    value = INVALID_FILENAME_CHARACTERS.sub("_", value).strip(" .")
    if not value or value in {".", ".."}:
        return "Untitled"
    return value


def discover_samples(samples_root: Path) -> list[Path]:
    files = sorted(
        (path for path in samples_root.rglob("*")
         if path.is_file() and path.suffix.lower() in AUDIO_EXTENSIONS),
        key=lambda path: path.relative_to(samples_root).as_posix(),
    )
    if not files:
        raise ValueError(f"No WAV/AIFF samples found below {samples_root}")
    return files


def make_preset(
    name: str,
    source: Path,
    values: list[int],
    samples_root: Path,
    library_root: Path,
    sample_files: list[Path],
) -> tuple[str, str, dict]:
    mode = mode_for(values, source)
    category = category_for(name, mode)
    digest = hashlib.sha256(name.encode("utf-8")).digest()
    sample = sample_files[int.from_bytes(digest[:4], "big") % len(sample_files)]
    try:
        sample_path = sample.relative_to(library_root).as_posix()
    except ValueError as error:
        raise ValueError(f"Sample is outside the library root: {sample}") from error

    root_note = 48 + int.from_bytes(digest[4:6], "big") % 25
    pitch = int.from_bytes(digest[8:10], "big") % 7 - 3
    volume = round(0.70 + digest[6] / 255.0 * 0.20, 3)
    pan = round((digest[7] / 255.0 * 2.0 - 1.0) * 0.25, 3)
    is_loop = mode == "LOOPS"
    preset_samples = [{
        "file": sample_path,
        "root_note": root_note,
        "volume": volume,
        "pitch": pitch,
        "pan": pan,
        "start": 0.0,
        "end": 1.0,
        "reverse": False,
        "loop": is_loop,
    }]

    slices: list[dict] = []
    midi_mapping: dict[str, int] = {}
    slice_count = 8
    if mode == "SLICES":
        notes = [60, 62, 64, 65, 67, 69, 71, 72]
        for index, note in enumerate(notes):
            slices.append({
                "note": note,
                "sample_index": 0,
                "root_note": note,
                "start": index / len(notes),
                "end": (index + 1) / len(notes),
            })
            midi_mapping[str(note)] = index
    elif mode == "LOOPS":
        slice_count = 8

    preset = {
        "format": "M35_NKA",
        "version": 1,
        "name": name,
        "category": category,
        "author": "M35",
        "description": (
            "Approximate M35 conversion using a local demo sample; "
            f"not the original EXHALE audio. Source: {source.name}"
        ),
        "engine": mode,
        "playback": "LOOP" if is_loop else "ONE_SHOT",
        "samples": preset_samples,
        "slices": slices,
        "midi_mapping": midi_mapping,
        "effects": {
            "reverb": 0.0, "delay": 0.0, "chorus": 0.0, "phaser": 0.0,
            "flanger": 0.0, "distortion": 0.0, "eq_low": 0.0, "eq_mid": 0.0,
            "eq_high": 0.0, "low_pass": 0.0, "high_pass": 0.0, "compressor": 0.0,
        },
        "envelope": {"attack": 0.01, "decay": 0.2, "sustain": 0.8, "release": 0.35},
        "master_volume": 0.8,
        "pitch_shift": 0.0,
        "time_stretch": 1.0,
        "loop_beats": 2.0 + digest[9] % 3 if is_loop else 1.0,
        "slice_count": slice_count,
        "favorite": False,
    }
    return category, mode, preset


def convert(source: Path, metadata: Path, output: Path, samples_root: Path,
            library_root: Path) -> dict:
    source_files = sorted(source.glob("*.nka"), key=lambda path: path.name)
    if not source_files:
        raise ValueError(f"No .nka files found in {source}")
    if output.exists() and any(output.iterdir()):
        raise FileExistsError(f"Output directory is not empty: {output}")

    files_by_stem: dict[str, list[Path]] = {}
    for path in source_files:
        if path.name != SCAN_FILE:
            files_by_stem.setdefault(path.stem, []).append(path)

    selected: list[tuple[str, Path, list[int]]] = []
    used_sources: set[Path] = set()
    for metadata_name in read_metadata_names(metadata):
        candidates = files_by_stem.get(metadata_name, [])
        if not candidates:
            # Be tolerant of a metadata array whose trailing whitespace was
            # normalized, while still rejecting ambiguous matches.
            candidates = [
                path for path in source_files
                if path.name != SCAN_FILE and path.stem.strip() == metadata_name.strip()
            ]
        if len(candidates) != 1:
            raise ValueError(f"Cannot uniquely match metadata preset {metadata_name!r}")
        source_file = candidates[0]
        if source_file in used_sources:
            raise ValueError(f"Source preset was selected more than once: {source_file}")
        used_sources.add(source_file)
        name = metadata_name.strip()
        if not name:
            raise ValueError(f"Empty preset name for {source_file}")
        values = read_source_values(source_file)
        selected.append((name, source_file, values))

    if len({name for name, _, _ in selected}) != len(selected):
        raise ValueError("Converted preset names are not unique")

    sample_files = discover_samples(samples_root)
    output.mkdir(parents=True, exist_ok=True)
    destinations: set[Path] = set()
    modes: Counter[str] = Counter()
    for name, source_file, values in selected:
        category, mode, preset = make_preset(
            name, source_file, values, samples_root, library_root, sample_files
        )
        modes[mode] += 1
        category_directory = output / safe_filename(category)
        category_directory.mkdir(parents=True, exist_ok=True)
        destination = category_directory / f"{safe_filename(name)}.nka"
        if destination in destinations:
            raise ValueError(f"Output filename collision: {destination}")
        destinations.add(destination)
        destination.write_text(
            json.dumps(preset, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
        )

    excluded = sorted(path.name for path in source_files if path not in used_sources)
    return {
        "source_files": len(source_files),
        "converted": len(selected),
        "modes": dict(sorted(modes.items())),
        "excluded": excluded,
        "sample_pool": len(sample_files),
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True,
                        help="Directory containing the flat EXHALE .nka preset files")
    parser.add_argument("--metadata", type=Path, required=True,
                        help="EXHALE Exhale Meta Data/name.nka file")
    parser.add_argument("--output", type=Path, required=True,
                        help="Empty or new output directory for M35 JSON presets")
    parser.add_argument("--samples", type=Path, default=Path("Samples"),
                        help="Existing local sample directory (default: Samples)")
    parser.add_argument("--library-root", type=Path, default=None,
                        help="Root used for portable sample paths (default: parent of Samples)")
    args = parser.parse_args()

    samples_root = args.samples.resolve()
    library_root = (args.library_root.resolve() if args.library_root is not None
                    else samples_root.parent)
    try:
        result = convert(
            args.source.resolve(), args.metadata.resolve(), args.output.resolve(),
            samples_root, library_root,
        )
    except (OSError, ValueError, FileExistsError) as error:
        print(f"error: {error}", file=sys.stderr)
        raise SystemExit(1) from error
    print(json.dumps(result, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
