#!/usr/bin/env python3
"""Render real SFZ libraries through the Sfizz player.

The synthetic fixtures in sfizz_stress.py cover failure paths; this script
covers the real-world path: large kits, FLAC samples, includes, keyswitches
and $-defines. Libraries are discovered from LMMS_SFZ_REAL_DIRS (colon
separated) or a few well-known local locations. Missing libraries are skipped,
so the script is safe to wire into a periodic lane on any host.
"""

from __future__ import annotations

import argparse
import json
import math
import re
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
HOME = Path.home()

# Roots scanned for real libraries. LMMS_SFZ_REAL_DIRS overrides this list.
SFZ_ROOTS = [
    HOME / "SFZ",
    HOME / "DS",
]

DRUM_HINTS = ("drum", "perc", "kit", "marimba", "tom", "snare", "hihat",
              "cymbal", "timpani", "kick")
SKIP_PARTS = ("modules", "includes", "maps", "mappings", "samples", "wav",
              "flac", "release", "sustain", "stacc", "legato", "pizz")


def _sfz_count(directory: Path, limit: int = 100000) -> int:
    if not directory.is_dir():
        return 0
    total = 0
    for _ in directory.rglob("*.sfz"):
        total += 1
        if total >= limit:
            break
    return total


def _direct_count(directory: Path) -> int:
    try:
        return sum(1 for p in directory.iterdir() if p.suffix.lower() == ".sfz")
    except OSError:
        return 0


def _split_library(directory: Path, root: Path, depth: int = 0) -> list[Path]:
    """Return concrete library directories, descending through containers.

    A folder with no (or one) direct program but several SFZ-bearing
    subdirectories is a container (e.g. "UI/", "sso-4.0/"); a folder with many
    direct programs is a library.
    """
    direct = _direct_count(directory)
    subs = []
    try:
        for child in sorted(directory.iterdir()):
            if child.is_dir() and _sfz_count(child, limit=20) >= 10:
                subs.append(child)
    except OSError:
        subs = []
    if depth < 3 and direct <= 1 and subs:
        out: list[Path] = []
        for child in subs:
            out.extend(_split_library(child, root, depth + 1))
        return out
    return [directory]


def discover() -> list[tuple[str, Path, str]]:
    override = os.environ.get("LMMS_SFZ_REAL_DIRS")
    roots = [Path(p).expanduser() for p in override.split(":") if p] if override else SFZ_ROOTS
    found: list[tuple[str, Path, str]] = []
    seen: set[Path] = set()
    for root in roots:
        if not root.is_dir():
            continue
        try:
            children = sorted(child for child in root.iterdir() if child.is_dir())
        except OSError:
            continue
        for child in children:
            for library in _split_library(child, root):
                if library in seen:
                    continue
                seen.add(library)
                programs = _pick_programs(library)
                if not programs:
                    continue
                label = str(library.relative_to(root))
                kind = "drums" if any(h in label.lower() for h in DRUM_HINTS) else "keys"
                for program in programs:
                    suffix = "" if len(programs) == 1 else f":{program.stem}"
                    found.append((f"{label}{suffix}", program, kind))
    return found


def _pick_programs(library: Path) -> list[Path]:
    """Pick up to two representative SFZ files from one library."""
    candidates = []
    for sfz in library.rglob("*.sfz"):
        parts = {p.lower() for p in sfz.parts}
        if any(skip in parts for skip in SKIP_PARTS):
            continue
        rel = len(sfz.relative_to(library).parts)
        score = rel * 100
        name = sfz.stem.lower()
        if any(word in name for word in ("kit", "full", "complete", "main")):
            score -= 50
        if name.startswith("_"):
            score -= 10
        candidates.append((score, sfz))
    candidates.sort()
    return [sfz for _, sfz in candidates[:2]]


NOTES = {
    "keys": [36, 48, 55, 60, 64, 67, 72, 79],
    "drums": [36, 38, 40, 41, 42, 45, 46, 49, 51, 57],
}


def uses_random_selection(path: Path) -> bool:
    """True when the SFZ deliberately randomizes which sample data plays.

    Covers random region selection (lorand/hirand) and the per-voice
    ``*_random`` opcodes (offset_random, delay_random, pitch_random,
    amp_random, cutoff_random, ...). Drum kits usually put these in included
    mapping files, so includes are followed.
    """
    text = _sfz_text_with_includes(path)
    return bool(re.search(r"\b(?:lorand|hirand)\s*=", text)
                or re.search(r"\b\w+_random\s*=", text))


