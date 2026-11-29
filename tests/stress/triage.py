#!/usr/bin/env python3
"""Group stress-run failures by a normalized crash signature.

Crash backtraces printed by LMMS contain raw addresses. This helper
symbolizes the frames that belong to the LMMS binary and groups failures
that share the first meaningful frames (or the sanitizer summary when no
backtrace is available), so a long campaign produces a short triage list
instead of hundreds of directories.

Usage:
    python3 tests/stress/triage.py --build build
    python3 tests/stress/triage.py --build build --failures tests/stress/failures --json
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

STRESS_ROOT = Path(__file__).resolve().parent

EXTREME_VALUE_RE = re.compile(
    rb'(?:len|pos|length|bpm|tempo|steps|volume|vol|pan|mastervol|masterpitch|'
    rb'offset|start|end|frames)="[-+]?(?:\\d{10,}|inf|nan|Infinity)"',
    re.I,
)
FRAME_RE = re.compile(r"^(?P<lib>.*?)\(\+0x(?P<off>[0-9a-fA-F]+)\)\s*\[(?P<addr>0x[0-9a-fA-F]+)\]$")
SYMBOL_RE = re.compile(
    r"^(?P<lib>[^()]+)\((?P<sym>_Z[^+]+)\+0x(?P<off>[0-9a-fA-F]+)\)"
    r"\s*\[(?P<addr>0x[0-9a-fA-F]+)\]$"
)
IGNORED_FUNCTIONS = (
    "crashHandler",
    "__libc",
    "raise",
    "abort",
    "gsignal",
    "pthread_kill",
    "QMessageLogger",
    "qt_assert",
    "qt_message",
    "asan_",
    "__tsan",
    "__interceptor",
    "execute_native_thread_routine",
    "start_thread",
    "clone",
)


def symbolize(binary: Path, address: str) -> str | None:
    try:
        out = subprocess.run(
            ["addr2line", "-f", "-C", "-e", str(binary), address],
            capture_output=True, text=True, timeout=5, check=False,
        ).stdout.splitlines()
    except (OSError, subprocess.SubprocessError):
        return None
    if not out:
        return None
    function = out[0].strip()
    location = out[1].strip() if len(out) > 1 else ""
    if function in ("??", ""):
        return None
    # Keep only the source file name + line, not the absolute path.
    if location and location != "??:0":
        location = Path(location).name
    return f"{function} ({location})" if location else function


def frames_from(text: str, binary: Path) -> list[str]:
    frames: list[str] = []
    for raw in text.splitlines():
        line = raw.strip()
        m = FRAME_RE.match(line)
        if m:
            lib = m.group("lib")
            off = m.group("off")
            symbol = None
            if lib in ("", "build/lmms") or lib.endswith("/lmms"):
                symbol = symbolize(binary, "0x" + off)
            frames.append(symbol or f"{Path(lib).name or 'lmms'}+0x{off}")
            continue
        m = SYMBOL_RE.match(line)
        if m:
            # Plugin frames already carry a mangled symbol; keep it short.
            frames.append(f"{Path(m.group('lib')).name}:{m.group('sym')}+0x{m.group('off')}")
    return [
        frame for frame in frames
        if not any(ignored in frame for ignored in IGNORED_FUNCTIONS)
    ]


def signature_for(case_dir: Path, binary: Path) -> tuple[str, str]:
    logs = []
    for name in ("stderr.log", "stderr_tail.txt"):
        path = case_dir / name
        if path.exists():
            logs.append(path.read_text(encoding="utf-8", errors="replace"))
    meta_data: dict = {}
    for name in ("meta.json", "result.json"):
        meta = case_dir / name
        if not meta.exists():
            continue
        try:
            data = json.loads(meta.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError):
            continue
        if isinstance(data, dict):
            meta_data.update(data)
            logs.append(str(data.get("stderr_tail", "")))
            logs.append(str(data.get("stdout_tail", "")))
    text = "\n".join(logs)
    frames = frames_from(text, binary)
    if frames:
        key = " -> ".join(frames[:4])
        return "backtrace", key

    for line in text.splitlines():
        if line.startswith("harness error:"):
            return "harness", line.strip()
    for line in text.splitlines():
        # Only sanitizer summaries; the LV2 scanner also prints
        # "SUMMARY: 267 of 281 loaded", which is not a finding.
        if "SUMMARY: " in line and "Sanitizer" in line:
            return "sanitizer", line.split("SUMMARY:", 1)[1].strip()
        if "ERROR: AddressSanitizer" in line or "ERROR: LeakSanitizer" in line:
            return "sanitizer", line.strip()
        if "runtime error:" in line:
            return "sanitizer", line.strip()
    # Legacy numeric-fuzz evidence predates the slow-extreme classifier: an
    # absurd time attribute explains a timeout without any crash frames.
    project = case_dir / "case.mmp"
    if project.exists():
        try:
            data = project.read_bytes()
        except OSError:
            data = b""
        if EXTREME_VALUE_RE.search(data):
            return "known-slow", "extreme numeric attributes (days-long render)"
    # Old evidence sometimes has only the case status (no stderr kept).
    status = str(meta_data.get("status", ""))
    problems = meta_data.get("problems") or meta_data.get("sanitizer_hits") or []
    if status in ("crash", "timeout", "fail", "sanitizer") and problems:
        return status, "; ".join(str(p) for p in problems)[:120]
    if status in ("crash", "timeout", "fail", "sanitizer"):
        return status, f"{status} without backtrace"
    return "unknown", "no recognizable signature"


def digest(text: str) -> str:
    return hashlib.sha1(text.encode("utf-8", errors="replace")).hexdigest()[:10]


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", default="build")
    parser.add_argument("--failures", default=str(STRESS_ROOT / "failures"))
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args(argv)

    binary = Path(args.build)
    if binary.is_dir():
        binary = binary / "lmms"
    if not binary.exists():
        print(f"lmms binary not found: {binary}", file=sys.stderr)
        return 2

    root = Path(args.failures)
    if not root.exists():
        print(f"no failures directory: {root}", file=sys.stderr)
        return 1

    case_dirs = sorted({
        path
        for path in root.rglob("*")
        if path.is_dir()
        and ((path / "meta.json").exists() or (path / "stderr.log").exists())
    })
    if not case_dirs:
        # Older runs may store the files directly under the run directory.
        case_dirs = sorted(p for p in root.iterdir() if p.is_dir())

    groups: dict[str, dict] = defaultdict(lambda: {"count": 0, "cases": [], "kind": ""})
    total = 0
    for case_dir in case_dirs:
        total += 1
        kind, signature = signature_for(case_dir, binary)
        key = digest(signature)
        group = groups[key]
        group["count"] += 1
        group["kind"] = kind
        group["signature"] = signature
        if len(group["cases"]) < 5:
            group["cases"].append(str(case_dir.name))

    ordered = sorted(groups.items(), key=lambda item: (-item[1]["count"], item[0]))
    if args.json:
        print(json.dumps(
            {
                "total_cases": total,
                "groups": [
                    {"id": key, **value} for key, value in ordered
                ],
            },
            indent=2,
        ))
        return 0

    print(f"{total} failure case(s) in {root}")
    for key, group in ordered:
        print(f"\n[{key}] {group['count']}x ({group['kind']}): {group['signature']}")
        for case in group["cases"]:
            print(f"    {case}")
        if group["count"] > len(group["cases"]):
            print(f"    ... and {group['count'] - len(group['cases'])} more")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
