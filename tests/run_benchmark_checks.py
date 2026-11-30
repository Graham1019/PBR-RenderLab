"""Run the M6 fixed-scene experiments sequentially and cross-check JSON statistics against raw CSV frames."""
import argparse
import csv
import hashlib
import json
import math
import re
import statistics
import subprocess
import tempfile
from pathlib import Path


PRESETS = ("direct", "ibl", "shadow-hard", "shadow-pcf", "shadow-high")


def need(ok, message):
    if not ok:
        raise ValueError(message)


def finite(value):
    return type(value) in (float, int) and math.isfinite(value) and value >= 0


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def launch(exe, args, output, timeout=180):
    command = [str(exe), *args]
    result = subprocess.run(command, cwd=output.parent, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="utf-8", errors="replace", timeout=timeout)
    output.write_text(f"argv={command!r}\n{result.stdout}exit={result.returncode}\n", encoding="utf-8")
    if result.returncode:
        raise RuntimeError(f"Experiment exited {result.returncode}; see {output}")
    return result.stdout


METRICS = ("cpu_submit_ms", "gpu_ms", "wall_interval_ms")
STATUS = {"pending":"gpu_pending", "ring_full":"gpu_ring_full", "invalid_counter":"gpu_invalid",
          "unavailable":"gpu_unavailable"}
CSV_HEADER = ["record","name","value","valid","mean","median","p95","frame",*METRICS,"gpu_status"]


def summarize(values):
    values = sorted(x for x in values if x is not None)
    if not values:
        return {"valid":0,"mean":None,"median":None,"p95":None}
    return {"valid":len(values), "mean":statistics.fmean(values), "median":statistics.median(values),
            "p95":values[math.ceil(.95*len(values))-1]}


def verify_stats(actual, expected, metric):
    need(actual["valid"]==expected["valid"],f"{metric} effective sample count")
    for key in ("mean","median","p95"):
        value = actual[key]
        if expected[key] is None:
            need(value is None,f"{metric} {key} must be null for no samples")
        else:
            need(finite(value) and math.isclose(value,expected[key],rel_tol=2e-10,abs_tol=1e-11),
                 f"{metric} {key}: {value} differs from raw samples {expected[key]}")


def verify_frames(data, samples):
    meta,frames = data["metadata"],data["frames"]
    need(len(frames)==samples,"raw sample count")
    timer = meta["gpu_timer"]
    need(timer in ("unavailable","GL_TIME_ELAPSED","GL_TIMESTAMP_pair"),"GPU timer type")
    for bits in ("elapsed_counter_bits","timestamp_counter_bits"):
        need(type(meta[bits]) is int and 0<=meta[bits]<=64,f"counter precision {bits}")
    if timer!="unavailable":
        bits = meta["elapsed_counter_bits" if timer=="GL_TIME_ELAPSED" else "timestamp_counter_bits"]
        need(bits>0,"available timer has zero counter bits")
    for i,frame in enumerate(frames):
        need(frame["frame"]==i,"consecutive frame index")
        need(finite(frame["cpu_submit_ms"]),"missing or invalid CPU sample")
        need(finite(frame["wall_interval_ms"]) or (i==0 and frame["wall_interval_ms"] is None),
             "nonfinite or missing frame interval")
        status=frame["gpu_status"]
        need(status in {*STATUS,"valid"},"unrecognized GPU query status")
        need((timer=="unavailable")==(status=="unavailable"),"GPU capability disagrees with frame status")
        if status=="valid":
            need(finite(frame["gpu_ms"]) and frame["gpu_ms"]>0,"invalid GPU timer value")
        else:
            need(frame["gpu_ms"] is None,f"{status} frame cannot supply a GPU time")
    for status,key in STATUS.items():
        need(meta[key]==sum(f["gpu_status"]==status for f in frames),f"wrong {status} count")
    for key in METRICS:
        verify_stats(data["summary"][key],summarize(f[key] for f in frames),key)


