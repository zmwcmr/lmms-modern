#!/usr/bin/env python3
"""Summarize the stress harness results for triage."""
from __future__ import annotations

import json
import sys
from collections import Counter
from pathlib import Path

WORK = Path("/tmp/opencode/lmms-stress")


def main() -> int:
    runs = sorted(WORK.glob("runs/*/summary.json"))
    if not runs:
        print("no runs yet")
        return 0
    since = float(sys.argv[1]) if len(sys.argv) > 1 else 0.0
    total = Counter()
    bad = []
    walls = []
    maxrss = 0
    for path in runs:
        try:
            s = json.loads(path.read_text())
        except Exception:
            continue
        if path.stat().st_mtime < since:
            continue
        total.update({s.get("by_status", {}).get(k, 0): 0 for k in []})
        for status, count in s.get("by_status", {}).items():
            total[status] += count
        walls.append(s.get("wall_p50", 0))
        maxrss = max(maxrss, s.get("rss_max_kb", 0))
        for st, n in s.get("by_status", {}).items():
            if st != "pass":
                bad.append((path.parent.name, st, n))
    print("status totals:", dict(total))
    if walls:
        print(f"p50 render (median of medians): {sorted(walls)[len(walls)//2]:.2f}s")
    print(f"max RSS: {maxrss/1024:.0f} MB")
    if bad:
        print("non-pass runs:")
        for name, st, n in bad:
            print(f"  {name}: {st} x{n}")
    else:
        print("all recorded runs passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
