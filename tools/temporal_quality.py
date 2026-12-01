"""Collect and compare the deterministic temporal-scene quality sequences.

Run from the project GPU lock for capture/all. Analysis only reads saved frames.
Requires NumPy and Pillow for analysis.
"""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

WIDTH, HEIGHT = 320, 200
SAMPLES, SCALE, CUT_INDEX = 32, 4, 24
TIMELINES = ("still", "moving")
MODES = ("off", "taa", "unclipped", "reference")


def save_json(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2, allow_nan=False) + "\n", encoding="utf-8")


def publish_receipt(path, value):
    pending = path.with_suffix(".pending")
    save_json(pending, value)
    pending.replace(path)


def validate_capture(directory, timeline, mode, scale):
    rows = (directory / "frames.ndjson").read_text(encoding="utf-8").splitlines()
    if len(rows) != SAMPLES:
        raise ValueError(f"{directory}: captured {len(rows)} of {SAMPLES} frames")
    w, h = WIDTH*scale, HEIGHT*scale
    taa = mode in ("taa", "unclipped")
    for i, line in enumerate(rows):
        row = json.loads(line)
        expected_time = 0 if timeline == "still" else i/60
        if (row["index"] != i or (row["width"], row["height"]) != (w, h) or
                abs(row["scene_time"] - expected_time) > 1e-9 or row["resolved"] != taa or
                row["aa_mode"] != ("taa" if taa else "off") or (taa and row["clip"] != (mode == "taa"))):
            raise ValueError(f"{directory}: wrong settings for frame {i}")
        images = [("color", "pfm", "PF", "-1.0", 12), ("depth", "pfm", "Pf", "-1.0", 4)]
        if taa:
            images.append(("reason", "pgm", "P5", "255", 1))
        for field, extension, magic, maximum, pixel_bytes in images:
            name = f"frame-{i:06d}-{field}.{extension}"
            header = f"{magic}\n{w} {h}\n{maximum}\n".encode("ascii")
            path = directory / name
            if row[field] != name or path.stat().st_size != len(header) + pixel_bytes*w*h:
                raise ValueError(f"Incomplete or misidentified capture image: {path}")
            with path.open("rb") as stream:
                if stream.read(len(header)) != header:
                    raise ValueError(f"Unexpected capture image format: {path}")


def capture(exe, output):
    output.mkdir(parents=True, exist_ok=True)
    binary_hash = sha256(exe)
    shaders = exe.parent / "assets" / "shaders"
    shader_hashes = {p.name: sha256(p) for p in sorted(shaders.iterdir()) if p.is_file()}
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
            log = output / f"{name}.log"
            identity = {"args": args, "exe_sha256": binary_hash, "shaders_sha256": shader_hashes}
            if receipt.is_file():
                existing = json.loads(receipt.read_text(encoding="utf-8"))
                if any(existing.get(k) != v for k, v in identity.items()):
                    raise ValueError(f"Different capture inputs at {destination}; choose a fresh output directory")
                if existing.get("exit") == 0 and existing.get("complete") is True:
                    try:
                        validate_capture(destination, timeline, mode, size)
                    except (OSError, ValueError, KeyError) as failure:
                        print(f"Retrying incomplete capture: {failure}", flush=True)
                    else:
                        continue
                # Only move files for this command and input identity. Preserve
                # the failed attempt while making room for a fresh renderer directory.
                saved = Path(tempfile.mkdtemp(prefix=f"incomplete-{name}-", dir=output))
                for path in (destination, receipt, log):
                    if path.exists():
                        path.rename(saved / path.name)
            if destination.exists() or log.exists():
                raise ValueError(f"Unidentified previous run at {destination}; choose a fresh output directory")
            print("Capturing", name, flush=True)
            run = {**identity, "exit": None, "complete": False, "log": log.name}
            publish_receipt(receipt, run)
            with log.open("xb") as stream:
                result = subprocess.run(args, stdout=stream, stderr=subprocess.STDOUT, check=False)
            run["exit"] = result.returncode
            publish_receipt(receipt, run)
            if result.returncode:
                raise RuntimeError(f"{name} failed with code {result.returncode}, see {log}")
            validate_capture(destination, timeline, mode, size)
            run["complete"] = True
            publish_receipt(receipt, run)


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
