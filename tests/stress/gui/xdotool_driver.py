#!/usr/bin/env python3
"""Random but bounded X11 input for LMMS GUI/plugin windows."""

from __future__ import annotations

import argparse
import random
import shutil
import subprocess
import time


def _run(cmd: list[str], timeout: float = 5) -> str:
    try:
        return subprocess.run(
            cmd, capture_output=True, text=True, timeout=timeout, check=False
        ).stdout
    except (OSError, subprocess.TimeoutExpired):
        return ""


def find_window(name: str) -> str | None:
    output = _run(["xdotool", "search", "--name", name]).split()
    return output[0] if output else None


def geometry(window: str) -> tuple[int, int]:
    text = _run(["xdotool", "getwindowgeometry", "--shell", window])
    values = {}
    for line in text.splitlines():
        if "=" in line:
            key, value = line.split("=", 1)
            values[key] = value
    try:
        return int(values.get("WIDTH", "800")), int(values.get("HEIGHT", "600"))
    except ValueError:
        return 800, 600


def visible_windows(exclude: list[str]) -> list[tuple[str, str]]:
    """Return mapped top-level windows that are safe to click."""
    ids = _run(["xdotool", "search", "--onlyvisible", "--name", ".*"]).split()
    result: list[tuple[str, str]] = []
    for window in dict.fromkeys(ids):
        title = _run(["xdotool", "getwindowname", window]).strip()
        if not title:
            continue
        if any(part.lower() in title.lower() for part in exclude):
            continue
        width, height = geometry(window)
        if width < 80 or height < 60:
            continue
        result.append((window, title))
    return result


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--window", default="LMMS")
    parser.add_argument("--seconds", type=float, default=10)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--clicks", type=int, default=100)
    parser.add_argument("--all-windows", action="store_true",
                        help="click main and plugin/dialog windows too")
    parser.add_argument("--drag", action="store_true",
                        help="random drag gestures")
    parser.add_argument("--scroll", action="store_true",
                        help="random wheel events")
    parser.add_argument("--exclude-title", action="append", default=[],
                        help="skip windows whose title contains this text")
    args = parser.parse_args()
    if not shutil.which("xdotool"):
        print("xdotool not found; skipping")
        return 2

    main_window = find_window(args.window)
    if main_window is None and not args.all_windows:
        print(f"window not found: {args.window}")
        return 3
    rng = random.Random(args.seed)
    keys = [
        "space", "Left", "Right", "Up", "Down", "Home", "End",
        "Tab", "ctrl+z", "ctrl+shift+z",
    ]
    deadline = time.monotonic() + args.seconds
    clicks = 0
    seen_titles: set[str] = set()
    while time.monotonic() < deadline and clicks < args.clicks:
        targets = visible_windows(args.exclude_title) if args.all_windows else []
        if main_window is not None:
            targets.append((main_window, "main"))
        if not targets:
            time.sleep(0.1)
            continue
        window, title = rng.choice(targets)
        seen_titles.add(title)
        width, height = geometry(window)
        if width < 20 or height < 40:
            time.sleep(0.05)
            continue
        # Keep away from the title bar so random clicks do not close windows.
        x = rng.randrange(8, max(9, width - 8))
        y = rng.randrange(36, max(37, height - 8))
        action = rng.randrange(5 if args.drag else 4)
        if action == 0:
            _run(["xdotool", "mousemove", "--window", window, str(x), str(y)])
            _run(["xdotool", "click", "1"])
            clicks += 1
        elif action == 1:
            _run(["xdotool", "mousemove", "--window", window, str(x), str(y)])
            if args.scroll:
                _run(["xdotool", "click", str(rng.choice([4, 5]))])
            else:
                _run(["xdotool", "click", "1"])
            clicks += 1
        elif action == 2:
            _run(["xdotool", "windowfocus", window])
            _run(["xdotool", "key", rng.choice(keys)])
        elif action == 3:
            _run(["xdotool", "mousemove", "--window", window, str(x), str(y)])
            _run(["xdotool", "mousedown", "1"])
            x2 = rng.randrange(8, max(9, width - 8))
            y2 = rng.randrange(36, max(37, height - 8))
            _run(["xdotool", "mousemove", "--window", window, str(x2), str(y2)])
            _run(["xdotool", "mouseup", "1"])
            clicks += 1
        else:
            _run(["xdotool", "mousemove", "--window", window, str(x), str(y)])
            _run(["xdotool", "mousedown", "1"])
            _run(["xdotool", "mousemove", "--window", window,
                  str(min(width - 8, x + rng.randint(-80, 80))),
                  str(min(height - 8, y + rng.randint(-40, 40)))])
            _run(["xdotool", "mouseup", "1"])
            clicks += 1
        time.sleep(0.02)
    print(f"window={main_window} clicks={clicks} seconds={args.seconds} "
          f"windows={sorted(seen_titles)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
