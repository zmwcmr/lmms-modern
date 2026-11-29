#!/usr/bin/env python3
"""Drive GuiStress one scenario per process, offscreen, X11 or Wayland."""

from __future__ import annotations

import argparse
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

GUI_DIR = Path(__file__).resolve().parent
if str(GUI_DIR) not in sys.path:
    sys.path.insert(0, str(GUI_DIR))

import gui_checks  # noqa: E402
import window_checks  # noqa: E402
from dialog_watchdog import DialogWatchdog, save_events  # noqa: E402

DEFAULT_SCENARIOS = [
    "startup_quit",
    "track_crud",
    "editors",
    "undo_redo",
    "mixer_effects",
    "resize",
    "keyboard",
    "random_actions",
    "load_play_save",
    "subwindows",
    "plugin_browser",
    "piano_roll_record",
    "sfizz_editor",
]


class XvfbSession:
    """Standalone X11 display.

    Prefers Xvfb (works headless). When Xvfb is not installed but Xephyr and
    an outer X display (Xwayland/X11) exist, run a nested Xephyr instead, so
    the X11 lane still works on desktop machines without Xvfb.
    """

    def __init__(self, display: str = ":99", size: str = "1920x1080x24"):
        self.display = display
        self.size = size
        self.xserver: subprocess.Popen | None = None
        self.wm: subprocess.Popen | None = None

    def _wait_for_socket(self, timeout: float = 10.0) -> None:
        number = self.display.lstrip(":")
        socket = Path(f"/tmp/.X11-unix/X{number}")
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if socket.exists():
                return
            if self.xserver is not None and self.xserver.poll() is not None:
                raise RuntimeError(f"X server exited with {self.xserver.returncode}")
            time.sleep(0.1)
        raise RuntimeError(f"X server did not create {socket}")

    def __enter__(self):
        xvfb = shutil.which("Xvfb")
        xephyr = shutil.which("Xephyr")
        if xvfb:
            cmd = [xvfb, self.display, "-screen", "0", self.size,
                   "-nolisten", "tcp"]
            mode = "xvfb"
        elif xephyr and os.environ.get("DISPLAY"):
            # Xephyr takes the screen size without a screen index.
            cmd = [xephyr, self.display, "-screen", self.size,
                   "-nolisten", "tcp"]
            mode = "xephyr"
        else:
            raise RuntimeError(
                "no Xvfb, and no Xephyr with an outer DISPLAY; "
                "install xorg-x11-server-Xvfb"
            )
        self.mode = mode
        self.xserver = subprocess.Popen(
            cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )
        self._wait_for_socket()
        if shutil.which("openbox"):
            self.wm = subprocess.Popen(
                [shutil.which("openbox")],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                env={**os.environ, "DISPLAY": self.display},
            )
        return self

    def __exit__(self, *_exc):
        for proc in (self.wm, self.xserver):
            if proc is not None and proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    proc.kill()


class WaylandSession:
    """Private headless Wayland compositor (mutter --headless).

    Independent of the logged-in session, so it keeps working while the
    screen is locked and never shows test windows on the real desktop.
    """

    def __init__(self, name: str | None = None, size: str = "1920x1080"):
        self.name = name or f"wayland-lmms-{os.getpid()}"
        self.size = size
        self.proc: subprocess.Popen | None = None
        self.runtime_dir = (
            os.environ.get("XDG_RUNTIME_DIR") or f"/run/user/{os.getuid()}"
        )

    def __enter__(self):
        mutter = shutil.which("mutter")
        if not mutter:
            raise RuntimeError("mutter not found; cannot start a Wayland compositor")
        if not Path(self.runtime_dir).is_dir():
            raise RuntimeError(f"XDG_RUNTIME_DIR not found: {self.runtime_dir}")
        env = {**os.environ, "XDG_RUNTIME_DIR": self.runtime_dir}
        self.proc = subprocess.Popen(
            [mutter, "--headless", "--wayland",
             f"--wayland-display={self.name}",
             "--virtual-monitor", self.size],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=env,
        )
        socket = Path(self.runtime_dir) / self.name
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline:
            if socket.exists():
                return self
            if self.proc.poll() is not None:
                raise RuntimeError(
                    f"mutter exited with {self.proc.returncode}"
                )
            time.sleep(0.1)
        raise RuntimeError(f"Wayland socket {socket} was not created")

    def environment(self) -> dict[str, str]:
        return {
            "XDG_RUNTIME_DIR": self.runtime_dir,
            "WAYLAND_DISPLAY": self.name,
        }

    def __exit__(self, *_exc):
        if self.proc is not None and self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.proc.kill()


def resolve_binary(build: str) -> Path:
    path = Path(build)
    if path.is_dir():
        candidates = [
            path / "tests" / "stress" / "GuiStress",
            path / "tests" / "GuiStress",
            path / "GuiStress",
        ]
        path = next((candidate for candidate in candidates if candidate.exists()),
                    candidates[0])
    return path.resolve()


