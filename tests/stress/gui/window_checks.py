"""X11 window helpers for the external GUI stress driver."""

from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path


def _run(cmd: list[str], timeout: float = 5.0, display: str = ":99") -> str:
    try:
        return subprocess.run(
            cmd, capture_output=True, text=True, timeout=timeout, check=False,
            env={**os.environ, "DISPLAY": display},
        ).stdout
    except (OSError, subprocess.TimeoutExpired):
        return ""


def available() -> bool:
    # xdotool alone is enough: it can list and inspect windows without a WM.
    return bool(shutil.which("xdotool") or shutil.which("wmctrl"))


def windows(display: str = ":99") -> list[tuple[str, str]]:
    """Return (window-id, title) pairs, preferring wmctrl but falling back to xdotool."""
    if shutil.which("wmctrl"):
        result = []
        for line in _run(["wmctrl", "-l"], timeout=5, display=display).splitlines():
            parts = line.split(None, 3)
            if len(parts) == 4:
                result.append((parts[0], parts[3]))
        return result
    if not shutil.which("xdotool"):
        return []
    ids = _run(
        ["xdotool", "search", "--onlyvisible", "--name", ".*"],
        timeout=5,
        display=display,
    ).split()
    seen = set()
    result = []
    for window_id in ids:
        if window_id in seen:
            continue
        seen.add(window_id)
        title = _run(["xdotool", "getwindowname", window_id], display=display).strip()
        result.append((window_id, title))
    return result


def window_count(display: str = ":99") -> int:
    return len(windows(display))


def window_titles(display: str = ":99") -> list[str]:
    return [title for _id, title in windows(display)]


def client_count(display: str = ":99") -> int:
    if not shutil.which("xlsclients"):
        return 0
    text = _run(["xlsclients", "-display", display])
    return len([line for line in text.splitlines() if line.strip()])


def screenshot(path: Path, display: str = ":99") -> str | None:
    if not shutil.which("import"):
        return None
    path.parent.mkdir(parents=True, exist_ok=True)
    try:
        result = subprocess.run(
            ["import", "-display", display, "-window", "root", str(path)],
            capture_output=True,
            text=True,
            timeout=20,
            check=False,
        )
    except (OSError, subprocess.TimeoutExpired):
        return None
    return str(path) if result.returncode == 0 and path.exists() else None


def dump_window_tree(path: Path, display: str = ":99") -> None:
    if not shutil.which("xwininfo"):
        return
    text = _run(["xwininfo", "-display", display, "-root", "-tree"], timeout=10, display=display)
    path.write_text(text, encoding="utf-8")
