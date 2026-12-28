"""Subprocess runner for LMMS stress cases."""

from __future__ import annotations

import errno
import json
import os
import re
import signal
import shutil
import subprocess
import tempfile
import threading
import time
from dataclasses import dataclass
from pathlib import Path

from generator import REPO_ROOT, Case
from wav_check import check_wav, validate

SANITIZER_MARKERS = (
    "AddressSanitizer",
    "LeakSanitizer",
    "ThreadSanitizer",
    "UndefinedBehaviorSanitizer",
    "MemorySanitizer",
    "runtime error:",
)


def _read_int(path: str) -> int | None:
    try:
        with open(path, "r", encoding="ascii", errors="ignore") as f:
            return int(f.read().strip())
    except (OSError, ValueError):
        return None


def _proc_rss_kb(pid: int) -> int:
    # Sum the RSS of the process and its descendants.
    total = 0
    stack = [pid]
    seen = set()
    while stack:
        p = stack.pop()
        if p in seen:
            continue
        seen.add(p)
        status = f"/proc/{p}/status"
        try:
            with open(status, "r", encoding="ascii", errors="ignore") as f:
                for line in f:
                    if line.startswith("VmRSS:"):
                        total += int(line.split()[1])
                        break
        except OSError:
            pass
        try:
            for tid in os.listdir(f"/proc/{p}/task"):
                children = f"/proc/{p}/task/{tid}/children"
                try:
                    with open(children, "r", encoding="ascii", errors="ignore") as f:
                        for child in f.read().split():
                            stack.append(int(child))
                except OSError:
                    pass
        except OSError:
            pass
    return total


def _proc_counts(pid: int) -> tuple[int, int]:
    fds = 0
    threads = 0
    try:
        fds = len(os.listdir(f"/proc/{pid}/fd"))
    except OSError:
        pass
    try:
        threads = len(os.listdir(f"/proc/{pid}/task"))
    except OSError:
        pass
    return fds, threads


class Sampler(threading.Thread):
    def __init__(self, pid: int, interval: float = 0.2):
        super().__init__(daemon=True)
        self.pid = pid
        self.interval = interval
        self.stop_event = threading.Event()
        self.max_rss = 0
        self.max_fds = 0
        self.max_threads = 0

    def run(self) -> None:
        while not self.stop_event.wait(self.interval):
            rss = _proc_rss_kb(self.pid)
            fds, threads = _proc_counts(self.pid)
            self.max_rss = max(self.max_rss, rss)
            self.max_fds = max(self.max_fds, fds)
            self.max_threads = max(self.max_threads, threads)

    def stop(self) -> None:
        self.stop_event.set()
        self.join(timeout=2)


@dataclass
class RunResult:
    case_id: str
    seed: int
    profile: str
    status: str  # pass / fail / timeout / crash / sanitizer / render_error
    exit_code: int | None
    signal: int | None
    timed_out: bool
    wall_s: float
    max_rss_kb: int
    max_fds: int
    max_threads: int
    wav: dict
    problems: list[str]
    stderr_hits: list[str]
    case_path: str
    wav_path: str
    meta: dict

    def to_json(self) -> dict:
        return {
            "case_id": self.case_id,
            "seed": self.seed,
            "profile": self.profile,
            "status": self.status,
            "exit_code": self.exit_code,
            "signal": self.signal,
            "timed_out": self.timed_out,
            "wall_s": round(self.wall_s, 3),
            "max_rss_kb": self.max_rss_kb,
            "max_fds": self.max_fds,
            "max_threads": self.max_threads,
            "wav": self.wav,
            "problems": self.problems,
            "stderr_hits": self.stderr_hits,
            "case_path": self.case_path,
            "wav_path": self.wav_path,
            "meta": self.meta,
        }