def run_scenario(
    binary: Path,
    scenario: str,
    project: str | None,
    output: Path,
    timeout: float,
    display: str | None,
    wayland_env: dict[str, str] | None = None,
) -> gui_checks.GuiResult:
    result = gui_checks.GuiResult(scenario=scenario)
    env = dict(os.environ)
    env["LMMS_STRESS_HOME"] = str(output.parent / "home")
    # The stress binary lives in <build>/tests/stress; without this the
    # plugin factory does not find the freshly built plugin modules when the
    # isolated HOME has no scan cache yet.
    env.setdefault("LMMS_PLUGIN_DIR", str(binary.parent.parent.parent / "plugins"))
    if wayland_env is not None:
        env.update(wayland_env)
        env["QT_QPA_PLATFORM"] = "wayland"
        display = None
    elif display:
        env["DISPLAY"] = display
        env["QT_QPA_PLATFORM"] = "xcb"
    else:
        env["QT_QPA_PLATFORM"] = "offscreen"

    # Window counting, screenshots and the X11 modal watchdog need an X
    # server; they are skipped on Wayland/offscreen. Counting on the default
    # display would otherwise report unrelated windows as leaks.
    watchdog = DialogWatchdog(display or ":99")
    if display:
        result.windows_before = window_checks.window_count(display)
        result.clients_before = window_checks.client_count(display)
        watchdog.start()

    cmd = [str(binary), "--scenario", scenario, "--output", str(output)]
    if project:
        cmd += ["--project", project]
    started = time.monotonic()
    proc = subprocess.Popen(
        cmd,
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        start_new_session=True,
    )
    try:
        stdout, stderr = proc.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        result.timed_out = True
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        stdout, stderr = proc.communicate(timeout=10)

    events = watchdog.stop() if display else []
    if events:
        save_events(events, output.parent / "dialogs.json")
        result.modal_seen = any(
            not event.get("dismissed", False) for event in events
        )
    result.exit_code = proc.returncode
    result.signal = -proc.returncode if proc.returncode < 0 else None
    result.wall_s = round(time.monotonic() - started, 3)
    result.stdout = stdout.decode("utf-8", errors="replace")[-8000:]
    result.stderr = stderr.decode("utf-8", errors="replace")[-16000:]
    if display:
        result.windows_after = window_checks.window_count(display)
        result.clients_after = window_checks.client_count(display)
        result.screenshot = window_checks.screenshot(
            output.parent / "screenshot.png", display
        )
        window_checks.dump_window_tree(output.parent / "windows.txt", display)
    gui_checks.validate(result)
    return result


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", default="build")
    parser.add_argument("--binary", default=None)
    parser.add_argument("--scenarios", default=",".join(DEFAULT_SCENARIOS))
    parser.add_argument("--project", default=None)
    parser.add_argument("--timeout", type=float, default=30)
    parser.add_argument("--xvfb", "--x11", dest="xvfb", action="store_true",
                        help="run on an X11 display (Xvfb, or nested Xephyr)")
    parser.add_argument("--wayland", action="store_true",
                        help="run on a private headless Wayland compositor")
    parser.add_argument(
        "--external-display",
        action="store_true",
        help="use the already running X server given by --display (e.g. Xephyr)",
    )
    parser.add_argument("--display", default=":99")
    parser.add_argument("--run-id", default=None)
    args = parser.parse_args(argv)

    binary = Path(args.binary) if args.binary else resolve_binary(args.build)
    if not binary.exists():
        print(f"GuiStress binary not found: {binary}", file=sys.stderr)
        return 2
    run_id = args.run_id or time.strftime("gui-%Y%m%d-%H%M%S")
    run_dir = Path("/tmp/opencode/lmms-stress/gui") / run_id
    run_dir.mkdir(parents=True, exist_ok=True)
    scenarios = [s for s in args.scenarios.split(",") if s]
    if args.project is None:
        demo = GUI_DIR.parents[2] / "data/projects/shorties/Crunk(Demo).mmp"
        if demo.exists():
            args.project = str(demo)

    results = []

    def run_all(display: str | None, wayland_env: dict[str, str] | None = None) -> None:
        for scenario in scenarios:
            out = run_dir / scenario
            out.mkdir(parents=True, exist_ok=True)
            result = run_scenario(
                binary, scenario, args.project, out / "out.mmp",
                args.timeout, display, wayland_env
            )
            results.append(result)
            suffix = (
                f"windows={result.windows_before}->{result.windows_after} "
                if display else ""
            )
            print(
                f"{scenario:16s} {result.exit_code} {result.wall_s:6.1f}s "
                f"{suffix}{result.problems}",
                flush=True,
            )

    if args.wayland:
        try:
            with WaylandSession() as session:
                run_all(None, session.environment())
        except RuntimeError as exc:
            print(f"wayland lane skipped: {exc}", flush=True)
            return 0
    elif args.external_display:
        run_all(args.display)
    elif args.xvfb:
        with XvfbSession(args.display):
            run_all(args.display)
    else:
        run_all(None)

    summary = {
        "run_id": run_id,
        "binary": str(binary),
        "mode": (
            "wayland" if args.wayland
            else ("x11" if (args.xvfb or args.external_display) else "offscreen")
        ),
        "total": len(results),
        "failures": sum(1 for result in results if result.problems),
        "results": [result.to_dict() for result in results],
    }
    (run_dir / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(json.dumps({k: summary[k] for k in ("run_id", "total", "failures")}, indent=2))
    return 0 if summary["failures"] == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
