#!/usr/bin/env python3
"""Open real plugin editors on the live XWayland session and audit them.

For each instrument in the LMMS scan cache:
  * load a project, open the instrument window (GuiStress plugin_ui),
  * capture the window with xwd,
  * flag an all-black or mostly-black UI,
  * click/drag/key a few places and flag a UI that shows no visible change.

The user's Wayland session is used through XWayland; nothing is locked or
hidden. Results are diagnostics, not assertions about intended behavior.
"""

from __future__ import annotations

import argparse
import glob
import json
import os
import re
import queue
import threading
import signal
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import numpy as np

STRESS_ROOT = Path(__file__).resolve().parent.parent
REPO_ROOT = STRESS_ROOT.parents[1]
sys.path.insert(0, str(STRESS_ROOT / "plugins"))

import audit_cache as A  # noqa: E402

GUI_STRESS = REPO_ROOT / "build-release/tests/stress/GuiStress"
RUNS = Path("/tmp/opencode/lmms-stress/runs")


def find_xauthority() -> str | None:
    candidates = sorted(glob.glob("/run/user/1000/.mutter-Xwaylandauth.*")) + [
        str(Path.home() / ".Xauthority")
    ]
    for candidate in candidates:
        if not Path(candidate).exists():
            continue
        try:
            result = subprocess.run(
                ["xdpyinfo", "-display", ":0"], capture_output=True, timeout=5,
                env={**os.environ, "DISPLAY": ":0", "XAUTHORITY": candidate},
            )
        except (OSError, subprocess.SubprocessError):
            continue
        if result.returncode == 0:
            return candidate
    return None


def xdo(*args: str, env: dict) -> str:
    return subprocess.run(["xdotool", *args], capture_output=True, text=True,
                          env=env, timeout=10).stdout.strip()


def geometry(window: str, env: dict) -> dict:
    out = xdo("getwindowgeometry", "--shell", window, env=env)
    values = {}
    for line in out.splitlines():
        if "=" in line:
            key, value = line.split("=", 1)
            values[key] = int(value)
    return values


def capture(window: str, path: Path, env: dict,
            attempts: int = 6) -> np.ndarray | None:
    for attempt in range(attempts):
        result = subprocess.run(["xwd", "-silent", "-id", window,
                                 "-out", str(path)],
                                capture_output=True, env=env, timeout=20)
        if result.returncode == 0 and path.exists():
            break
        time.sleep(0.7)
    else:
        return None
    data = path.read_bytes()
    if len(data) < 100:
        return None
    header = struct.unpack(">25I", data[:100])
    (hsize, _ver, _fmt, _depth, _w, _h, _xoff, _bo, _bunit, _bborder,
     _bpad, bpp, bytes_line, _vis, _rm, _gm, _bm, _brgb, ncol, _cpix,
     _ww, _wh, _wx, _wy, _bw) = header
    offset = hsize + ncol * 12
    width = header[4]
    height = header[5]
    if bytes_line * height <= 0 or offset + bytes_line * height > len(data):
        return None
    raw = np.frombuffer(data[offset:offset + bytes_line * height], dtype=np.uint8)
    raw = raw.reshape(height, bytes_line)
    if bpp == 32:
        pixels = raw[:, : width * 4].reshape(height, width, 4)[:, :, :3]
    elif bpp == 24:
        pixels = raw[:, : width * 3].reshape(height, width, 3)
    else:
        return None
    return pixels.astype(np.int16)