def verify_csv(data, path):
    with path.open(encoding="utf-8",newline="") as source:
        reader=csv.DictReader(source)
        need(reader.fieldnames==CSV_HEADER,"CSV column layout")
        rows=list(reader)
    need(all(None not in row and None not in row.values() for row in rows),"CSV truncated or extra field")
    groups={group:[r for r in rows if r["record"]==group] for group in ("metadata","summary","frame")}
    need(len(rows)==sum(map(len,groups.values())),"unrecognized CSV record")
    meta=data["metadata"]
    csv_meta={r["name"]:r["value"] for r in groups["metadata"]}
    need(len(csv_meta)==len(groups["metadata"]) and csv_meta.keys()==meta.keys(),"CSV metadata keys")
    for key,value in meta.items():
        expected=str(value).lower() if isinstance(value,bool) else str(value)
        need(csv_meta[key]==expected,f"CSV metadata {key}")
    summary={r["name"]:r for r in groups["summary"]}
    need(len(groups["summary"])==len(METRICS) and set(summary)==set(METRICS),"CSV summary keys")
    for key,row in summary.items():
        stats={s:float(row[s]) if row[s] else None for s in ("mean","median","p95")}
        stats["valid"]=int(row["valid"])
        verify_stats(stats,data["summary"][key],f"CSV {key}")
    need(len(groups["frame"])==len(data["frames"]),"CSV row count")
    for r,f in zip(groups["frame"],data["frames"]):
        need(int(r["frame"])==f["frame"] and r["gpu_status"]==f["gpu_status"],"CSV frame index or timer status")
        for key in METRICS:
            need((float(r[key]) if r[key] else None)==f[key],f"CSV raw value {key}")


def load_report(path, preset, warmup, samples, expect_sha):
    data=json.loads(path.read_text(encoding="utf-8"))
    m=data["metadata"]
    for key,expected in (("framebuffer_width",800),("framebuffer_height",600),("warmup_frames",warmup),
                         ("sample_frames",samples),("preset",preset)):
        need(m[key]==expected,f"{path.name} metadata {key} expected {expected}, got {m[key]}")
    need(re.fullmatch(r"[0-9a-f]{40}(?:-dirty)?",m["source_sha"]),f"invalid source SHA {m['source_sha']}")
    if expect_sha:
        need(m["source_sha"]==expect_sha,"source SHA differs from requested verification commit")
    for key in ("vendor","device","gl_version","parameters","build_config","measurement_scope","vsync_observed"):
        need(isinstance(m[key],str) and m[key].strip(),f"missing experiment metadata {key}")
    expected_filter = {"shadow-hard":"hard","shadow-pcf":"3x3 PCF","shadow-high":"3x3 PCF"}.get(preset,"off")
    expected_size = 2048 if preset=="shadow-high" else 512
    fields = m["parameters"].split("; ")
    need(f"shadow={expected_filter}" in fields and f"shadow size={expected_size}" in fields,
         "shadow filter or resolution differs from the named preset")
    environment = re.search(r"environment=([^;]+)",m["parameters"])
    need(environment and (environment.group(1)=="off")==(preset=="direct"),"preset environment toggle")
    need(m["vsync_requested"] is False,"experiment must request disabled VSync")
    need(m["gpu_ring_size"]>0 and m["gpu_poll_delay_frames"]>0,"timer pool policy was omitted")
    verify_frames(data,samples)
    verify_csv(data,path.with_suffix(".csv"))
    return data


def format_stats(s):
    if not s["valid"]:
        return "unavailable (0)"
    return f"{s['mean']:.4f} / {s['median']:.4f} / {s['p95']:.4f} ({s['valid']})"