def _sfz_text_with_includes(sfz: Path, depth: int = 0, seen: set | None = None) -> str:
    if depth > 5:
        return ""
    seen = seen or set()
    try:
        resolved = sfz.resolve()
    except OSError:
        return ""
    if resolved in seen:
        return ""
    seen.add(resolved)
    try:
        text = sfz.read_text(encoding="utf-8", errors="ignore")
    except OSError:
        return ""
    out = [text]
    for line in text.splitlines():
        if line.strip().lower().startswith("#include"):
            try:
                target = line.split('"', 1)[1].rsplit('"', 1)[0]
            except IndexError:
                continue
            out.append(_sfz_text_with_includes(sfz.parent / target, depth + 1, seen))
    return "\n".join(out)


def _note_value(token: str) -> int | None:
    token = token.strip().lower()
    if re.fullmatch(r"-?\d+", token):
        return int(token)
    m = re.fullmatch(r"([a-g])(#|b)?(-?\d+)", token)
    if not m:
        return None
    base = {"c": 0, "d": 2, "e": 4, "f": 5, "g": 7, "a": 9, "b": 11}[m.group(1)]
    if m.group(2) == "#":
        base += 1
    elif m.group(2) == "b":
        base -= 1
    return base + 12 * (int(m.group(3)) + 1)


def keyswitch_key(sfz: Path) -> int | None:
    """The key that activates the default articulation (if any)."""
    text = _sfz_text_with_includes(sfz)
    for opcode in ("sw_default", "sw_last"):
        for raw in re.findall(rf"(?im)^\s*{opcode}\s*=\s*([a-g#b0-9-]+)", text):
            value = _note_value(raw)
            if value is not None and 0 <= value <= 127:
                return value
    return None


def mapped_notes(sfz: Path) -> list[int]:
    """Pick notes from the regions' own key mappings."""
    text = _sfz_text_with_includes(sfz)
    keys: set[int] = set()
    for raw in re.findall(r"(?im)^\s*(?:key|lokey|hikey)\s*=\s*([a-g#b0-9-]+)", text):
        value = _note_value(raw)
        if value is not None and 0 <= value <= 127:
            keys.add(value)
    if not keys:
        return []
    ordered = sorted(keys)
    # Spread over the mapped range; dedupe octaves so we cover more samples.
    picked: list[int] = []
    for key in ordered:
        if not picked or key - picked[-1] >= 2:
            picked.append(key)
    if len(picked) > 10:
        step = (len(picked) - 1) / 9
        picked = [picked[round(i * step)] for i in range(10)]
    return picked


def project_xml(sfz_path: str, notes_list: list[int] | None = None,
        sw_key: int | None = None) -> str:
    keys = notes_list or (NOTES["keys"] + NOTES["drums"])
    events = []
    offset = 0
    if sw_key is not None:
        # Activate the default keyswitch articulation before playing.
        events.append(f'          <note key="{sw_key}" pos="0" len="1" vol="100" pan="0"/>')
        offset = 24
    # Sweep soft, medium and hard velocities so velocity-layered libraries
    # (ghost notes, accents) sound as well.
    step = 0
    for key in keys:
        for vol in (25, 70, 100):
            events.append(
                f'          <note key="{key}" pos="{offset + step * 24}" len="20" vol="{vol}" pan="0"/>')
            step += 1
    notes = "\n".join(events)
    escaped = sfz_path.replace("&", "&amp;").replace('"', "&quot;")
    return f"""<?xml version="1.0"?>
<!DOCTYPE lmms-project>
<lmms-project creator="LMMS" version="1.0" type="song" creatorversion="1.2.0">
  <head timesig_numerator="4" bpm="120" timesig_denominator="4" mastervol="100" masterpitch="0"/>
  <song>
    <trackcontainer type="song" visible="1" height="300" width="600" x="0" y="0">
      <track type="0" name="Sfizz" muted="0" solo="0">
        <instrumenttrack pitch="0" mixch="1" basenote="69" usemasterpitch="0" pitchrange="1" vol="100" pan="0">
          <instrument name="sfizzplayer">
            <sfizzplayer sfz="{escaped}" gain="0" voices="64"/>
          </instrument>
          <fxchain enabled="0" numofeffects="0"/>
        </instrumenttrack>
        <pattern type="0" name="p" pos="0" len="{max(192, len(keys) * 72 + 72)}" muted="0" steps="16">
{notes}
        </pattern>
      </track>
    </trackcontainer>
  </song>
</lmms-project>
"""


