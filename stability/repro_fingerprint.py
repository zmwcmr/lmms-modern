#!/usr/bin/env python3
"""Repeat one deterministic render and report whether the WAV hash is stable."""
import hashlib
import os
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tests" / "stress"))
from generator import generate_case
from runner import run_case

seed = int(sys.argv[1]) if len(sys.argv) > 1 else 37
runs = int(sys.argv[2]) if len(sys.argv) > 2 else 5
binary = root / os.environ.get("LMMS_BUILD_DIR", "build-release") / "lmms"
if not binary.is_file():
    sys.exit(f"LMMS executable missing: {binary}")
work = Path(tempfile.mkdtemp(prefix="lmms-fp-repro-"))
print(f"Output directory: {work}")

for i in range(runs):
    case = generate_case(seed=seed, profile="medium", plugin_ratio=0.0)
    result = run_case(case, binary=binary, work_dir=work, timeout=180, keep_wav=True)
    if result.wav_path and Path(result.wav_path).is_file():
        wav = Path(result.wav_path)
        digest = hashlib.sha256(wav.read_bytes()).hexdigest()[:16]
        size = wav.stat().st_size
        print(f"run {i}: {result.status} {size}B {digest}")
        # keep the outputs for a byte-level diff
        wav.rename(work / f"seed{seed}-run{i}.wav")
    else:
        print(f"run {i}: {result.status} no wav {result.problems}")
