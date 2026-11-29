#!/usr/bin/env python3
"""Hide (unmap) the Xephyr window on the host display so probes stay unobtrusive."""
import sys
from Xlib import X, display

title = sys.argv[1] if len(sys.argv) > 1 else "lmms-xephyr-probe"
d = display.Display(":0")
root = d.screen().root


def walk(win, depth=0):
    try:
        children = win.query_tree().children
    except Exception:
        return
    for child in children:
        try:
            name = child.get_wm_name()
        except Exception:
            name = None
        if name and title in str(name):
            child.unmap()
            d.sync()
            print(f"unmapped window 0x{child.id:x} '{name}'")
            return True
        if depth < 3 and walk(child, depth + 1):
            return True
    return False


print("found" if walk(root) else "not found")