def run_manifest(binary: Path) -> dict:
    """Environment/build facts that help explain a run later."""
    manifest: dict = {
        "binary": str(binary),
        "binary_size": None,
        "binary_mtime": None,
        "loadavg": [round(v, 2) for v in os.getloadavg()],
        "cpu_count": os.cpu_count(),
    }
    try:
        st = binary.stat()
        manifest["binary_size"] = st.st_size
        manifest["binary_mtime"] = int(st.st_mtime)
    except OSError:
        pass
    try:
        manifest["git_commit"] = subprocess.run(
            ["git", "rev-parse", "HEAD"], cwd=str(REPO_ROOT),
            capture_output=True, text=True, timeout=10, check=False,
        ).stdout.strip() or None
        manifest["git_dirty"] = bool(subprocess.run(
            ["git", "status", "--porcelain"], cwd=str(REPO_ROOT),
            capture_output=True, text=True, timeout=10, check=False,
        ).stdout.strip())
    except (OSError, subprocess.SubprocessError):
        pass
    return manifest


def default_env(case_dir: Path) -> dict[str, str]:
    # Optional warm plugin-scan cache: a fresh HOME otherwise makes every case
    # rescan all installed plugins (tens of seconds per case on this host).
    cache_seed = os.environ.get("LMMS_STRESS_CACHE_SEED")
    if cache_seed and Path(cache_seed).is_dir():
        shutil.copytree(cache_seed, case_dir / "cache", dirs_exist_ok=True)
    env = dict(os.environ)
    home = case_dir / "home"
    (home / "lmms").mkdir(parents=True, exist_ok=True)
    env.update(
        {
            "QT_QPA_PLATFORM": "offscreen",
            "HOME": str(home),
            "XDG_CONFIG_HOME": str(case_dir / "config"),
            "XDG_DATA_HOME": str(case_dir / "data"),
            "XDG_CACHE_HOME": str(case_dir / "cache"),
            "VST_PATH": str(Path.home() / ".vst"),
            "VST2_PATH": str(Path.home() / ".vst"),
            "VST3_PATH": str(Path.home() / ".vst3"),
            "LV2_PATH": ":".join(
                [
                    str(Path.home() / ".lv2"),
                    "/usr/lib/lv2",
                    "/usr/local/lib/lv2",
                ]
            ),
            "LADSPA_PATH": ":".join(
                [
                    str(Path.home() / ".ladspa"),
                    "/usr/lib/ladspa",
                    "/usr/lib64/ladspa",
                    "/usr/local/lib/ladspa",
                    "/usr/local/lib64/ladspa",
                ]
            ),
            "ASAN_OPTIONS": "detect_leaks=1:abort_on_error=1",
            "LSAN_OPTIONS": f"suppressions={Path(__file__).resolve().parent / 'lsan.supp'}",
        }
    )
    env.pop("LMMS_ENABLE_BLOCKED_PLUGINS", None)
    return env


def _dump_timeout_backtrace(pid: int, dest: Path) -> None:
    """Attach gdb to a hung render and persist all thread stacks."""
    if not shutil.which("gdb"):
        return
    env = dict(os.environ)
    env["ASAN_OPTIONS"] = "detect_leaks=0"
    try:
        out = subprocess.run(
            [
                "gdb", "-batch", "-nx",
                "-ex", "set pagination off",
                "-ex", "thread apply all bt 14",
                "-p", str(pid),
            ],
            capture_output=True,
            timeout=60,
            env=env,
        )
    except Exception:  # noqa: BLE001
        return
    text = (out.stdout + out.stderr).decode("utf-8", errors="replace")
    if text.strip():
        try:
            dest.write_text(text[-400000:], encoding="utf-8")
        except OSError:
            pass


