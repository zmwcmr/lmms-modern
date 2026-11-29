#!/usr/bin/env python3
"""Deterministic render fingerprint: same binary must produce identical WAVs.

The baseline is tied to the running binary's hash. When the binary changes the
baseline is refreshed (the audio is expected to change); when the binary is the
same but the hash differs, the render is non-deterministic and that is a real
bug (races in the audio path, uninitialised memory, ...).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
import time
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
        entries[name] = {
            "status": "pass",
            "sha256": sha256_file(wav),
            "bytes": wav.stat().st_size,
        }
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
    old = baseline.get("entries", {})
    for name, entry in current.items():
        previous = old.get(name, {})
        if previous.get("sha256") != entry.get("sha256"):
            differences[name] = {"baseline": previous.get("sha256"),
                                 "current": entry.get("sha256")}
    if differences:
        print(json.dumps({"non_deterministic": differences}, indent=2))
        return 1
    print(f"fingerprints match baseline ({len(current)} renders)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
