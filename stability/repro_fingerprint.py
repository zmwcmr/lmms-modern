#!/usr/bin/env python3
"""Repeat one deterministic render and report whether the WAV hash is stable."""
import hashlib
import sys
from pathlib import Path

sys.path.insert(0, "/home/jonas/文档/Projects/LMMS_verify/tests/stress")
from generator import generate_case
from runner import run_case

seed = int(sys.argv[1]) if len(sys.argv) > 1 else 37
runs = int(sys.argv[2]) if len(sys.argv) > 2 else 5
work = Path("/tmp/opencode/lmms-fp-repro")
work.mkdir(parents=True, exist_ok=True)
binary = Path("/home/jonas/文档/Projects/LMMS_verify/build-release/lmms")

for i in range(runs):
    case = generate_case(seed=seed, profile="medium", plugin_ratio=0.0)
    result = run_case(case, binary=binary, work_dir=work, timeout=180, keep_wav=True)
    wav = Path(result.wav_path)
    if wav.exists():
        digest = hashlib.sha256(wav.read_bytes()).hexdigest()[:16]
        size = wav.stat().st_size
        print(f"run {i}: {result.status} {size}B {digest}")
        # keep the outputs for a byte-level diff
        wav.rename(work / f"seed{seed}-run{i}.wav")
    else:
        print(f"run {i}: {result.status} no wav {result.problems}")
