#!/usr/bin/env python3
"""重复运行 SDLGUI、GTK 4 和 Qt 6 的离屏滚动基准。"""

import argparse
import json
import os
from pathlib import Path
import platform
import statistics
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
PROGRAMS = ("bench-sdlgui", "bench-gtk4", "bench-qt6")
TIMINGS = ("init_ms", "build_ms", "first_ms", "p50_ms", "p95_ms")
MEMORY_STAGES = ("empty", "built", "first", "scrolled", "cleared")
MEMORY_METRICS = ("rss_kib", "pss_kib", "uss_kib", "pss_anon_kib")


def cpu_name():
    if sys.platform.startswith("linux"):
        cpuinfo = Path("/proc/cpuinfo").read_text(encoding="utf-8")
        for line in cpuinfo.splitlines():
            if line.partition(":")[0].strip() == "model name":
                return line.partition(":")[2].strip()
    return platform.processor() or platform.machine()


def run_trial(program, rows, frames, environment):
    path = ROOT / "build" / program
    if not path.is_file():
        raise RuntimeError(f"{path} is missing. Run make benchmark-build first.")
    result = subprocess.run(
        [str(path), str(rows), str(frames)],
        cwd=ROOT,
        env=environment,
        capture_output=True,
        text=True,
        timeout=180,
    )
    if result.returncode != 0:
        raise RuntimeError(f"{program} failed for {rows} rows:\n{result.stderr.strip()}")
    try:
        record = json.loads(result.stdout.strip().splitlines()[-1])
        if record["rows"] != rows or record["frames"] != frames:
            raise ValueError("sample size does not match the request")
        for metric in TIMINGS:
            if not isinstance(record[metric], (int, float)) or record[metric] < 0:
                raise ValueError(f"invalid metric {metric}")
        memory_values = [record["peak_rss_kib"]]
        for stage in MEMORY_STAGES:
            memory_values.extend(record["memory"][stage][metric] for metric in MEMORY_METRICS)
        if any(value is not None and (type(value) is not int or value < 0) for value in memory_values):
            raise ValueError("invalid memory metric")
    except (IndexError, KeyError, TypeError, ValueError) as error:
        raise RuntimeError(f"{program} produced invalid metrics: {result.stdout!r}") from error
    record["program"] = program
    return record


def trial_groups(records):
    for rows in dict.fromkeys(result["rows"] for result in records):
        for program in PROGRAMS:
            yield rows, [r for r in records if r["rows"] == rows and r["program"] == program]


def median_mib(values):
    available = [value for value in values if value is not None]
    return f"{statistics.median(available) / 1024:.2f}" if available else "—"


def report_memory(records, metric):
    key = f"{metric}_kib"
    print(f"Memory in MiB, median across runs. Stage columns use {metric.upper()}.")
    print(
        f"{'Rows':>6}  {'Toolkit':<13}  {'Empty':>8}  {'Built':>8}  {'First':>8}  {'Scrolled':>8}  "
        f"{'Growth':>8}  {'Cleared':>8}  {'Peak RSS':>8}"
    )
    for rows, group in trial_groups(records):
        empty = [r["memory"]["empty"][key] for r in group]
        scrolled = [r["memory"]["scrolled"][key] for r in group]
        growth = [current - baseline for baseline, current in zip(empty, scrolled)
                  if baseline is not None and current is not None]
        values = [median_mib(r["memory"][stage][key] for r in group) for stage in MEMORY_STAGES]
        values.insert(-1, median_mib(growth))
        values.append(median_mib(r["peak_rss_kib"] for r in group))
        print(f"{rows:6d}  {group[0]['toolkit']:<13}  " + "  ".join(f"{value:>8}" for value in values))
    print("Growth is Scrolled minus Empty within each run.")


def report_timings(records):
    print(
        f"{'Rows':>6}  {'Toolkit':<13}  {'Init ms':>8}  {'Build ms':>8}  {'First ms':>8}  "
        f"{'P50 ms':>8}  {'P95 ms':>8}"
    )
    for rows, group in trial_groups(records):
        values = [statistics.median(result[metric] for result in group) for metric in TIMINGS]
        print(f"{rows:6d}  {group[0]['toolkit']:<13}  " + "  ".join(f"{value:8.3f}" for value in values))


def report(records, repeats, memory_only, memory_metric):
    print(f"{platform.system()} {platform.release()} | {cpu_name()}")
    print(f"{repeats} runs per toolkit and row count, {records[0]['frames']} measured frames per run")
    if memory_metric is None:
        has_pss = all(run["memory"][stage]["pss_kib"] is not None
                      for run in records for stage in MEMORY_STAGES)
        memory_metric = "pss" if has_pss else "rss"
    report_memory(records, memory_metric)
    if not memory_only:
        print()
        report_timings(records)
    print()
    for program in PROGRAMS:
        sample = next(result for result in records if result["program"] == program)
        print(f"{sample['toolkit']} {sample['version']} ({sample['backend']})")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rows", nargs="+", type=int, default=[100, 1000, 5000])
    parser.add_argument("--frames", type=int, default=180)
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--memory", action="store_true", help="仅显示内存表格")
    parser.add_argument("--memory-metric", choices=("pss", "uss", "rss"), help="指定内存表格的指标")
    parser.add_argument("--json", action="store_true", help="输出每次独立运行的结果")
    args = parser.parse_args()
    if any(not 16 <= rows <= 20000 for rows in args.rows):
        parser.error("--rows must be between 16 and 20000")
    if not 10 <= args.frames <= 10000 or args.repeats < 1:
        parser.error("--frames must be between 10 and 10000, and --repeats must be positive")

    environment = os.environ.copy()
    environment.update(
        SDLGUI_THEME_PATH=str(ROOT / "assets"),
        GTK_THEME="Adwaita:light",
        GTK_A11Y="none",
        GDK_SCALE="1",
        GSK_RENDERER="cairo",
        QT_QPA_PLATFORM="offscreen",
        QT_SCALE_FACTOR="1",
        QT_AUTO_SCREEN_SCALE_FACTOR="0",
    )

    records = []
    try:
        for rows in dict.fromkeys(args.rows):
            for repetition in range(args.repeats):
                # 轮换运行顺序，避免同一工具包总是先运行。
                start = repetition % len(PROGRAMS)
                for program in PROGRAMS[start:] + PROGRAMS[:start]:
                    record = run_trial(program, rows, args.frames, environment)
                    record["repeat"] = repetition + 1
                    records.append(record)
    except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
        print(error, file=sys.stderr)
        return 1

    if args.json:
        print(json.dumps({"cpu": cpu_name(), "platform": platform.platform(), "runs": records}, indent=2))
    else:
        report(records, args.repeats, args.memory, args.memory_metric)
    return 0


if __name__ == "__main__":
    sys.exit(main())
