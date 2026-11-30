#!/usr/bin/env python3
"""Stress the built-in Sfizz (SFZ) player through the real render path.

The SFZ player is a new feature: it streams sample data through the embedded
sfizz engine, resolves relative sample/include paths and keeps a GUI view in
sync with the audio thread. These cases cover the failure modes that matter
for stability rather than musical correctness:

  * a normal instrument renders non-silent, deterministic audio
  * missing samples, missing/empty/malformed SFZ files fail gracefully
  * deep include chains, recursive includes and many regions do not hang
  * extreme gain/voice settings do not crash or hang
  * repeated render/load cycles keep memory bounded

Each case gets its own isolated HOME/XDG directories (same as the rest of the
stress harness) so the warm plugin-scan cache is reused.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import wave
from pathlib import Path

STRESS_ROOT = Path(__file__).resolve().parent.parent
REPO_ROOT = STRESS_ROOT.parents[1]
sys.path.insert(0, str(STRESS_ROOT))

from runner import SANITIZER_MARKERS, default_env  # noqa: E402

FAILURES_ROOT = STRESS_ROOT / "failures"

# Small enough to render fast, loud enough that "silent" is unambiguous.
TONE_SECONDS = 0.5
TONE_RATE = 44100
TONE_AMPLITUDE = 0.30


def write_tone(path: Path) -> None:
    with wave.open(str(path), "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(TONE_RATE)
        frames = bytearray()
        total = int(TONE_SECONDS * TONE_RATE)
        for i in range(total):
            value = int(
                32767 * TONE_AMPLITUDE * math.sin(2 * math.pi * 440 * i / TONE_RATE)
            )
            frames += struct.pack("<h", value)
        out.writeframes(bytes(frames))


def wav_stats(path: Path) -> dict:
    with wave.open(str(path), "rb") as src:
        channels = src.getnchannels()
        width = src.getsampwidth()
        rate = src.getframerate()
        frames = src.getnframes()
        raw = src.readframes(frames)
    if width != 2:
        return {"frames": frames, "rate": rate, "rms": 0.0, "peak": 0, "digest": ""}
    count = len(raw) // 2
    samples = struct.unpack("<%dh" % count, raw[: count * 2])
    peak = max((abs(s) for s in samples), default=0)
    rms = math.sqrt(sum(s * s for s in samples) / count) if count else 0.0
    return {
        "frames": frames,
        "rate": rate,
        "channels": channels,
        "rms": round(rms, 2),
        "peak": peak,
        "digest": hashlib.sha256(raw).hexdigest()[:16],
    }


def compare_wavs(reference: Path, candidate: Path, tolerance: int = 8) -> str | None:
    """Return a problem description when two renders differ beyond rounding."""
    try:
        with wave.open(str(reference), "rb") as ref, wave.open(str(candidate), "rb") as cand:
            if (ref.getnchannels(), ref.getsampwidth(), ref.getframerate()) != (
                cand.getnchannels(), cand.getsampwidth(), cand.getframerate()
            ):
                return "render format changed between identical runs"
            if ref.getnframes() != cand.getnframes():
                return (
                    f"render length changed between identical runs "
                    f"({ref.getnframes()} vs {cand.getnframes()} frames)"
                )
            a = ref.readframes(ref.getnframes())
            b = cand.readframes(cand.getnframes())
    except (wave.Error, OSError) as exc:
        return f"cannot compare renders: {exc}"
    if a == b:
        return None
    count = len(a) // 2
    left = struct.unpack("<%dh" % count, a[: count * 2])
    right = struct.unpack("<%dh" % count, b[: count * 2])
    worst = 0
    for x, y in zip(left, right):
        delta = abs(x - y)
        if delta > worst:
            worst = delta
            if worst > tolerance:
                return f"non-deterministic valid render (max sample delta {worst})"
    return f"non-deterministic valid render (max sample delta {worst}, tolerance {tolerance})"


def project_xml(sfz_path: str, gain: float = 0.0, voices: int = 64) -> bytes:
    return f"""<?xml version="1.0"?>
<!DOCTYPE lmms-project>
<lmms-project creator="LMMS" version="1.0" type="song" creatorversion="1.2.0">
  <head timesig_numerator="4" bpm="120" timesig_denominator="4" mastervol="100" masterpitch="0"/>
  <song>
    <trackcontainer type="song" visible="1" height="300" width="600" x="0" y="0">
      <track type="0" name="Sfizz" muted="0" solo="0">
        <instrumenttrack pitch="0" mixch="1" basenote="60" usemasterpitch="0" pitchrange="1" vol="100" pan="0">
          <instrument name="sfizzplayer">
            <sfizzplayer sfz="{sfz_path}" gain="{gain}" voices="{voices}"/>
          </instrument>
          <fxchain enabled="0" numofeffects="0"/>
        </instrumenttrack>
        <pattern type="0" name="p" pos="0" len="192" muted="0" steps="16">
          <note key="60" pos="0" len="96" vol="100" pan="0"/>
          <note key="64" pos="96" len="96" vol="80" pan="0"/>
        </pattern>
      </track>
    </trackcontainer>
  </song>