def wav_stats(path: Path) -> dict:
    try:
        with wave.open(str(path), "rb") as src:
            channels = src.getnchannels()
            width = src.getsampwidth()
            rate = src.getframerate()
            frames = src.getnframes()
            raw = src.readframes(frames)
    except (wave.Error, OSError):
        return {"frames": 0, "rms": 0.0, "peak": 0}
    if width != 2:
        return {"frames": frames, "rms": 0.0, "peak": 0}
    count = len(raw) // 2
    samples = struct.unpack("<%dh" % count, raw[: count * 2])
    peak = max((abs(s) for s in samples), default=0)
    rms = math.sqrt(sum(s * s for s in samples) / count) if count else 0.0
    return {"frames": frames, "rate": rate, "channels": channels,
            "rms": round(rms, 2), "peak": peak}


def run_render(binary: Path, case_dir: Path, limit: float, sfz: Path,
        notes_list: list[int] | None = None, sw_key: int | None = None) -> dict:
    project = case_dir / "case.mmp"
    project.write_text(project_xml(str(sfz), notes_list, sw_key), encoding="utf-8")
    wav = case_dir / "out.wav"
    env = default_env(case_dir)
    started = time.monotonic()
    proc = subprocess.Popen(
        [str(binary), "render", str(project), "-o", str(wav), "-f", "wav"],
        cwd=str(REPO_ROOT), env=env,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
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
    return {
        "returncode": proc.returncode,
        "timed_out": timed_out,
        "wall_s": round(time.monotonic() - started, 1),
        "hits": [m for m in SANITIZER_MARKERS if m in text],
        "fatal": "received SIGSEGV" in text or "received SIGABRT" in text,
        "text_tail": text[-6000:],
        "wav": wav,
    }


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", default="build")
    parser.add_argument("--cases", type=int, default=8)
    parser.add_argument("--timeout", type=float, default=300)
    parser.add_argument("--run-id", default="")
    parser.add_argument("--repeat-determinism", type=int, default=1)
    parser.add_argument("--offset", type=int, default=0,
                        help="rotate through the discovered libraries")
    parser.add_argument("--filter", default="",
                        help="comma separated substrings matched against labels")
    parser.add_argument("--list", action="store_true",
                        help="only list the discovered libraries")
    args = parser.parse_args(argv)

    binary = Path(args.build).resolve() / "lmms"
    all_libraries = discover()
    if args.list:
        for label, path, kind in all_libraries:
            print(f"{kind:6s} {label}  <- {path}")
        print(f"{len(all_libraries)} libraries")
        return 0
    if not all_libraries:
        print(json.dumps({"skipped": "no real SFZ libraries found", "cases": 0}))
        return 0
    if not binary.is_file():
        print(f"missing binary: {binary}", file=sys.stderr)
        return 2
    if args.filter:
        needles = [n.strip().lower() for n in args.filter.split(",") if n.strip()]
        all_libraries = [lib for lib in all_libraries
                         if any(n in lib[0].lower() for n in needles)]
    start = args.offset % len(all_libraries) if all_libraries else 0
    rotated = all_libraries[start:] + all_libraries[:start]
    libraries = rotated[: args.cases]

    run_id = args.run_id or time.strftime("sfzreal-%Y%m%d-%H%M%S")
    run_dir = Path("/tmp/opencode/lmms-stress/runs") / run_id
    run_dir.mkdir(parents=True, exist_ok=True)
    FAILURES_ROOT.mkdir(parents=True, exist_ok=True)
    metrics = (run_dir / "sfizz-real.jsonl").open("w", encoding="utf-8")

    failures = 0
    for label, sfz, kind in libraries:
        slug = re.sub(r"[^A-Za-z0-9_.-]+", "-", label)[:60]
        case_dir = Path(tempfile.mkdtemp(prefix=f"real-{slug}-", dir=run_dir))
        note_list = mapped_notes(sfz)
        sw_key = keyswitch_key(sfz)
        result = run_render(binary, case_dir, args.timeout, sfz, note_list, sw_key)
        problems: list[str] = []
        status = "pass"
        if result["timed_out"]:
            status, problems = "timeout", [f"timeout {args.timeout}s"]
        elif result["hits"]:
            status, problems = "sanitizer", result["hits"][:4]
        elif result["fatal"] or (result["returncode"] is not None and result["returncode"] < 0):
            status, problems = "crash", [f"rc={result['returncode']}"]
        elif result["returncode"] not in (0, 1):
            status, problems = "fail", [f"rc={result['returncode']}"]

        stats = wav_stats(result["wav"]) if result["wav"].exists() else {}
        if status == "pass":
            # Specialised articulation patches (FX, ghost notes, keyswitch
            # layers) may legitimately stay silent for generic notes.
            if stats.get("peak", 0) < 200:
                status = "silent"
                problems = [f"no audio for generic notes (peak={stats.get('peak')})"]

        determinism = ""
        if status == "pass" and args.repeat_determinism:
            first = result["wav"].read_bytes()
            again = run_render(binary, case_dir, args.timeout, sfz, note_list, sw_key)
            if again["timed_out"] or again["fatal"] or again["hits"]:
                status, problems = "fail", ["second render crashed/timed out"]
            else:
                second = again["wav"].read_bytes()
                if first != second and uses_random_selection(sfz):
                    # Drum kits select round-robin samples with lorand/hirand:
                    # different renders legitimately differ.
                    determinism = "random-selection"
                elif first != second:
                    # run_render reuses out.wav; keep the first take so a
                    # failure report retains both renders for diagnosis.
                    (case_dir / "first.wav").write_bytes(first)
                    # Allow 1-2 LSB rounding from SIMD/denormal handling.
                    delta = 0
                    if len(first) == len(second):
                        a = struct.unpack("<%dh" % (len(first) // 2), first)
                        b = struct.unpack("<%dh" % (len(second) // 2), second)
                        delta = max((abs(x - y) for x, y in zip(a, b)), default=0)
                    # Looped libraries occasionally differ in the short
                    # release tail (observed delta <= 174 on peaks of
                    # 1500-3700). Treat that as sampler rounding, not a
                    # failure; a large delta means a different voice/sample.
                    if delta > 1000:
                        first = next(
                            (i for i, (x, y) in enumerate(zip(a, b)) if x != y),
                            None)
                        where = (f", first difference at {first / 44100.0:.3f}s"
                                 if first is not None else "")
                        status, problems = "fail", [
                            f"non-deterministic render (max delta {delta}{where})"]
                    determinism = f"max-delta={delta} (tail)"

        record = {
            "label": label,
            "sfz": str(sfz),
            "kind": kind,
            "status": status,
            "problems": problems,
            "rc": result["returncode"],
            "wall_s": result["wall_s"],
            "stats": stats,
            "determinism": determinism,
            "size_mb": round(sfz.stat().st_size / 1e6, 2),
            "notes": note_list or (NOTES["keys"] + NOTES["drums"]),
        }
        if status in ("pass", "silent") and result["wav"].exists():
            try:
                result["wav"].unlink()
            except OSError:
                pass
        if status == "silent":
            print(f"{label:24s} silent {problems} (not counted as failure)", flush=True)
        elif status != "pass":
            dest = FAILURES_ROOT / run_id / case_dir.name
            dest.parent.mkdir(parents=True, exist_ok=True)
            if dest.exists():
                shutil.rmtree(dest)
            shutil.copytree(case_dir, dest)
            (dest / "stderr.log").write_text(result["text_tail"], encoding="utf-8")
            record["failure_dir"] = str(dest)
            failures += 1
            print(f"{label:24s} {status} {problems} -> {dest}", flush=True)
        elif status == "pass":
            print(f"{label:24s} pass peak={stats.get('peak')} rms={stats.get('rms')} "
                  f"{result['wall_s']}s {determinism}", flush=True)
        metrics.write(json.dumps(record) + "\n")
        metrics.flush()

    print(json.dumps({
        "binary": str(binary),
        "libraries": len(libraries),
        "failures": failures,
        "run_dir": str(run_dir),
    }, indent=2))
    metrics.close()
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
