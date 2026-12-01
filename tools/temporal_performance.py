"""Measure 3 interleaved Release trials. Run the suite inside one external benchmark lock."""
import argparse
import datetime
import json
import platform
import re
import subprocess
import sys
import tempfile
from pathlib import Path

# Reuse M6's independent raw-frame / CSV validators and nearest-rank P95.
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests"))
from run_benchmark_checks import METRICS, STATUS, digest, launch, need, summarize, verify_csv, verify_frames

CASES = (
    ("off", "total"), ("taa", "total"), ("off", "scene"), ("motion", "scene"),
    ("taa", "scene"), ("taa", "resolve"), ("off", "present"), ("taa", "present"),
)
WARMUP = 24
SAMPLES = 96


def thermal_snapshot():
    """Store the OS report outside every timed process. Apple does not expose a GPU load guarantee."""
    if sys.platform != "darwin":
        return None
    result = subprocess.run(["/usr/bin/pmset", "-g", "therm"], capture_output=True, text=True,
                            errors="replace", timeout=10)
    return {"status": result.returncode, "report": (result.stdout + result.stderr).strip()}


def thermal_warning(snapshot):
    if not snapshot or snapshot["status"] != 0:
        return False
    report = snapshot["report"]
    reduced = re.findall(r"CPU_(?:Scheduler|Speed)_Limit\s*=\s*(\d+)", report)
    levels = re.findall(r"(?:Thermal|Performance)_Warning_Level\s*=\s*(\d+)", report, re.I)
    return any(int(value) < 100 for value in reduced) or any(int(value) > 0 for value in levels)


def verify_run(path, preset, scope, source):
    data = json.loads(path.read_text(encoding="utf-8"))
    meta = data["metadata"]
    expected = {"source_sha": source, "build_config": "Release", "preset": preset,
                "framebuffer_width": 800, "framebuffer_height": 600, "warmup_frames": WARMUP,
                "sample_frames": SAMPLES, "vsync_requested": False}
    for key, value in expected.items():
        need(meta[key] == value, f"{path.name}: expected {key}={value}, saw {meta[key]}")
    need(meta.get("scope") == scope or f"scope={scope}" in meta["parameters"].split("; "),
         f"{path.name}: measured scope differs from {scope}")
    for key in ("device", "gl_version", "vendor", "measurement_scope", "parameters", "vsync_observed"):
        need(bool(meta[key]), f"{path.name}: missing {key}")
    verify_frames(data, SAMPLES)
    verify_csv(data, path.with_suffix(".csv"))
    return data


def ms(stats):
    if not stats["valid"]:
        return "—"
    return f"{stats['median']:.4f} / {stats['p95']:.4f}"


