#!/usr/bin/env python3
"""Audit every plugin class in the LMMS scan cache for audio-path problems.

The scan cache is the authoritative list of what LMMS will offer the user.
For VST3 bundles it is expanded through the `classes` array, because a bundle
can contain many plugins (lsp-plugins: 194). Each instrument gets a minimal
note sequence; each effect is inserted on a known-good synth track. The test
reports pass / silent / crash / sanitizer / timeout instead of guessing why a
plugin does not sound.
"""

from __future__ import annotations

import argparse
import contextlib
import json
import os
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import wave
import xml.etree.ElementTree as ET
from pathlib import Path

STRESS_ROOT = Path(__file__).resolve().parent.parent
REPO_ROOT = STRESS_ROOT.parents[1]
sys.path.insert(0, str(STRESS_ROOT))

from runner import SANITIZER_MARKERS, default_env  # noqa: E402
import xvfb  # noqa: E402

CACHE_DIR = Path.home() / ".cache" / "lmms"
FAILURES = STRESS_ROOT / "failures"
RUNS = Path("/tmp/opencode/lmms-stress/runs")


def load_plugins() -> list[dict]:
    plugins: list[dict] = []
    for fmt in ("lv2", "vst2", "vst3"):
        cache = CACHE_DIR / f"plugin-scan-{fmt}.json"
        if not cache.exists():
            continue
        for entry in json.loads(cache.read_text()).get("entries", []):
            if entry.get("error"):
                continue
            if fmt == "vst3":
                classes = entry.get("classes") or []
                if not classes:
                    continue
                for cls in classes:
                    if cls.get("isInstrument") is None and cls.get("isEffect") is None:
                        continue
                    plugins.append({
                        "format": fmt,
                        "name": cls.get("name") or entry.get("name") or "?",
                        "path": entry.get("path", ""),
                        "class": cls.get("id") or cls.get("extra", {}).get("classId", ""),
                        "role": "instrument" if cls.get("isInstrument")
                                else "effect",
                        "vendor": entry.get("vendor", ""),
                    })
            else:
                role = "instrument" if entry.get("isInstrument") else (
                    "effect" if entry.get("isEffect") else None)
                if role is None:
                    continue
                plugins.append({
                    "format": fmt,
                    "name": entry.get("name") or "?",
                    "path": entry.get("path", ""),
                    "uri": entry.get("classId", ""),
                    "class": entry.get("classId", ""),
                    "role": role,
                    "vendor": entry.get("vendor", ""),
                })
    return plugins


def plugin_element(plugin: dict, name: str) -> ET.Element:
    if plugin["format"] == "builtin":
        instrument = ET.Element("instrument", {"name": "audiofileprocessor"})
        ET.SubElement(instrument, "audiofileprocessor", {
            "src": str(REPO_ROOT / "data/samples/drums/kick01.ogg"),
            "amp": "100"})
        return instrument
    if plugin["format"] == "vst3":
        instrument = ET.Element("instrument", {"name": "vst3instrument"})
        # LMMS restores plugin settings from the first child element, so the
        # plugin-specific node must come before <key>.
        ET.SubElement(instrument, "vst3instrument",
                      {"file": plugin["path"], "class": plugin["class"]})
        key = ET.SubElement(instrument, "key")
        ET.SubElement(key, "attribute", {"name": "file", "value": plugin["path"]})
        ET.SubElement(key, "attribute", {"name": "class", "value": plugin["class"]})
        return instrument
    if plugin["format"] == "vst2":
        instrument = ET.Element("instrument", {"name": "vestige"})
        ET.SubElement(instrument, "vestige", {"plugin": plugin["path"]})
        return instrument
    if plugin["format"] == "lv2":
        instrument = ET.Element("instrument", {"name": "lv2instrument"})
        # See the VST3 branch: plugin settings are read from the first child.
        ET.SubElement(instrument, "lv2instrument")
        key = ET.SubElement(instrument, "key")
        ET.SubElement(key, "attribute", {"name": "uri", "value": plugin["uri"]})
        return instrument
    raise ValueError(plugin["format"])


