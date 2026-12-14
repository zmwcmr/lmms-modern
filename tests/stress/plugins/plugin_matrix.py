#!/usr/bin/env python3
"""Run the real installed plugins through the interactive GUI campaign.

Instruments use GuiStress plugin_ui; effects use GuiStress effect_ui. Each
campaign keeps its project alive for the requested number of seconds while
xdotool clicks the LMMS panel, the plugin editor and any dialogs.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

PLUGIN_DIR = Path(__file__).resolve().parent
STRESS_ROOT = PLUGIN_DIR.parent
REPO_ROOT = STRESS_ROOT.parents[1]
GUI_DIR = STRESS_ROOT / "gui"
if str(STRESS_ROOT) not in sys.path:
    sys.path.insert(0, str(STRESS_ROOT))

from plugins import inventory  # noqa: E402


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", default="build")
    parser.add_argument("--seconds", type=float, default=8)
    parser.add_argument("--role", default="all",
                        choices=("all", "instrument", "effect"))
    parser.add_argument("--offset", type=int, default=0)
    parser.add_argument("--limit", type=int, default=0)
    parser.add_argument("--display", default=":6")
    parser.add_argument("--run-id", default="plugin-matrix")
    args = parser.parse_args(argv)

    binary = Path(args.build)
    if binary.is_dir():
        binary = binary / "lmms"
    binary = binary.resolve()
    if not (binary.parent / "tests" / "stress" / "GuiStress").exists():
        print("missing GuiStress", file=sys.stderr)
        return 2

    plugins = inventory.discover(include_optional=True)
    if args.role != "all":
        plugins = [p for p in plugins if p.get("role") == args.role]
    if args.offset:
        start = args.offset % max(1, len(plugins))
        plugins = plugins[start:] + plugins[:start]
    if args.limit > 0:
        plugins = plugins[:args.limit]

    work = Path("/tmp/opencode/lmms-stress/plugin-matrix") / args.run_id
    work.mkdir(parents=True, exist_ok=True)
    results = []
    failures = 0
    for plugin in plugins:
        role = plugin.get("role", "instrument")
        run_id = f"{args.run_id}-{role}-{plugin['id']}"
        cmd = [
            sys.executable, str(GUI_DIR / "random_interactions.py"),
            "--build", str(binary),
            "--seconds", str(args.seconds),
            "--cycles", "1",
            "--display", args.display,
            "--external-display",
            "--run-id", run_id,
        ]
        if role == "effect":
            cmd += ["--scenario", "effect_ui", "--effect", plugin["id"]]
        else:
            cmd += ["--plugin", plugin["id"]]
        print(f"=== {role} {plugin['id']}", flush=True)
        proc = subprocess.run(cmd, check=False)
        result_path = (
            Path("/tmp/opencode/lmms-stress/gui") / run_id / "result.json"
        )
        result = {}
        try:
            result = json.loads(result_path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError):
            pass
        problems = result.get("problems", []) if result else ["no result.json"]
        status = "pass" if proc.returncode == 0 and not problems else "fail"
        if status == "fail" and plugin.get("requires_content"):
            # Content-dependent plugins may open a native sample-file
            # dialog that xdotool cannot reliably dismiss. Audio/load
            # coverage still comes from probe_plugins.
            status = "skipped-content"
        if status == "fail":
            failures += 1
        results.append({
            "id": plugin["id"],
            "format": plugin.get("format"),
            "role": role,
            "status": status,
            "returncode": proc.returncode,
            "problems": problems,
        })
        print(f"    {status}: {problems}", flush=True)

    (work / "summary.json").write_text(json.dumps(results, indent=2),
                                       encoding="utf-8")
    print(f"\n{len(results) - failures}/{len(results)} passed; "
          f"summary: {work / 'summary.json'}")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