def run_suite(executable, output, expect_sha):
    output.mkdir(parents=True, exist_ok=True)
    if any(output.iterdir()):
        output = Path(tempfile.mkdtemp(prefix="trial-set-", dir=output))
    print(f"Temporal performance evidence: {output}", flush=True)
    version = subprocess.run([str(executable), "--version"], check=True, capture_output=True, text=True)
    binary = dict(line.split("=", 1) for line in version.stdout.splitlines() if "=" in line)
    source = binary["source_sha"]
    need(binary["build_config"] == "Release", "formal timing requires a Release executable")
    need(re.fullmatch(r"[a-f0-9]{40}(?:-dirty)?", source), "unrecognized embedded source revision")
    if expect_sha:
        need(source == expect_sha, f"expected source {expect_sha}, found {source}")
    runs, samples, common = [], {}, {}
    for trial, shift in enumerate((0, 3, 6), start=1):
        for mode, scope in CASES[shift:] + CASES[:shift]:
            preset = "temporal-" + mode
            key = f"{mode}/{scope}"
            label = f"trial-{trial}-{mode}-{scope}"
            path = output / (label + ".json")
            log = path.with_suffix(".log")
            argv = ["--benchmark", preset, "--scope", scope, "--warmup", str(WARMUP),
                    "--samples", str(SAMPLES), "--output", str(path)]
            before = thermal_snapshot()
            start = datetime.datetime.now(datetime.timezone.utc).isoformat()
            launch(executable, argv, log)
            after = thermal_snapshot()
            data = verify_run(path, preset, scope, source)
            meta = data["metadata"]
            device = {k: meta[k] for k in ("device", "vendor", "gl_version", "gpu_timer",
                       "elapsed_counter_bits", "timestamp_counter_bits", "gpu_ring_size", "gpu_poll_delay_frames")}
            if not common:
                common = device
            need(common == device, "GPU device or query configuration changed across trials")
            anomaly = ""
            if thermal_warning(before) or thermal_warning(after):
                anomaly = "OS thermal or CPU-limit warning"
            elif before != after:
                anomaly = "OS thermal report changed"
            thermally_affected = bool(anomaly)
            if not data["summary"]["gpu_ms"]["valid"]:
                anomaly = (anomaly + "; " if anomaly else "") + "no valid GPU samples"
            files = [path, path.with_suffix(".csv"), log]
            runs.append({"trial": trial, "mode": mode, "scope": scope, "utc_start": start,
                         "metadata": meta, "summary": data["summary"], "thermal_before": before,
                         "thermal_after": after, "anomaly": anomaly,
                         "files": {f.name: {"bytes": f.stat().st_size, "sha256": digest(f)} for f in files}})
            values = samples.setdefault(key, {m: [] for m in METRICS})
            if not thermally_affected:
                for metric in METRICS:
                    values[metric].extend(frame[metric] for frame in data["frames"])
            effective = data["summary"]["gpu_ms"]["valid"]
            print(f"{label}: {effective}/{SAMPLES} valid GPU samples; {anomaly or 'recorded'}", flush=True)
    aggregate = {case: {m: summarize(rows[m]) for m in METRICS} for case, rows in samples.items()}
    report = {"source_sha": source, "binary_sha256": digest(executable), "os": platform.platform(),
              "arch": platform.machine(), "macos": platform.mac_ver()[0], "device": common, "runs": runs,
              "aggregate": aggregate}
    (output / "summary.json").write_text(json.dumps(report, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    lines = ["# T5 分轮性能记录", "", f"源码 `{source}`，Release，{common['device']}，{common['gl_version']}。",
             "800×600，每轮 24 帧预热、96 帧采样。下表为有效样本的 P50 / P95，单位 ms。",
             "GPU 与 CPU 提交计时各自覆盖所选区间。墙钟记录相邻帧起点间隔。present 是显示映射绘制。",
             "", "| 模式 / 区间 | GPU 有效帧 | GPU | CPU 提交 | 墙钟帧间隔 |",
             "|---|---:|---:|---:|---:|"]
    for mode, scope in CASES:
        key = f"{mode}/{scope}"
        s = aggregate[key]
        lines.append(f"| {key} | {s['gpu_ms']['valid']} | {ms(s['gpu_ms'])} | "
                     f"{ms(s['cpu_submit_ms'])} | {ms(s['wall_interval_ms'])} |")
    lines += ["", "## 每次运行", "", "| 轮次 | 模式 / 区间 | GPU 有效 | GPU | CPU 提交 | 墙钟 | "
              "环满 / pending / 无效 / 不可用 | 观测异常 |", "|---:|---|---:|---:|---:|---:|---|---|"]
    for run in runs:
        s = run["summary"]
        counts = " / ".join(str(run["metadata"][STATUS[k]]) for k in
                            ("ring_full", "pending", "invalid_counter", "unavailable"))
        lines.append(f"| {run['trial']} | {run['mode']}/{run['scope']} | {s['gpu_ms']['valid']} | "
                     f"{ms(s['gpu_ms'])} | {ms(s['cpu_submit_ms'])} | {ms(s['wall_interval_ms'])} | "
                     f"{counts} | {run['anomaly'] or '—'} |")
    (output / "summary.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Measured {len(runs)} processes, {len(runs) * SAMPLES} frames. Summary: {output / 'summary.md'}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--expect-sha", help="check the executable's exact embedded source revision")
    args = parser.parse_args()
    run_suite(args.executable.resolve(strict=True), args.output.resolve(), args.expect_sha)