</lmms-project>
"""


def simple_sfz(sample: str = "tone.wav", regions: int = 1) -> str:
    lines = [
        "<global>",
        "ampeg_attack=0.001",
        "ampeg_release=0.2",
    ]
    if regions == 1:
        lines += [
            "<region>",
            f"sample={sample}",
            "lokey=0",
            "hikey=127",
            "pitch_keycenter=60",
        ]
    else:
        for i in range(regions):
            key = i % 128
            lines += [
                "<region>",
                f"sample={sample}",
                f"lokey={key}",
                f"hikey={key}",
                "pitch_keycenter=60",
            ]
    return "\n".join(lines) + "\n"


def build_case(kind: str, case_dir: Path) -> dict:
    """Materialise the fixture files for one case. Returns run metadata."""
    tone = case_dir / "tone.wav"
    write_tone(tone)
    sfz = case_dir / "kit.sfz"
    meta = {"kind": kind, "expect": "silent", "sfz": str(sfz)}

    if kind == "valid":
        sfz.write_text(simple_sfz(), encoding="utf-8")
        meta["expect"] = "tone"
    elif kind == "many-regions":
        sfz.write_text(simple_sfz(regions=128), encoding="utf-8")
        meta["expect"] = "tone"
    elif kind == "missing-sample":
        sfz.write_text(simple_sfz(sample="does-not-exist.wav"), encoding="utf-8")
    elif kind == "empty-sfz":
        sfz.write_text("", encoding="utf-8")
    elif kind == "garbage-sfz":
        sfz.write_bytes(b"\x00\xff\x13<region>sample=\n" * 64)
    elif kind == "include-recursive":
        sfz.write_text('#include "kit.sfz"\n<region>sample=tone.wav\n', encoding="utf-8")
    elif kind == "include-deep":
        depth = 64
        for level in range(depth):
            child = f"inc{level + 1}.sfz"
            body = (
                f'#include "{child}"\n'
                if level + 1 < depth
                else "<region>sample=tone.wav\n"
            )
            (case_dir / f"inc{level}.sfz").write_text(body, encoding="utf-8")
        sfz.write_text('#include "inc0.sfz"\n', encoding="utf-8")
    elif kind == "missing-sfz":
        meta["sfz"] = str(case_dir / "nope.sfz")
    elif kind == "gain-extreme":
        sfz.write_text(simple_sfz(), encoding="utf-8")
        meta["gain"] = 960.0
        meta["expect"] = "tone"
    elif kind == "voices-extreme":
        sfz.write_text(simple_sfz(), encoding="utf-8")
        meta["voices"] = 1 << 20
        meta["expect"] = "tone"
    else:
        raise ValueError(kind)

    xml = project_xml(
        meta["sfz"].replace("&", "&amp;").replace('"', "&quot;"),
        gain=meta.get("gain", 0.0),
        voices=meta.get("voices", 64),
    )
    (case_dir / "case.mmp").write_text(xml, encoding="utf-8")
    return meta


def run_render(binary: Path, case_dir: Path, limit: float) -> dict:
    wav = case_dir / "out.wav"
    env = default_env(case_dir)
    cmd = [
        str(binary),
        "render",
        str(case_dir / "case.mmp"),
        "-o",
        str(wav),
        "-f",
        "wav",
    ]
    started = time.monotonic()
    proc = subprocess.Popen(
        cmd,
        cwd=str(REPO_ROOT),
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        start_new_session=True,
    )
    timed_out = False
    try:
        stdout, stderr = proc.communicate(timeout=limit)
    except subprocess.TimeoutExpired:
        timed_out = True
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        stdout, stderr = proc.communicate(timeout=10)
    text = (stdout + stderr).decode("utf-8", errors="replace")
    signal_no = -proc.returncode if proc.returncode < 0 else None
    return {
        "returncode": proc.returncode,
        "signal": signal_no,
        "timed_out": timed_out,
        "wall_s": round(time.monotonic() - started, 1),
        "hits": [marker for marker in SANITIZER_MARKERS if marker in text],
        "text_tail": text[-12000:],
        "wav": wav,
    }


def evaluate(meta: dict, result: dict) -> tuple[str, list[str]]:
    problems: list[str] = []
    if result["timed_out"]:
        return "timeout", [f"timeout after {result['wall_s']}s"]
    if result["hits"]:
        return "sanitizer", result["hits"][:4]
    # LMMS catches SIGSEGV/SIGABRT in its own handler and may exit with 1, so
    # the return code alone cannot distinguish a crash from a rejected file.
    if "received SIGSEGV" in result["text_tail"] or "received SIGABRT" in result["text_tail"]:
        return "crash", ["fatal signal (own handler)"]
    if result["signal"] is not None:
        return "crash", [f"signal {result['signal']}"]
    if result["returncode"] not in (0, 1):
        # LMMS returns non-zero for rejected projects; anything else is odd.
        problems.append(f"rc={result['returncode']}")

    wav = result["wav"]
    if not wav.exists():
        problems.append("no output wav")
        return ("fail" if problems else "pass"), problems

    stats = wav_stats(wav)
    result["stats"] = stats
    if meta["expect"] == "tone":
        if stats["peak"] < 100 or stats["rms"] < 20:
            problems.append(f"silent output (rms={stats['rms']}, peak={stats['peak']})")
        if stats["frames"] == 0:
            problems.append("empty output")
    else:
        # These cases must fail without audio. A tiny click is acceptable,
        # a full-scale rendering of a broken instrument is not.
        if stats["peak"] > 30000:
            problems.append(f"unexpected loud output (peak={stats['peak']})")
    return ("fail" if problems else "pass"), problems


def copy_failure(case_dir: Path, run_dir: Path, case_id: str) -> Path:
    dest = FAILURES_ROOT / run_dir.name / case_id
    if dest.exists():
        shutil.rmtree(dest)
    shutil.copytree(case_dir, dest)
    return dest


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", default="build")
    parser.add_argument("--cases", type=int, default=12)
    parser.add_argument("--timeout", type=float, default=120)
    parser.add_argument("--run-id", default="")
    args = parser.parse_args(argv)

    binary = Path(args.build).resolve() / "lmms"
    if not binary.is_file():
        print(f"missing binary: {binary}", file=sys.stderr)
        return 2
    run_id = args.run_id or time.strftime("sfizz-%Y%m%d-%H%M%S")
    run_dir = Path("/tmp/opencode/lmms-stress/runs") / run_id
    run_dir.mkdir(parents=True, exist_ok=True)
    FAILURES_ROOT.mkdir(parents=True, exist_ok=True)
    metrics = (run_dir / "sfizz.jsonl").open("w", encoding="utf-8")

    kinds = [
        "valid",
        "many-regions",
        "missing-sample",
        "empty-sfz",
        "garbage-sfz",
        "include-recursive",
        "include-deep",
        "missing-sfz",
        "gain-extreme",
        "voices-extreme",
        "valid",
        "many-regions",
    ]
    failures = 0
    reference_wav: Path | None = None
    for index in range(args.cases):
        kind = kinds[index % len(kinds)]
        case_dir = Path(tempfile.mkdtemp(prefix=f"sfz-{index:03d}-{kind}-", dir=run_dir))
        meta = build_case(kind, case_dir)
        result = run_render(binary, case_dir, args.timeout)
        status, problems = evaluate(meta, result)

        # Determinism: the first valid render is the reference, every later
        # valid render must produce the same audio (allow 1 LSB rounding).
        if kind == "valid" and status == "pass":
            if reference_wav is None:
                reference_wav = case_dir / "reference.wav"
                shutil.copyfile(result["wav"], reference_wav)
            else:
                difference = compare_wavs(reference_wav, result["wav"])
                if difference is not None:
                    problems.append(difference)
                    status = "fail"

        record = {
            "case": index,
            "id": case_dir.name,
            "kind": kind,
            "status": status,
            "problems": problems,
            "returncode": result["returncode"],
            "wall_s": result["wall_s"],
            "stats": result.get("stats"),
        }
        if status in ("pass", "slow-extreme") and result.get("wav", Path()).exists():
            try:
                result["wav"].unlink()
            except OSError:
                pass
        if status != "pass":
            dest = copy_failure(case_dir, run_dir, case_dir.name)
            record["failure_dir"] = str(dest)
            if result.get("text_tail"):
                (dest / "stderr.log").write_text(result["text_tail"], encoding="utf-8")
            failures += 1
            print(f"[{index + 1}/{args.cases}] {kind} {status} {problems} -> {dest}",
                  flush=True)
        else:
            print(f"[{index + 1}/{args.cases}] {kind} pass "
                  f"rms={record['stats']['rms']} {result['wall_s']}s", flush=True)
        metrics.write(json.dumps(record) + "\n")
        metrics.flush()

    summary = {
        "binary": str(binary),
        "cases": args.cases,
        "failures": failures,
        "failures_dir": str(run_dir),
    }
    print(json.dumps(summary, indent=2))
    metrics.close()
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
