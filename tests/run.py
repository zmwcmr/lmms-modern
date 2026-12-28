"""Run quick, change-focused or full offscreen CTest checks in an existing build."""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]

# Only narrow the selection for familiar, localized changes. Shared engine
# headers, build files and new subsystems fall back to the full suite.
RULES = (
    (r"^(src/gui/|data/themes/|tests/src/gui/)", {"gui", "plugins"}),
    (r"^(plugins/(Clap|Vst|Lv2)|src/core/lv2/|tests/plugins/)", {"plugins", "audio", "project", "gui"}),
    (r"^(src/core/|include/)(DataFile|ProjectVersion|PathUtil)\.", {"project", "plugins"}),
    (r"^(src/core/|include/)(DelayLine|Mixer|ProjectRenderer|RenderManager|SampleDecoder)\.", {"audio", "plugins"}),
    (r"^tests/src/core/(DelayLine|ProjectRenderer|SampleDecoder|MixerSidechain)Test\.", {"audio"}),
    (r"^tests/src/core/(DataFileGuard|ProjectSave|ProjectVersion|RelativePaths)Test\.", {"project"}),
    (r"^tests/src/core/(Vst|Lv2|Clap|Plugin|Hosted|FakePluginHost)", {"plugins"}),
    (r"^tests/(project_cli|stress/wav_check)\.py$", {"audio", "project"}),
)


def changed_paths(base: str) -> set[str]:
    def paths(*args):
        output = subprocess.check_output(["git", *args], cwd=ROOT)
        return set(os.fsdecode(output).split("\0")) - {""}

    return paths("diff", "--name-only", "--no-renames", "-z", base, "--") | paths(
        "ls-files", "--others", "--exclude-standard", "-z"
    )


def affected_labels(changed: set[str]) -> set[str]:
    labels = {"fast", "workflow"}
    for path in sorted(changed):
        if path.endswith(".md") or Path(path).name == "README" or path in {"INSTALL.txt", "doc/lmms.1"}:
            continue
        for pattern, groups in RULES:
            if re.match(pattern, path):
                labels.update(groups)
                break
        else:
            print(f"Full suite for unclassified change: {path}", flush=True)
            return set()
    return labels if changed else set()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("quick", "affected", "regression"))
    parser.add_argument("--build", type=Path, default=Path("build-release"))
    parser.add_argument("--base", default="HEAD", help="Git revision to compare in affected mode")
    parser.add_argument("--list", action="store_true", help="list the selection without running it")
    args = parser.parse_args()
    directory = (ROOT / args.build / "tests").resolve()
    if not (directory / "CTestTestfile.cmake").is_file():
        parser.error(f"No CTest suite in {directory}. Configure with BUILD_TESTING=ON and build first.")

    labels = set()
    if args.mode == "quick":
        labels = {"fast"}
    elif args.mode == "affected":
        labels = affected_labels(changed_paths(args.base))

    cpus = int(subprocess.check_output(["nproc"])) if shutil.which("nproc") else 1
    jobs = max(1, cpus - 6)
    if os.getenv("CTEST_PARALLEL_LEVEL", "").isdigit():
        jobs = min(jobs, max(1, int(os.environ["CTEST_PARALLEL_LEVEL"])))
    command = ["ctest", "--test-dir", str(directory), "-j", str(jobs),
               "--timeout", "300", "--no-tests=error", "--output-on-failure"]
    if labels:
        command += ["-L", "^(" + "|".join(sorted(labels)) + ")$"]
    if args.list:
        command.append("-N")
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen")
    env.pop("DISPLAY", None)
    env.pop("WAYLAND_DISPLAY", None)
    print(shlex.join(command), flush=True)
    result = subprocess.run(command, env=env)
    log = directory / "Testing/Temporary/LastTest.log"
    if not args.list and log.exists():
        for line in log.read_text(errors="replace").splitlines():
            if line.startswith("SKIP "):
                print(line)
    return result.returncode


if __name__ == "__main__":
    raise SystemExit(main())