def effect_element(effect: dict) -> ET.Element:
    if effect["format"] == "vst3":
        elem = ET.Element("effect", {"name": "vst3effect", "on": "1", "wet": "1",
                                     "autoquit": "1", "file": effect["path"],
                                     "class": effect["class"]})
        key = ET.SubElement(elem, "key")
        ET.SubElement(key, "attribute", {"name": "file", "value": effect["path"]})
        ET.SubElement(key, "attribute", {"name": "class", "value": effect["class"]})
        return elem
    if effect["format"] == "vst2":
        elem = ET.Element("effect", {"name": "vsteffect", "on": "1", "wet": "1",
                                     "autoquit": "1", "file": effect["path"]})
        key = ET.SubElement(elem, "key")
        ET.SubElement(key, "attribute", {"name": "file", "value": effect["path"]})
        return elem
    if effect["format"] == "lv2":
        elem = ET.Element("effect", {"name": "lv2effect", "on": "1", "wet": "1",
                                     "autoquit": "1"})
        key = ET.SubElement(elem, "key")
        ET.SubElement(key, "attribute", {"name": "uri", "value": effect["uri"]})
        return elem
    raise ValueError(effect["format"])


def project_xml(plugin: dict, effect: dict | None = None) -> str:
    root = ET.Element("lmms-project", {
        "creator": "LMMS", "version": "1.0", "type": "song",
        "creatorversion": "1.2.0"})
    ET.SubElement(root, "head", {"timesig_numerator": "4", "bpm": "120",
                                 "timesig_denominator": "4", "mastervol": "100",
                                 "masterpitch": "0"})
    song = ET.SubElement(root, "song")
    container = ET.SubElement(song, "trackcontainer", {
        "type": "song", "visible": "1", "height": "300", "width": "600",
        "x": "0", "y": "0"})
    track = ET.SubElement(container, "track", {
        "type": "0", "name": "Probe", "muted": "0", "solo": "0"})
    track_el = ET.SubElement(track, "instrumenttrack", {
        "pitch": "0", "mixch": "1", "basenote": "69", "usemasterpitch": "0",
        "pitchrange": "1", "vol": "100", "pan": "0"})
    track_el.append(plugin_element(plugin, "instrument"))
    fx = ET.SubElement(track_el, "fxchain", {"enabled": "1" if effect else "0",
                                             "numofeffects": "1" if effect else "0"})
    if effect:
        fx.append(effect_element(effect))
    pattern = ET.SubElement(track, "pattern", {
        "type": "0", "name": "p", "pos": "0", "len": "384", "muted": "0",
        "steps": "16"})
    for i, key in enumerate((36, 48, 55, 60, 64, 67, 72, 76)):
        ET.SubElement(pattern, "note", {
            "key": str(key), "pos": str(i * 24), "len": "20",
            "vol": "100", "pan": "0"})
    return ET.tostring(root, encoding="unicode")


def wav_stats(path: Path) -> dict:
    try:
        with wave.open(str(path), "rb") as src:
            raw = src.readframes(src.getnframes())
            frames = src.getnframes()
    except (wave.Error, OSError):
        return {"frames": 0, "peak": 0, "rms": 0.0}
    count = len(raw) // 2
    samples = struct.unpack("<%dh" % count, raw[: count * 2])
    peak = max((abs(s) for s in samples), default=0)
    rms = (sum(s * s for s in samples) / count) ** 0.5 if count else 0.0
    return {"frames": frames, "peak": peak, "rms": round(rms, 1)}


def synth_project() -> dict:
    return {"format": "builtin", "name": "audiofileprocessor",
            "role": "instrument"}