def image_stats(image: np.ndarray) -> dict:
    flat = image.reshape(-1, 3)
    gray = flat.mean(axis=1)
    # Unique colours on a subsample (full unique can be slow on 4K).
    sample = flat[:: max(1, len(flat) // 50000)]
    unique = len(np.unique(sample, axis=0))
    return {
        "mean": round(float(gray.mean()), 2),
        "std": round(float(gray.std()), 2),
        "black_ratio": round(float((gray < 10).mean()), 3),
        "unique": unique,
    }


def black_area_ratio(image: np.ndarray) -> float:
    height, width = image.shape[:2]
    rows, cols = 6, 8
    dark = 0
    total = 0
    for r in range(rows):
        for c in range(cols):
            tile = image[r * height // rows:(r + 1) * height // rows,
                         c * width // cols:(c + 1) * width // cols]
            if tile.size == 0:
                continue
            total += 1
            gray = tile.mean()
            if gray < 12 and tile.std() < 4:
                dark += 1
    return dark / total if total else 0.0


def diff_ratio(before: np.ndarray, after: np.ndarray) -> float:
    if before.shape != after.shape or before.size == 0:
        return 1.0
    changed = np.abs(before - after).max(axis=2) > 8
    return float(changed.mean())


def read_window_info(proc: subprocess.Popen, timeout: float = 20) -> dict:
    lines: queue.Queue[str] = queue.Queue()

    def reader() -> None:
        try:
            for line in proc.stdout:
                lines.put(line)
        finally:
            lines.put("")

    threading.Thread(target=reader, daemon=True).start()
    buffer = ""
    deadline = time.monotonic() + timeout
    match = None
    while time.monotonic() < deadline:
        try:
            line = lines.get(timeout=0.3)
        except queue.Empty:
            if proc.poll() is not None:
                break
            continue
        if not line:
            break
        buffer += line
        match = re.search(r"window_id=(\d+)", buffer)
        rect = re.search(r"plugin_rect=(-?\d+),(-?\d+),(\d+),(\d+)", buffer)
        editors = re.findall(
            r"editor=(\d+),(-?\d+),(-?\d+),([^\n]*)", buffer)
        if match and rect:
            return {
                "window": int(match.group(1)),
                "rect": tuple(int(v) for v in rect.groups()),
                "editors": [{"id": int(e[0]), "w": int(e[1]), "h": int(e[2]),
                             "title": e[3]} for e in editors],
            }
    if match is None:
        match = re.search(r"window_id=(\d+)", buffer)
    if match:
        rect = re.search(r"plugin_rect=(-?\d+),(-?\d+),(\d+),(\d+)", buffer)
        return {
            "window": int(match.group(1)),
            "rect": tuple(int(v) for v in rect.groups()) if rect else None,
        }
    return {}


def window_title(window: str, env: dict) -> str:
    try:
        return xdo("getwindowname", window, env=env)
    except Exception:  # noqa: BLE001
        return ""


def child_windows(pid: int, env: dict) -> list[str]:
    out = xdo("search", "--pid", str(pid), env=env)
    return [line for line in out.splitlines() if line.strip()]


def audit_plugin(binary: Path, plugin: dict, env: dict, run_dir: Path,
                 hold: int, cycles: int = 0) -> dict:
    case_dir = Path(tempfile.mkdtemp(prefix="ui-", dir=run_dir))
    project = case_dir / "case.mmp"
    project.write_text(A.project_xml(plugin), encoding="utf-8")
    proc = subprocess.Popen(
        [str(binary), "--scenario", "plugin_ui", "--project", str(project)],
        cwd=str(REPO_ROOT),
        env={**env, "LMMS_PLUGIN_UI_SECONDS": str(hold),
             "LMMS_PLUGIN_UI_CYCLES": str(cycles)},
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
    )
    record = {"format": plugin["format"], "name": plugin["name"],
              "path": plugin["path"], "role": plugin["role"]}
    try:
        info = read_window_info(proc)
        window = info.get("window")
        if window is None:
            record["status"] = "no-window"
            err = proc.stderr.read(4000) if proc.stderr else ""
            record["stderr_tail"] = err[-1000:]
            return record
        record["window"] = window
        time.sleep(2.5)  # let the plugin paint its UI

        top = capture(str(window), case_dir / "top.xwd", env)
        plugin_image = None
        rect = info.get("rect")
        if top is not None and rect:
            x, y, w, h = rect
            if w > 50 and h > 50 and x >= 0 and y >= 0 \
                    and x + w <= top.shape[1] and y + h <= top.shape[0]:
                plugin_image = top[y:y + h, x:x + w]
        candidates = []
        for child in child_windows(proc.pid, env):
            if child == str(window):
                continue
            geom = geometry(child, env)
            if geom.get("WIDTH", 0) * geom.get("HEIGHT", 0) > 20000:
                candidates.append((geom["WIDTH"] * geom["HEIGHT"], child, geom))
        candidates.sort(reverse=True)

        shots = []
        editors = info.get("editors") or []
        # The editor is opened asynchronously after the instrument window;
        # enumerate the process' windows by title as well.
        for candidate in child_windows(proc.pid, env):
            title = window_title(candidate, env)
            geom = geometry(candidate, env)
            if geom.get("WIDTH", 0) * geom.get("HEIGHT", 0) < 20000:
                continue
            if not title or title.lower() == "guistress" or "lmms" in title.lower():
                continue
            editors.append({"id": int(candidate), "w": geom["WIDTH"],
                            "h": geom["HEIGHT"], "title": title})
        external = [e for e in editors
                    if "lmms" not in e["title"].lower()
                    and e["w"] * e["h"] > 20000]
        external.sort(key=lambda e: (plugin["name"].lower() not in
                                     e["title"].lower(), -(e["w"] * e["h"])))
        if external:
            editor = external[0]
            image = capture(str(editor["id"]), case_dir / "editor.xwd", env)
            if image is not None:
                shots.append(("editor", image, str(editor["id"])))
                record["editor_title"] = editor["title"]
                record["editor_size"] = [editor["w"], editor["h"]]
                rect = None  # full editor window is the plugin UI
        if plugin_image is not None:
            shots.append(("plugin", plugin_image, str(window)))
        if top is not None:
            shots.append(("top", top, window))
        for _area, child, _geom in candidates[:3]:
            image = capture(child, case_dir / f"child-{child}.xwd", env)
            if image is not None:
                shots.append((f"child-{child}", image, child))

        record["window_stats"] = {
            name: {**image_stats(image),
                   "black_area": round(black_area_ratio(image), 3)}
            for name, image, _ in shots
        }
        best_name, best_image, best_window = max(
            [shot for shot in shots if shot[0] == "editor"],
            key=lambda item: item[1].size, default=(None, None, None))
        if best_image is None:
            best_name, best_image, best_window = max(
                [shot for shot in shots if shot[0] == "plugin"],
                key=lambda item: item[1].size, default=(None, None, None))
        if best_image is None:
            best_name, best_image, best_window = max(
                shots, key=lambda item: item[1].size, default=(None, None, None))
        if best_image is None:
            record["status"] = "no-capture"
            return record
        stats = image_stats(best_image)
        black_area = black_area_ratio(best_image)
        record["primary"] = {"shot": best_name, **stats,
                             "black_area": round(black_area, 3)}

        if stats["black_ratio"] > 0.985 and stats["unique"] < 8:
            record["status"] = "black"
            return record
        if black_area > 0.55:
            record["status"] = "black-area"
            return record

        # Interaction: drag a knob-like area, then Tab/arrow. A UI that never
        # changes any pixel is reported; static displays are a known false
        # positive and are listed as such.
        geom = geometry(str(best_window), env)
        x0, y0 = geom.get("X", 0), geom.get("Y", 0)
        w, h = geom.get("WIDTH", 1), geom.get("HEIGHT", 1)
        if rect:
            x0 += rect[0]
            y0 += rect[1]
            w, h = rect[2], rect[3]
        changes = []
        grid = [(x, y) for y in (0.28, 0.5, 0.72) for x in (0.18, 0.38, 0.58, 0.78)]
        for fx, fy in grid:
            px, py = int(x0 + w * fx), int(y0 + h * fy)
            before = capture(str(best_window), case_dir / "before.xwd", env)
            if before is not None and rect:
                before = before[rect[1]:rect[1] + rect[3],
                                rect[0]:rect[0] + rect[2]]
            xdo("mousemove", "--sync", str(px), str(py), env=env)
            xdo("mousedown", "1", env=env)
            xdo("mousemove", "--sync", str(px + 40), str(py), env=env)
            xdo("mouseup", "1", env=env)
            time.sleep(0.35)
            after = capture(str(best_window), case_dir / "after.xwd", env)
            if after is not None and rect:
                after = after[rect[1]:rect[1] + rect[3],
                              rect[0]:rect[0] + rect[2]]
            if before is not None and after is not None:
                changes.append(diff_ratio(before, after))
        try:
            xdo("windowactivate", "--sync", str(best_window), env=env)
        except Exception:  # noqa: BLE001 - focus is best effort under XWayland
            pass
        for key in ("Tab", "Right", "Up"):
            before = capture(str(best_window), case_dir / "kbefore.xwd", env)
            if before is not None and rect:
                before = before[rect[1]:rect[1] + rect[3],
                                rect[0]:rect[0] + rect[2]]
            xdo("key", "--window", str(best_window), key, env=env)
            time.sleep(0.25)
            after = capture(str(best_window), case_dir / "kafter.xwd", env)
            if after is not None and rect:
                after = after[rect[1]:rect[1] + rect[3],
                              rect[0]:rect[0] + rect[2]]
            if before is not None and after is not None:
                changes.append(diff_ratio(before, after))
        record["interaction_diffs"] = [round(c, 5) for c in changes]
        if changes and max(changes) < 0.0005:
            # Generic parameter panels may not react to blind clicks; only a
            # plugin's own editor is expected to be interactive.
            record["status"] = ("no-visible-response"
                                if best_name == "editor" else "panel-static")
        else:
            record["status"] = "ok"
        return record
    finally:
        try:
            proc.send_signal(signal.SIGTERM)
            proc.wait(timeout=5)
        except (subprocess.TimeoutExpired, ProcessLookupError):
            proc.kill()


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", default="build-release")
    parser.add_argument("--name", default="")
    parser.add_argument("--format", default="all")
    parser.add_argument("--limit", type=int, default=0)
    parser.add_argument("--hold", type=int, default=12)
    parser.add_argument("--cycles", type=int, default=0,
                        help="open/close the plugin editor this many times")
    parser.add_argument("--run-id", default="")
    parser.add_argument("--gui-stress", default=None)
    parser.add_argument("--plugin-dir", default=None)
    args = parser.parse_args(argv)

    binary = (Path(args.gui_stress) if args.gui_stress
              else Path(args.build).resolve() / "tests/stress/GuiStress")
    if not binary.is_file():
        print(f"missing {binary}", file=sys.stderr)
        return 2
    authority = find_xauthority()
    if authority is None:
        print("no usable XWayland display (:0)", file=sys.stderr)
        return 2
    env = {
        **os.environ,
        "DISPLAY": ":0",
        "XAUTHORITY": authority,
        "QT_QPA_PLATFORM": "xcb",
        "LMMS_STRESS_HOME": "/tmp/opencode/gui-audit-home",
        "LMMS_PLUGIN_DIR": str(Path(args.plugin_dir) if args.plugin_dir
                               else REPO_ROOT / "build-release/plugins"),
    }
    (Path("/tmp/opencode/gui-audit-home/lmms")).mkdir(parents=True, exist_ok=True)

    plugins = [p for p in A.load_plugins() if p["role"] == "instrument"]
    if args.format != "all":
        plugins = [p for p in plugins if p["format"] == args.format]
    if args.name:
        plugins = [p for p in plugins if args.name.lower() in p["name"].lower()]
    if args.limit:
        plugins = plugins[: args.limit]

    run_id = args.run_id or time.strftime("plugingui-%Y%m%d-%H%M%S")
    run_dir = RUNS / run_id
    run_dir.mkdir(parents=True, exist_ok=True)
    metrics = (run_dir / "gui-audit.jsonl").open("w", encoding="utf-8")
    counts: dict[str, int] = {}
    print(f"GUI audit of {len(plugins)} plugins on :0 ({authority})", flush=True)
    for index, plugin in enumerate(plugins, 1):
        try:
            record = audit_plugin(binary, plugin, env, run_dir, args.hold,
                                  args.cycles)
        except Exception as exc:  # noqa: BLE001
            record = {"format": plugin["format"], "name": plugin["name"],
                      "role": plugin["role"], "status": "harness-error",
                      "error": str(exc)}
        counts[record["status"]] = counts.get(record["status"], 0) + 1
        metrics.write(json.dumps(record) + "\n")
        metrics.flush()
        print(f"[{index}/{len(plugins)}] {record['format']:4s} "
              f"{record['name'][:38]:38s} {record['status']:20s} "
              f"{record.get('primary', {})}", flush=True)
    print(json.dumps({"run_dir": str(run_dir), "counts": counts}, indent=2))
    metrics.close()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
