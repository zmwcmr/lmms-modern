#!/usr/bin/env python3
"""Prove that python-xlib XTEST can drive a nested Xephyr display (xdotool role)."""
import subprocess
import sys
import time

from Xlib import X, XK, display
from Xlib.ext import xtest

DISPLAY = ":99"
proc = subprocess.Popen(
    ["xev", "-display", DISPLAY],
    stdout=subprocess.PIPE,
    stderr=subprocess.STDOUT,
)
time.sleep(1.0)

d = display.Display(DISPLAY)
root = d.screen().root
target = None


def walk(win, depth=0):
    global target
    try:
        children = win.query_tree().children
    except Exception:
        return
    for child in children:
        try:
            name = child.get_wm_name()
        except Exception:
            name = None
        if name and "Event Tester" in str(name):
            target = child
            return
        if depth < 3:
            walk(child, depth + 1)


walk(root)
if target is None:
    print("xev window not found")
    proc.kill()
    sys.exit(1)

target.set_input_focus(X.RevertToParent, X.CurrentTime)
d.sync()
time.sleep(0.2)

keycode = d.keysym_to_keycode(XK.string_to_keysym("a"))
xtest.fake_input(d, X.KeyPress, keycode)
xtest.fake_input(d, X.KeyRelease, keycode)
xtest.fake_input(d, X.MotionNotify, x=530, y=400)
xtest.fake_input(d, X.ButtonPress, 1)
xtest.fake_input(d, X.ButtonRelease, 1)
d.sync()
time.sleep(0.5)

proc.terminate()
try:
    out = proc.communicate(timeout=3)[0].decode("utf-8", "replace")
except subprocess.TimeoutExpired:
    proc.kill()
    out = ""

have_key = "KeyPress" in out and "keysym 0x61" in out
have_button = "ButtonPress" in out
print("keypress:", have_key, "buttonpress:", have_button)
if not (have_key and have_button):
    print(out[-1200:])
    sys.exit(1)
