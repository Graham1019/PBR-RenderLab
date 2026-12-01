"""Collect and compare the deterministic temporal-scene quality sequences.

Run from the project GPU lock for capture/all. Analysis only reads saved frames.
Requires NumPy and Pillow for analysis.
"""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess

WIDTH, HEIGHT = 320, 200
SAMPLES, SCALE, CUT_INDEX = 32, 4, 24
TIMELINES = ("still", "moving")
MODES = ("off", "taa", "unclipped", "reference")


def save_json(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2, allow_nan=False) + "\n", encoding="utf-8")


def capture(exe, output):
    output.mkdir(parents=True, exist_ok=True)
    for timeline in TIMELINES:
        for mode in MODES:
            name = f"{timeline}-{mode}"
            destination = output / name
            size = SCALE if mode == "reference" else 1
            args = [str(exe), "--scene", "temporal", "--extent", f"{WIDTH*size}x{HEIGHT*size}",
                    "--sequence", str(destination), "--run-frames", str(SAMPLES),
                    "--aa", "taa" if mode in ("taa", "unclipped") else "off"]
            args += ["--still"] if timeline == "still" else ["--cut-frame", str(CUT_INDEX + 1)]
            if mode == "unclipped":
                args.append("--no-history-clip")
            receipt = output / f"{name}-run.json"
            if receipt.is_file() and destination.is_dir():
                existing = json.loads(receipt.read_text(encoding="utf-8"))
                if existing["args"] == args and existing["exit"] == 0 and existing["exe_sha256"] == sha256(exe):
                    continue
            if destination.exists() or receipt.exists():
                raise ValueError(f"Partial or different run at {destination}; choose a fresh output directory")
            print("Capturing", name, flush=True)
            log = output / f"{name}.log"
            with log.open("xb") as stream:
                result = subprocess.run(args, stdout=stream, stderr=subprocess.STDOUT, check=False)
            save_json(receipt, {"args": args, "exit": result.returncode, "log": log.name,
                                "exe_sha256": sha256(exe)})
            if result.returncode:
                raise RuntimeError(f"{name} failed with code {result.returncode}, see {log}")


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(256*1024), b""):
            digest.update(block)
    return digest.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--step", choices=("all", "capture", "analyze"), default="all")
    args = parser.parse_args()
    output = args.output.resolve()
    if args.step in ("all", "capture"):
        capture(args.exe.resolve(), output)
    if args.step in ("all", "analyze"):
        from temporal_quality_metrics import analyze_sequences
        analyze_sequences(output, WIDTH, HEIGHT, SCALE, SAMPLES, CUT_INDEX, MODES, save_json, sha256)


if __name__ == "__main__":
    main()
