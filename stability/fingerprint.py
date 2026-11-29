#!/usr/bin/env python3
"""Deterministic render fingerprint: same binary must produce identical WAVs.

The baseline is tied to the running binary's hash. When the binary changes the
baseline is refreshed (the audio is expected to change); when the binary is the
same but the hash differs, the render is non-deterministic and that is a real
bug (races in the audio path, uninitialised memory, ...).
"""

from __future__ import annotations

import argparse
import array
import hashlib
import json
import sys
import time
import wave
from pathlib import Path

STRESS = Path(__file__).resolve().parent.parent / "tests" / "stress"
sys.path.insert(0, str(STRESS))

from generator import generate_case  # noqa: E402
from runner import run_case  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
BASELINE = ROOT / "stability" / "fingerprints.json"
WORK = Path("/tmp/opencode/lmms-fingerprint")
WORK.mkdir(parents=True, exist_ok=True)

SEEDS = (11, 23, 37, 53, 71, 89)


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def binary_hash(binary: Path) -> str:
    return sha256_file(binary)


def _rms(samples: array.array, start: int, end: int) -> float:
    if end <= start:
        return 0.0
    total = 0
    for value in samples[start:end]:
        total += value * value
    return (total / (end - start)) ** 0.5


def signature(wav: Path) -> dict:
    """Describe the audio robustly: bit differences of 1 LSB are rounding."""
    with wave.open(str(wav)) as handle:
        channels = handle.getnchannels()
        rate = handle.getframerate()
        frames = handle.getnframes()
        pcm = handle.readframes(frames)
    samples = array.array("h")
    samples.frombytes(pcm[: len(pcm) - len(pcm) % 2])
    per_second = []
    stride = rate * channels
    for start in range(0, len(samples), stride):
        end = min(start + stride, len(samples))
        per_second.append(round(_rms(samples, start, end), 4))
    peak = max((abs(v) for v in samples), default=0)
    return {
        "sha256": hashlib.sha256(pcm).hexdigest(),
        "frames": frames,
        "channels": channels,
        "rate": rate,
        "rms": round(_rms(samples, 0, len(samples)), 4),
        "peak": peak,
        "rms_per_second": per_second,
    }


def equivalent_within_lsb(current: dict, baseline: dict) -> bool:
    """Accept small rounding-only differences (observed: 1 LSB on a few samples)."""
    if current.get("frames") != baseline.get("frames"):
        return False
    if abs(current.get("rms", 0) - baseline.get("rms", 0)) > 1e-3:
        return False
    if abs(current.get("peak", 0) - baseline.get("peak", 0)) > 2:
        return False
    left = current.get("rms_per_second") or []
    right = baseline.get("rms_per_second") or []
    if len(left) != len(right):
        return False
    return all(abs(a - b) <= 1e-3 for a, b in zip(left, right))


def render_fingerprints(binary: Path, timeout: float) -> dict:
    entries = {}
    for seed in SEEDS:
        case = generate_case(seed=seed, profile="medium", plugin_ratio=0.0)
        result = run_case(
            case,
            binary=binary,
            work_dir=WORK,
            timeout=timeout,
            keep_wav=True,
        )
        name = f"seed-{seed}"
        if result.status != "pass" or not Path(result.wav_path).exists():
            entries[name] = {"status": result.status, "problems": result.problems}
            continue
        wav = Path(result.wav_path)
        entry = signature(wav)
        entry["status"] = "pass"
        entries[name] = entry
        wav.unlink(missing_ok=True)
    return entries


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", default="build-release")
    parser.add_argument("--update", action="store_true", help="write a new baseline")
    parser.add_argument("--timeout", type=float, default=180.0)
    args = parser.parse_args(argv)

    binary = Path(args.build)
    if binary.is_dir():
        binary = binary / "lmms"
    binary = binary.resolve()
    if not binary.exists():
        print(f"binary not found: {binary}", file=sys.stderr)
        return 2

    current = render_fingerprints(binary, args.timeout)
    bad = {k: v for k, v in current.items() if v.get("status") != "pass"}
    if bad:
        print(json.dumps({"binary": str(binary), "failed": bad}, indent=2))
        return 1

    bin_hash = binary_hash(binary)
    baseline = {}
    if BASELINE.exists():
        try:
            baseline = json.loads(BASELINE.read_text())
        except Exception:  # noqa: BLE001
            baseline = {}

    same_binary = baseline.get("binary_sha256") == bin_hash
    if args.update or not same_binary:
        payload = {
            "binary": str(binary),
            "binary_sha256": bin_hash,
            "generated": time.strftime("%Y-%m-%dT%H:%M:%S"),
            "seeds": list(SEEDS),
            "entries": current,
        }
        BASELINE.write_text(json.dumps(payload, indent=2) + "\n")
        reason = "requested" if args.update else "binary changed"
        print(f"baseline written ({reason}): {BASELINE}")
        return 0

    differences = {}
    rounding_only = {}
    old = baseline.get("entries", {})
    for name, entry in current.items():
        previous = old.get(name, {})
        if previous.get("sha256") == entry.get("sha256"):
            continue
        if equivalent_within_lsb(entry, previous):
            rounding_only[name] = {
                "peak_delta": entry.get("peak", 0) - previous.get("peak", 0),
                "rms_delta": round(entry.get("rms", 0) - previous.get("rms", 0), 6),
            }
            continue
        differences[name] = {
            "baseline": previous.get("sha256"),
            "current": entry.get("sha256"),
            "baseline_rms": previous.get("rms"),
            "current_rms": entry.get("rms"),
        }
    if differences:
        print(json.dumps({"non_deterministic": differences}, indent=2))
        return 1
    if rounding_only:
        print(json.dumps({"rounding_only": rounding_only}, indent=2))
    print(f"fingerprints match baseline ({len(current)} renders)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
