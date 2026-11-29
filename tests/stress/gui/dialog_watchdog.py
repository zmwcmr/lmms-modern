"""Close unexpected modal dialogs through the X11 window manager."""

from __future__ import annotations

import os
import shutil
import subprocess
import threading
import time
from pathlib import Path

# Keep these narrow: the main window title contains words like "project"
# and "LMMS", so a broad match would send Escape to the editor itself.
DIALOG_WORDS = (
    "error",
    "warning",
    "could not",
    "couldn't",
    "couldn’t",
    "failed",
    "import file",
    "working directory",
    "setup",
    "missing",
    "not found",
)


class DialogWatchdog(threading.Thread):
    def __init__(self, display: str = ":99", interval: float = 0.5):
        super().__init__(daemon=True)
        self.display = display
        self.interval = interval
        self.stop_event = threading.Event()
        self.events: list[dict] = []
        self.tools = bool(shutil.which("xdotool") or shutil.which("wmctrl"))

    def _windows(self) -> list[tuple[str, str]]:
        if not self.tools:
            return []
        try:
            import window_checks

            return window_checks.windows(self.display)
        except Exception:  # noqa: BLE001
            return []

    def run(self) -> None:
        while not self.stop_event.wait(self.interval):
            for window_id, title in self._windows():
                lowered = title.lower()
                if not any(word in lowered for word in DIALOG_WORDS):
                    continue
                if any(event["window"] == window_id for event in self.events):
                    continue
                event = {"time": time.time(), "window": window_id, "title": title}
                self.events.append(event)
                try:
                    env = {**os.environ, "DISPLAY": self.display}
                    # windowactivate needs an EWMH window manager; a bare
                    # Xephyr server has none, so fall back to setting the
                    # input focus directly and sending a real (XTEST) key.
                    subprocess.run(
                        ["xdotool", "windowfocus", "--sync", window_id],
                        check=False,
                        timeout=5,
                        env=env,
                        stderr=subprocess.DEVNULL,
                    )
                    subprocess.run(
                        ["xdotool", "key", "--clearmodifiers", "Escape"],
                        check=False,
                        timeout=5,
                        env=env,
                        stderr=subprocess.DEVNULL,
                    )
                    if any(window_id == current for current, _ in self._windows()):
                        subprocess.run(
                            ["xdotool", "key", "--window", window_id, "Escape"],
                            check=False,
                            timeout=5,
                            env=env,
                            stderr=subprocess.DEVNULL,
                        )
                    if any(window_id == current for current, _ in self._windows()):
                        subprocess.run(
                            ["xdotool", "windowclose", window_id],
                            check=False,
                            timeout=5,
                            env=env,
                            stderr=subprocess.DEVNULL,
                        )
                    time.sleep(0.2)
                    event["dismissed"] = not any(
                        window_id == current for current, _title in self._windows()
                    )
                except (OSError, subprocess.TimeoutExpired):
                    event["dismissed"] = False

    def stop(self) -> list[dict]:
        self.stop_event.set()
        self.join(timeout=2)
        return self.events


def save_events(events: list[dict], path: Path) -> None:
    import json

    path.write_text(json.dumps(events, indent=2), encoding="utf-8")
