#!/usr/bin/env python3
"""Optional private Xvfb display for headless X11-only plugin work.

VST2 plugins built with JUCE call XOpenDisplay() while opening, so loading
them without any X server fails even when no editor is requested.  Tests that
audit those plugins can run under Xvfb when it is installed; when it is not,
callers should skip the VST2 cases with a clear message instead of reporting
them as silent failures.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import tempfile
import time
from contextlib import contextmanager
from pathlib import Path


class XvfbUnavailable(RuntimeError):
    """Raised when no Xvfb binary is installed."""


def xvfb_binary() -> str | None:
    return shutil.which("Xvfb")


def display_available(display: str | None = None) -> bool:
    """True when the given (or current) DISPLAY accepts connections."""
    if display is None:
        display = os.environ.get("DISPLAY", "")
    if not display:
        return False
    try:
        result = subprocess.run(
            ["xdpyinfo", "-display", display],
            capture_output=True, timeout=5,
        )
    except (OSError, subprocess.SubprocessError):
        return False
    return result.returncode == 0


def _free_display() -> str:
    for number in range(99, 200):
        socket = Path(f"/tmp/.X11-unix/X{number}")
        lock = Path(f"/tmp/.X{number}-lock")
        if not socket.exists() and not lock.exists():
            return f":{number}"
    raise XvfbUnavailable("no free X display number in :99..:199")


@contextmanager
def xvfb_session(size: str = "1280x800x24", startup_timeout: float = 12.0):
    """Start a private Xvfb and yield an environment using its DISPLAY."""
    binary = xvfb_binary()
    if binary is None:
        raise XvfbUnavailable("Xvfb is not installed")

    display = _free_display()
    log = tempfile.NamedTemporaryFile(
        prefix="xvfb-", suffix=".log", delete=False)
    proc = subprocess.Popen(
        [binary, display, "-screen", "0", size,
         "-nolisten", "tcp", "-ac", "-noreset"],
        stdout=log, stderr=log, start_new_session=True,
    )
    try:
        deadline = time.monotonic() + startup_timeout
        while time.monotonic() < deadline:
            if proc.poll() is not None:
                break
            if display_available(display):
                env = {**os.environ, "DISPLAY": display}
                # -ac disables access control; do not hand over a stale cookie.
                env.pop("XAUTHORITY", None)
                yield env
                return
            time.sleep(0.1)
        raise XvfbUnavailable(
            f"Xvfb did not become ready on {display}; see {log.name}")
    finally:
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait(timeout=3)
        log.close()
