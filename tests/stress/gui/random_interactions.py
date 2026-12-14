#!/usr/bin/env python3
"""Click around a real plugin editor and the LMMS window with xdotool.

This is the interactive counterpart of gui_scenarios.py: GuiStress loads a
real plugin project and keeps the editor open, then xdotool drives random
clicks, drags, wheel events and keys across every mapped window. It is
deliberately exploratory: the pass/fail signal is a crash, hang, sanitizer
marker, or a CLAP thread violation, not a pixel-perfect UI assertion.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

GUI_DIR = Path(__file__).resolve().parent
STRESS_ROOT = GUI_DIR.parent
REPO_ROOT = STRESS_ROOT.parents[1]
if str(STRESS_ROOT) not in sys.path:
    sys.path.insert(0, str(STRESS_ROOT))
if str(GUI_DIR) not in sys.path:
    sys.path.insert(0, str(GUI_DIR))

import window_checks  # noqa: E402
from gui_scenarios import XvfbSession  # noqa: E402
from plugins import fixtures, inventory  # noqa: E402


def _wait_for_title(display: str, needle: str, timeout: float) -> bool:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if any(needle.lower() in title.lower()
               for title in window_checks.window_titles(display)):
            return True
        time.sleep(0.25)
    return False


def _stop(proc: subprocess.Popen) -> tuple[int, int, str]:
    if proc.poll() is None:
        try:
            os.killpg(proc.pid, signal.SIGINT)
        except ProcessLookupError:
            pass
        try:
            stdout, stderr = proc.communicate(timeout=20)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            stdout, stderr = proc.communicate(timeout=10)
    else:
        stdout, stderr = proc.communicate()
    return (
        proc.returncode,
        -proc.returncode if proc.returncode < 0 else 0,
        (stdout + stderr).decode("utf-8", errors="replace"),
    )


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", default="build")
    parser.add_argument("--project", default="")
    parser.add_argument("--scenario", default="plugin_ui",
                        choices=("plugin_ui", "effect_ui", "ui_soak"))
    parser.add_argument("--effect", default="",
                        help="effect id for --scenario effect_ui")
    parser.add_argument("--plugin", default="dexed")
    parser.add_argument("--seconds", type=float, default=900)
    parser.add_argument("--cycles", type=int, default=0)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--display", default=":99")
    parser.add_argument("--external-display", action="store_true")
    parser.add_argument("--replace", action="store_true",
                        help="replace the instrument at the end (destructive)")
    parser.add_argument("--destructive", action="store_true",
                        help="also click Save/Load/Open/Delete/Clear buttons")
    parser.add_argument("--run-id", default="plugin-random")
    args = parser.parse_args(argv)

    binary = Path(args.build)
    if binary.is_dir():
        binary = binary / "lmms"
    binary = binary.resolve()
    gui_stress = binary.parent / "tests" / "stress" / "GuiStress"
    if not gui_stress.exists():
        print(f"missing GuiStress: {gui_stress}", file=sys.stderr)
        return 2
    if not shutil.which("xdotool"):
        print("xdotool not found", file=sys.stderr)
        return 2

    project = Path(args.project) if args.project else None
    plugin = None
    if args.scenario == "ui_soak":
        if project is None:
            project = REPO_ROOT / "data" / "projects" / "shorties" / "Crunk(Demo).mmp"
        data = project.read_bytes()
    elif args.scenario == "effect_ui" and project is None:
        plugins = inventory.discover(include_optional=True)
        effect_id = args.effect or args.plugin
        try:
            plugin = inventory.by_id(plugins, effect_id)
        except KeyError:
            print(f"effect not in inventory: {effect_id}", file=sys.stderr)
            return 2
        data = fixtures.load_or_create(plugin, "effects")
    elif project is None:
        plugins = inventory.discover(include_optional=True)
        try:
            plugin = inventory.by_id(plugins, args.plugin)
        except KeyError:
            print(f"plugin not in inventory: {args.plugin}", file=sys.stderr)
            return 2
        data = fixtures.load_or_create(plugin, "instruments")
    else:
        data = project.read_bytes()

    run_dir = Path("/tmp/opencode/lmms-stress/gui") / args.run_id
    run_dir.mkdir(parents=True, exist_ok=True)
    project_path = run_dir / "project.mmp"
    project_path.write_bytes(data)

    # Give LMMS a throw-away data tree: random clicks can reach Save/Open
    # and must never overwrite the repository's demo projects.
    data_dir = run_dir / "data"
    if not data_dir.exists():
        shutil.copytree(REPO_ROOT / "data", data_dir)

    env = {**os.environ,
           "LMMS_DATA_DIR": str(data_dir),
           "LMMS_PLUGIN_DIR": str(binary.parent / "plugins"),
           "QT_QPA_PLATFORM": "xcb"}
    if args.scenario == "ui_soak":
        env["LMMS_UI_SOAK_SECONDS"] = str(int(args.seconds + 15))
    elif args.scenario == "effect_ui":
        env["LMMS_EFFECT_UI_SECONDS"] = str(int(args.seconds + 15))
    else:
        env["LMMS_PLUGIN_UI_SECONDS"] = str(int(args.seconds + 8))
        env["LMMS_PLUGIN_UI_CYCLES"] = str(max(0, args.cycles))
        env["LMMS_PLUGIN_UI_PANEL"] = "1"
        if args.replace:
            env["LMMS_PLUGIN_UI_REPLACE"] = "1"
    env.pop("LMMS_CLAP_INPROCESS", None)

    result = {
        "plugin": plugin["id"] if plugin else None,
        "scenario": args.scenario,
        "project": str(project_path),
        "seconds": args.seconds,
        "cycles": args.cycles,
        "windows": [],
        "driver": None,
        "exit_code": None,
        "signal": None,
        "problems": [],
    }

    def run(display: str) -> None:
        env["DISPLAY"] = display
        proc = subprocess.Popen(
            [str(gui_stress), "--scenario", args.scenario,
             "--project", str(project_path)],
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            start_new_session=True,
        )
        if not _wait_for_title(display, "LMMS", 90):
            result["problems"].append("main window never appeared")
        time.sleep(2.5)
        try:
            driver = subprocess.run(
                [sys.executable, str(GUI_DIR / "xdotool_driver.py"),
                 "--all-windows", "--seconds", str(args.seconds),
                 "--clicks", "0",
                 "--seed", str(args.seed), "--drag", "--scroll",
                 "--exclude-title", "LMMS tests",
                 "--exclude-title", "GuiStress"],
                env={**env, "DISPLAY": display},
                capture_output=True, text=True, timeout=args.seconds + 60,
                check=False,
            )
            result["driver"] = driver.stdout.strip()
            if driver.returncode != 0:
                result["problems"].append(
                    f"driver exit {driver.returncode}: {driver.stderr[-500:]}")
        except subprocess.TimeoutExpired:
            result["problems"].append("xdotool driver timed out")
        result["windows"] = window_checks.window_titles(display)
        window_checks.screenshot(run_dir / "screen.png", display)
        try:
            stdout, stderr = proc.communicate(timeout=args.seconds + 90)
            code = proc.returncode
            sig = -code if code is not None and code < 0 else 0
            text = (stdout + stderr).decode("utf-8", errors="replace")
            result["exit_code"] = code
            result["signal"] = sig
        except subprocess.TimeoutExpired:
            code, sig, text = _stop(proc)
            result["exit_code"] = code
            result["signal"] = sig
            result["problems"].append("timeout waiting for GuiStress")
        (run_dir / "gui.log").write_text(text, encoding="utf-8")
        if sig:
            result["problems"].append(f"signal {sig}")
        elif code != 0:
            result["problems"].append(f"exit code {code}")
        for marker in ("Segmentation fault", "SIGSEGV", "AddressSanitizer",
                       "LeakSanitizer", "wrong thread"):
            if marker.lower() in text.lower():
                result["problems"].append(f"marker: {marker}")

    if args.external_display:
        run(args.display)
    else:
        with XvfbSession(args.display, "1600x1000x24"):
            run(args.display)

    shutil.rmtree(data_dir, ignore_errors=True)
    (run_dir / "result.json").write_text(json.dumps(result, indent=2),
                                         encoding="utf-8")
    summary = {k: result[k] for k in ("plugin", "exit_code", "problems")}
    print(json.dumps(summary, indent=2))
    return 0 if not result["problems"] else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