def run_case(binary: Path, case_dir: Path, plugin: dict, effect: dict | None,
             timeout: float, extra_env: dict | None = None) -> dict:
    project = case_dir / "case.mmp"
    project.write_text(project_xml(plugin, effect), encoding="utf-8")
    wav = case_dir / "out.wav"
    env = default_env(case_dir)
    if extra_env:
        env.update(extra_env)
    started = time.monotonic()
    proc = subprocess.Popen(
        [str(binary), "render", str(project), "-o", str(wav), "-f", "wav"],
        cwd=str(REPO_ROOT), env=env, stdout=subprocess.PIPE,
        stderr=subprocess.PIPE, start_new_session=True)
    timed_out = False
    try:
        stdout, stderr = proc.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        timed_out = True
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        stdout, stderr = proc.communicate(timeout=10)
    text = (stdout + stderr).decode("utf-8", errors="replace")
    stats = wav_stats(wav) if wav.exists() else {"frames": 0, "peak": 0, "rms": 0.0}
    if wav.exists():
        try:
            wav.unlink()
        except OSError:
            pass
    status = "pass"
    problems = []
    if timed_out:
        status = "timeout"
    elif any(m in text for m in SANITIZER_MARKERS):
        status = "sanitizer"
        problems = [m for m in SANITIZER_MARKERS if m in text][:3]
    elif "received SIGSEGV" in text or "received SIGABRT" in text:
        status = "crash"
    elif proc.returncode not in (0, 1):
        status = "crash"
        problems = [f"rc={proc.returncode}"]
    elif stats["peak"] < 40:
        status = "silent"
    return {
        "status": status,
        "problems": problems,
        "wall_s": round(time.monotonic() - started, 1),
        "peak": stats["peak"],
        "rms": stats["rms"],
        "frames": stats["frames"],
        "text_tail": text[-3000:],
        "project": str(project),
    }


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", default="build")
    parser.add_argument("--role", choices=("instrument", "effect", "all"),
                        default="instrument")
    parser.add_argument("--format", default="all",
                        help="lv2,vst2,vst3 or all")
    parser.add_argument("--name", default="", help="substring filter")
    parser.add_argument("--limit", type=int, default=0)
    parser.add_argument("--timeout", type=float, default=60)
    parser.add_argument("--run-id", default="")
    parser.add_argument("--keep-going", action="store_true", default=True)
    args = parser.parse_args(argv)

    binary = Path(args.build).resolve() / "lmms"
    if not binary.is_file():
        print(f"missing binary: {binary}", file=sys.stderr)
        return 2

    plugins = load_plugins()
    if args.role != "all":
        plugins = [p for p in plugins if p["role"] == args.role]
    if args.format != "all":
        plugins = [p for p in plugins if p["format"] == args.format]
    if args.name:
        plugins = [p for p in plugins if args.name.lower() in p["name"].lower()]
    if args.limit:
        plugins = plugins[: args.limit]

    run_id = args.run_id or time.strftime("audit-%Y%m%d-%H%M%S")
    run_dir = RUNS / run_id
    run_dir.mkdir(parents=True, exist_ok=True)
    metrics = (run_dir / "audit.jsonl").open("w", encoding="utf-8")
    synth = synth_project()
    counts: dict[str, int] = {}
    print(f"auditing {len(plugins)} plugins with {binary}", flush=True)

    # VST2/JUCE plugins call XOpenDisplay() while opening; with no X server
    # they fail to load even though only audio is needed.  Run them under a
    # private Xvfb when available, and skip them with a clear message when it
    # is not installed instead of reporting a bogus "silent" result.
    needs_x = any(plugin["format"] == "vst2" for plugin in plugins)
    vst2_skip_reason = ""
    with contextlib.ExitStack() as stack:
        extra_env: dict[str, str] = {}
        if needs_x and not xvfb.display_available():
            if xvfb.xvfb_binary():
                extra_env = stack.enter_context(xvfb.xvfb_session())
                print(f"using Xvfb on {extra_env['DISPLAY']} for VST2",
                      flush=True)
            else:
                vst2_skip_reason = (
                    "no X server: install xvfb or set DISPLAY; "
                    "VST2 plugins are skipped")
                print(f"warning: {vst2_skip_reason}", file=sys.stderr,
                      flush=True)
        have_display = bool(extra_env) or xvfb.display_available()

        for index, plugin in enumerate(plugins, 1):
            case_dir = Path(tempfile.mkdtemp(prefix="case-", dir=run_dir))
            effect = plugin if plugin["role"] == "effect" else None
            instrument = synth if effect else plugin
            if plugin["format"] == "vst2" and not have_display:
                result = {"status": "skipped",
                          "problems": [vst2_skip_reason],
                          "peak": 0, "rms": 0, "frames": 0, "wall_s": 0}
            else:
                try:
                    result = run_case(binary, case_dir, instrument, effect,
                                      args.timeout, extra_env)
                except Exception as exc:  # noqa: BLE001
                    result = {"status": "harness-error", "problems": [str(exc)],
                              "peak": 0, "rms": 0, "frames": 0, "wall_s": 0}
            record = {"index": index, **{k: plugin.get(k) for k in
                      ("format", "name", "path", "class", "uri", "role", "vendor")}}
            record.update(result)
            counts[result["status"]] = counts.get(result["status"], 0) + 1
            metrics.write(json.dumps(record) + "\n")
            metrics.flush()
            if result["status"] == "skipped":
                print(f"[{index}/{len(plugins)}] {plugin['format']:4s} "
                      f"{plugin['name'][:40]:40s} skipped    "
                      f"({vst2_skip_reason})", flush=True)
            elif result["status"] != "pass":
                print(f"[{index}/{len(plugins)}] {plugin['format']:4s} "
                      f"{plugin['name'][:40]:40s} {result['status']:10s} "
                      f"peak={result.get('peak')} {result.get('problems')}", flush=True)
            elif index % 10 == 0:
                print(f"[{index}/{len(plugins)}] ... {counts}", flush=True)

    print(json.dumps({"run_dir": str(run_dir), "total": len(plugins),
                      "counts": counts}, indent=2))
    metrics.close()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