def _spawn_render(cmd: list[str], env: dict[str, str]) -> subprocess.Popen:
    """Start the renderer, waiting out a concurrent relink.

    Ninja links directly into the target path, so for a moment the binary is
    either missing or not executable and exec fails with EACCES/ETXTBSY.
    Without this retry a background rebuild turns every in-flight case into a
    bogus "wav missing" failure.
    """
    deadline = time.monotonic() + 90.0
    while True:
        try:
            return subprocess.Popen(
                cmd,
                cwd=str(REPO_ROOT),
                env=env,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                start_new_session=True,
            )
        except OSError as exc:
            if exc.errno not in (errno.EACCES, errno.ETXTBSY) or time.monotonic() >= deadline:
                raise
            time.sleep(0.5)


def _run_case_once(
    case: Case,
    *,
    binary: Path,
    work_dir: Path,
    timeout: float,
    keep_wav: bool,
    extra_env: dict[str, str] | None = None,
    attempt: int = 0,
) -> RunResult:
    # Case ids can come from plugin URIs (slashes, colons); keep them out of
    # the directory name.
    prefix = re.sub(r"[^A-Za-z0-9_.-]+", "-", case.case_id)[:96]
    case_dir = Path(tempfile.mkdtemp(prefix=f"{prefix}-a{attempt}-", dir=work_dir))
    case_path = case_dir / "case.mmp"
    wav_path = case_dir / "case.wav"
    case_path.write_bytes(case.xml_bytes)
    env = default_env(case_dir)
    if extra_env:
        env.update(extra_env)

    cmd = [
        str(binary),
        # Development builds look beside the binary even with an isolated HOME.
        "--config",
        str(case_dir / "lmmsrc.xml"),
        "render",
        str(case_path),
        "-o",
        str(wav_path),
        "-f",
        "wav",
        "-s",
        "44100",
    ]
    started = time.monotonic()
    timed_out = False
    exit_code: int | None = None
    stdout = b""
    stderr = b""
    sampler: Sampler | None = None
    proc: subprocess.Popen | None = None
    try:
        proc = _spawn_render(cmd, env)
        sampler = Sampler(proc.pid)
        sampler.start()
        try:
            stdout, stderr = proc.communicate(timeout=timeout)
        except subprocess.TimeoutExpired:
            timed_out = True
            _dump_timeout_backtrace(proc.pid, case_dir / "timeout-backtrace.txt")

            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            stdout, stderr = proc.communicate(timeout=10)
        exit_code = proc.returncode
    except Exception as exc:  # noqa: BLE001
        stderr = (stderr or b"") + f"\nharness error: {exc}\n".encode()
    finally:
        if sampler is not None:
            sampler.stop()
        if proc is not None and proc.poll() is None:
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass

    wall = time.monotonic() - started
    stderr_text = stderr.decode("utf-8", errors="replace")
    stdout_text = stdout.decode("utf-8", errors="replace")
    combined = stdout_text + "\n" + stderr_text
    stderr_hits = [marker for marker in SANITIZER_MARKERS if marker in combined]

    report = check_wav(str(wav_path))
    wav_problems = validate(
        report,
        expect_audio=case.expect_audio and case.strict_audio,
        min_rms=1e-4,
        max_peak=1.0001,
    )
    if not report.error and report.exists and (report.sample_rate, report.channels) != (44100, 2):
        wav_problems.append(f"expected 44100 Hz stereo, got {report.sample_rate} Hz, {report.channels} channels")
    if not case.strict_audio and report.silent and case.expect_audio:
        # Silence in a mutated project is a warning, not a hard failure: the
        # mutation may have moved/removed the audible notes.
        wav_problems = [p for p in wav_problems if "silence" not in p]

    signal_no = -exit_code if exit_code is not None and exit_code < 0 else None
    problems: list[str] = []
    if timed_out:
        problems.append(f"timeout after {timeout}s")
    if signal_no is not None:
        problems.append(f"killed by signal {signal_no}")
    if stderr_hits:
        problems.append("sanitizer/runtime error markers: " + ", ".join(stderr_hits))
    if not timed_out and signal_no is None and exit_code not in (0, None):
        problems.append(f"exit code {exit_code}")
    problems.extend(wav_problems)

    if signal_no is not None:
        status = "crash"
    elif timed_out:
        status = "timeout"
    elif stderr_hits:
        status = "sanitizer"
    elif case.malformed and exit_code not in (0, None):
        # Malformed input is expected to be rejected gracefully.
        status = "pass"
        problems = []
    elif exit_code not in (0, None):
        status = "render_error"
    elif wav_problems:
        status = "fail"
    else:
        status = "pass"

    meta = {
        "case_id": case.case_id,
        "seed": case.seed,
        "profile": case.profile,
        "description": case.description,
        "malformed": case.malformed,
        "notes": case.notes,
        "plugins": case.plugins,
        "effects": case.effects,
        "expect_audio": case.expect_audio,
        "strict_audio": case.strict_audio,
        "cmd": cmd,
        "exit_code": exit_code,
        "timed_out": timed_out,
        "stderr_tail": stderr_text[-8000:],
        "stdout_tail": stdout_text[-4000:],
        "wav_path": str(wav_path),
        "case_path": str(case_path),
        "attempt": attempt,
    }
    (case_dir / "meta.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
    (case_dir / "stdout.log").write_text(stdout_text, encoding="utf-8", errors="replace")
    (case_dir / "stderr.log").write_text(stderr_text, encoding="utf-8", errors="replace")

    result = RunResult(
        case_id=case.case_id,
        seed=case.seed,
        profile=case.profile,
        status=status,
        exit_code=exit_code,
        signal=signal_no,
        timed_out=timed_out,
        wall_s=wall,
        max_rss_kb=sampler.max_rss if sampler else 0,
        max_fds=sampler.max_fds if sampler else 0,
        max_threads=sampler.max_threads if sampler else 0,
        wav=report.to_dict(),
        problems=problems,
        stderr_hits=stderr_hits,
        case_path=str(case_path),
        wav_path=str(wav_path),
        meta=meta,
    )
    if status == "pass" and not keep_wav:
        try:
            wav_path.unlink()
        except OSError:
            pass
    return result


def run_case(
    case: Case,
    *,
    binary: Path,
    work_dir: Path,
    timeout: float,
    keep_wav: bool,
    extra_env: dict[str, str] | None = None,
) -> RunResult:
    """Run one case, retrying a timeout once with a doubled limit.

    Heavy parallel lanes produced spurious timeouts; a real hang still times
    out on the second attempt and is reported with the larger limit.
    """
    result = _run_case_once(
        case, binary=binary, work_dir=work_dir, timeout=timeout,
        keep_wav=keep_wav, extra_env=extra_env, attempt=0,
    )
    if not result.timed_out or timeout <= 0:
        return result
    retry_timeout = timeout * 2
    retry = _run_case_once(
        case, binary=binary, work_dir=work_dir, timeout=retry_timeout,
        keep_wav=keep_wav, extra_env=extra_env, attempt=1,
    )
    retry.meta["timeout_retry"] = {
        "first_timeout_s": timeout,
        "retry_timeout_s": retry_timeout,
        "first_status": result.status,
        "first_case_path": result.case_path,
    }
    if retry.status == "pass":
        retry.meta["note"] = f"passed on retry with {retry_timeout:g}s timeout"
    else:
        retry.meta["note"] = (
            f"still {retry.status} after retry with {retry_timeout:g}s timeout"
        )
    return retry


def collect_failure(result: RunResult, failures_root: Path) -> Path:
    """Copy a failed case into the persistent failures directory."""
    dest = failures_root / result.case_id
    if dest.exists():
        shutil.rmtree(dest)
    dest.mkdir(parents=True)
    for name in ("case.mmp", "case.wav", "meta.json", "stdout.log", "stderr.log",
                 "timeout-backtrace.txt"):
        src = Path(result.case_path).parent / name
        if src.exists():
            shutil.copy2(src, dest / name)
    (dest / "result.json").write_text(
        json.dumps(result.to_json(), indent=2), encoding="utf-8"
    )
    return dest