def write_summary(output, runs, metric_samples, memory, quick):
    first=runs[0]["metadata"]
    common_keys=("source_sha","build_config","vendor","device","gl_version","framebuffer_width","framebuffer_height",
                 "vsync_requested","vsync_observed","warmup_frames","sample_frames","measurement_scope")
    common={key:first[key] for key in common_keys}
    for run in runs:
        need(all(run["metadata"][key]==common[key] for key in common_keys),"experiment settings varied between trials")
    presets={}
    md=["# M6 计时记录","",f"实测源码 `{common['source_sha']}`，配置 {common['build_config']}，"
        f"渲染器 {common['device']}，GL {common['gl_version']}。",
        f"实际 framebuffer 为 800 × 600。每次预热 {common['warmup_frames']} 帧，采样 {common['sample_frames']} 帧。"
        f"VSync 请求关闭，驱动观测状态为 {common['vsync_observed']}。"
        f"Elapsed / Timestamp 计数器分别报告 {first['elapsed_counter_bits']} / {first['timestamp_counter_bits']} 位。"
        f"查询环有 {first['gpu_ring_size']} 槽，至少延迟 {first['gpu_poll_delay_frames']} 帧读取。",
        "","各列为均值 / 中位数 / P95（有效样本数），"
        "单位为 ms。合并同一预设的各次原始帧计算统计。P95 为最近秩。","","| 预设 | CPU 提交 | GPU 渲染通道 | 墙钟帧间隔 |",
        "|---|---|---|---|"]
    for preset in PRESETS:
        entries=[run for run in runs if run["metadata"]["preset"]==preset]
        params=entries[0]["metadata"]["parameters"]
        need(all(e["metadata"]["parameters"]==params for e in entries),"preset parameters changed")
        stats={key:summarize(metric_samples[preset][key]) for key in METRICS}
        missing={key:sum(e["metadata"][key] for e in entries) for key in STATUS.values()}
        timers=sorted({e["metadata"]["gpu_timer"] for e in entries})
        presets[preset]={"parameters":params,"runs":len(entries),"summary":stats,"gpu_timer":timers,**missing}
        md.append(f"| {preset} | "+" | ".join(format_stats(stats[k]) for k in METRICS)+" |")
    md.extend(["","CPU 提交与 GPU 渲染区间包含场景的渲染通道。事件、界面、读回和交换缓冲位于测量区间之外。"
               "墙钟帧间隔按相邻帧起点计算。","","| 预设 | GPU 计时方式 | 未提供计时 | 查询占满 | 尚在等待 | 无效计数 |",
               "|---|---|---:|---:|---:|---:|"])
    for name,p in presets.items():
        md.append(f"| {name} | {', '.join(p['gpu_timer'])} | {p['gpu_unavailable']} | {p['gpu_ring_full']} | "
                  f"{p['gpu_pending']} | {p['gpu_invalid']} |")
    md.extend(["","### 各次运行","","| 预设 | 重复 | CPU 提交中位数 ms | GPU 中位数 ms | 墙钟间隔中位数 ms |",
               "|---|---:|---:|---:|---:|"])
    for r in runs:
        display=[r["summary"][k]["median"] for k in METRICS]
        values=" | ".join("unavailable" if v is None else f"{v:.4f}" for v in display)
        md.append(f"| {r['metadata']['preset']} | {r['trial']} | {values} |")
    md.extend(["",f"另行执行的资源切换进程通过 {memory['assertions']} 项断言。",""])
    summary={"kind":"M6 quick verification" if quick else "M6 release benchmark","metadata":common,
             "presets":presets,"runs":runs,"memory_check":memory}
    (output/"summary.json").write_text(json.dumps(summary,ensure_ascii=False,indent=2,allow_nan=False)+"\n",encoding="utf-8")
    (output/"summary.md").write_text("\n".join(md),encoding="utf-8")


def suite(exe, output, quick=False, expect_sha=None):
    warmup,samples,repeats = (4,8,1) if quick else (24,96,3)
    runs=[]
    metric_samples={p:{k:[] for k in METRICS} for p in PRESETS}
    for trial in range(1,repeats+1):
        # Interleave presets between runs. Each process creates a fresh context and warms it independently.
        order=PRESETS[trial-1:]+PRESETS[:trial-1]
        for preset in order:
            label=f"{preset}-{trial}"
            log=output/(label+".log")
            # A stale pair from an earlier run must never satisfy an assertion.
            with tempfile.TemporaryDirectory(prefix="M6 timing ",dir=output) as tmp:
                path=Path(tmp)/(label+".json")
                launch(exe,["--benchmark",preset,"--warmup",str(warmup),"--samples",str(samples),"--output",str(path)],log)
                for ext in (".json",".csv"):
                    src=path.with_suffix(ext)
                    src.replace(output/src.name)
            data=load_report(output/path.name,preset,warmup,samples,expect_sha)
            if not quick:
                need(data["metadata"]["build_config"].lower()=="release","formal benchmark needs a Release executable")
            run={"trial":trial,"metadata":data["metadata"],"summary":data["summary"],
                 "raw":{name:digest(output/name) for name in (label+".json",label+".csv")}}
            runs.append(run)
            for key in METRICS:
                metric_samples[preset][key].extend(f[key] for f in data["frames"])
            print(f"{label}: verified {samples} frames, {data['summary']['gpu_ms']['valid']} valid GPU queries",flush=True)
    memory_log=output/"memory-check.log"
    text=launch(exe,["--memory-check"],memory_log)
    match=re.search(r"^M6 memory assertions=(\d+) PASS\s*$",text,re.MULTILINE)
    need(match and int(match.group(1))>0,f"missing memory switch assertions in {memory_log}")
    memory={"assertions":int(match.group(1)),"evidence":[line for line in text.splitlines() if line.startswith("M6 ")],
            "log_sha256":digest(memory_log)}
    write_summary(output,runs,metric_samples,memory,quick)
    print(f"M6 verified {len(runs)} independent benchmark processes, {samples*len(runs)} frames, "
          f"1 separate GPU memory process with {memory['assertions']} assertions",flush=True)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable",type=Path)
    parser.add_argument("--output",required=True,type=Path)
    parser.add_argument("--quick",action="store_true",help="one short run per preset")
    parser.add_argument("--expect-sha",help="require exact embedded source revision")
    args=parser.parse_args()
    output=args.output.resolve()
    output.mkdir(parents=True,exist_ok=True)
    suite(args.executable.resolve(strict=True),output,args.quick,args.expect_sha)


if __name__=="__main__":
    main()
