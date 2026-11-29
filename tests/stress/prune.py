#!/usr/bin/env python3
"""Prune old stress-run artifacts while keeping the newest runs.

The stress harness copies every failure under tests/stress/failures/<run-id>
and keeps render scratch under /tmp/opencode/lmms-stress/runs/<run-id>.
A long campaign accumulates a lot of these; this helper keeps the newest N
of each and removes the rest. Successful renders are normally deleted by the
runner, so the remaining WAVs are usually failures or soak outputs.

Usage:
    python3 tests/stress/prune.py --keep-failures 20 --keep-runs 20 --dry-run
    python3 tests/stress/prune.py --keep-failures 20 --keep-runs 20
"""

from __future__ import annotations

import argparse
import shutil
import sys
from pathlib import Path

STRESS_ROOT = Path(__file__).resolve().parent


def _dirs_by_mtime(root: Path) -> list[Path]:
    if not root.is_dir():
        return []
    return sorted(
        (path for path in root.iterdir() if path.is_dir()),
        key=lambda path: path.stat().st_mtime,
        reverse=True,
    )


def prune(root: Path, keep: int, dry_run: bool, size: list[int]) -> list[str]:
    removed: list[str] = []
    for path in _dirs_by_mtime(root)[keep:]:
        try:
            total = sum(
                entry.stat().st_size
                for entry in path.rglob("*")
                if entry.is_file()
            )
        except OSError:
            total = 0
        size[0] += total
        removed.append(str(path))
        if not dry_run:
            shutil.rmtree(path, ignore_errors=True)
    return removed


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--failures", default=str(STRESS_ROOT / "failures"))
    parser.add_argument(
        "--runs", default="/tmp/opencode/lmms-stress/runs",
    )
    parser.add_argument("--keep-failures", type=int, default=20)
    parser.add_argument("--keep-runs", type=int, default=40)
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args(argv)

    removed_bytes = [0]
    failures = prune(
        Path(args.failures), args.keep_failures, args.dry_run, removed_bytes,
    )
    runs = prune(Path(args.runs), args.keep_runs, args.dry_run, removed_bytes)

    verb = "would remove" if args.dry_run else "removed"
    print(
        f"{verb} {len(failures)} failure dir(s) and {len(runs)} run dir(s), "
        f"{removed_bytes[0] / (1024 * 1024):.1f} MiB"
    )
    for path in failures:
        print(f"  failure: {path}")
    for path in runs:
        print(f"  run:     {path}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
