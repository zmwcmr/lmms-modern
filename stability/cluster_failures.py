#!/usr/bin/env python3
"""Cluster stress-test failures by signature for fast triage.

Scans tests/stress/failures/*/*/result.json|meta.json, derives a stable
signature per failure (status + first meaningful diagnostic line) and writes
stability/FAILURE-SUMMARY.md. New signatures since the previous run are marked.
"""

from __future__ import annotations

import hashlib
import json
import re
import time
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FAILURES = ROOT / "tests" / "stress" / "failures"
SUMMARY = ROOT / "stability" / "FAILURE-SUMMARY.md"
STATE = ROOT / "stability" / "failure-signatures.json"

INTERESTING = re.compile(
    r"(ERROR: AddressSanitizer[^\n]*|runtime error:[^\n]*|"
    r"\*\*\* LMMS received [^\n]*|pure virtual method called|"
    r"malloc\(\):[^\n]*|corrupt[^\n]*|QThread: Destroyed[^\n]*)"
)


def signature_from_text(text: str) -> str:
    match = INTERESTING.search(text or "")
    if match:
        line = match.group(1).strip()
        return re.sub(r"0x[0-9a-fA-F]+", "0xADDR", line)[:160]
    return ""


def load_record(case_dir: Path) -> dict | None:
    for name in ("result.json", "meta.json"):
        path = case_dir / name
        if not path.exists():
            continue
        try:
            data = json.loads(path.read_text())
        except Exception:  # noqa: BLE001
            continue
        status = data.get("status")
        if status in ("pass", None):
            continue
        problems = data.get("problems") or []
        text = ""
        for log_name in ("stderr.log", "timeout-backtrace.txt"):
            log = case_dir / log_name
            if log.exists():
                text += log.read_text(errors="replace")[-200000:]
        if not text and isinstance(data.get("stderr"), str):
            text = data["stderr"]
        signature = signature_from_text(text)
        if not signature:
            signature = "; ".join(str(p) for p in problems[:2]) or status
        return {
            "signature": signature[:160],
            "status": status,
            "problems": problems[:4],
            "dir": str(case_dir),
            "mtime": case_dir.stat().st_mtime,
        }
    return None


def main() -> int:
    records = []
    if FAILURES.is_dir():
        for run_dir in FAILURES.iterdir():
            if not run_dir.is_dir():
                continue
            for case_dir in run_dir.iterdir():
                if case_dir.is_dir():
                    record = load_record(case_dir)
                    if record:
                        records.append(record)

    clusters: dict[str, list[dict]] = defaultdict(list)
    for record in records:
        clusters[record["signature"]].append(record)

    previous = {}
    if STATE.exists():
        try:
            previous = json.loads(STATE.read_text()).get("signatures", {})
        except Exception:  # noqa: BLE001
            previous = {}

    lines = [
        "# 失败聚类摘要",
        "",
        f"生成时间：{time.strftime('%Y-%m-%d %H:%M:%S')}；失败用例总数：{len(records)}",
        "",
        "| 次数 | 状态 | 新增 | 签名 | 最近样例 |",
        "|---|---|---|---|---|",
    ]
    new_state = {}
    ordered = sorted(clusters.items(), key=lambda item: -len(item[1]))
    for signature, items in ordered:
        items.sort(key=lambda r: r["mtime"], reverse=True)
        newest = items[0]
        count = len(items)
        digest = hashlib.sha256(signature.encode()).hexdigest()[:12]
        is_new = "**新**" if digest not in previous else ""
        sample = newest["dir"].split("failures/")[-1]
        lines.append(
            f"| {count} | {newest['status']} | {is_new} | {signature} | `{sample}` |"
        )
        new_state[digest] = {"signature": signature, "count": count}

    for signature, items in ordered[:5]:
        lines += ["", f"### {signature}", ""]
        seen = set()
        for item in items:
            run = item["dir"].split("failures/")[-1]
            if run in seen:
                continue
            seen.add(run)
            lines.append(f"- `{run}`: {'; '.join(str(p) for p in item['problems'])}")
            if len(seen) >= 4:
                break

    SUMMARY.write_text("\n".join(lines) + "\n")
    STATE.write_text(
        json.dumps({"generated": time.time(), "signatures": new_state}, indent=2)
        + "\n"
    )
    print(f"clusters: {len(ordered)}; failures: {len(records)}; -> {SUMMARY}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
