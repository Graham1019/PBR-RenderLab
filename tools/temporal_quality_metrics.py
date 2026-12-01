"""Linear HDR spatial/temporal metrics for the temporal quality preset.

Array coordinates have y=0 at the bottom, matching the OpenGL/PFM convention.
"""

import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

LUMA = np.array([.2126, .7152, .0722], dtype=np.float32)
# Left-to-right, bottom-to-top pixel bounds at the fixed 320x200 front camera.
DIAGONAL = (96, 100, 136, 137)
FENCE = (181, 106, 207, 124)
POLISHED = (141, 70, 170, 94)
SLAB = (139, 97, 185, 133)


def pfm(path, channels, width, height):
    with path.open("rb") as stream:
        expected = b"PF" if channels == 3 else b"Pf"
        if (stream.readline().strip() != expected or
                stream.readline().split() != [str(width).encode(), str(height).encode()] or
                stream.readline().strip() != b"-1.0"):
            raise ValueError(f"Unexpected PFM header: {path}")
        data = np.fromfile(stream, dtype="<f4")
    shape = (height, width, channels) if channels == 3 else (height, width)
    image = data.reshape(shape)
    if not np.isfinite(image).all():
        raise ValueError(f"Non-finite PFM: {path}")
    return image


def roi(bounds, width, height):
    x0, y0, x1, y1 = bounds
    mask = np.zeros((height, width), dtype=bool)
    mask[y0:y1, x0:x1] = True
    return mask


def box(image, height, width, scale):
    return image.reshape(height, scale, width, scale, *image.shape[2:]).mean(axis=(1, 3), dtype=np.float64)


def gradient(img):
    y = img @ LUMA
    # Forward differences. Pad the outside of the viewport by replicating its edge.
    dx = np.diff(y, axis=1, append=y[:, -1:])
    dy = np.diff(y, axis=0, append=y[-1:, :])
    return np.hypot(dx, dy)


def frame_stat(test, ref, mask, old_test=None, old_ref=None):
    n = int(mask.sum())
    if not n:
        return {"pixels": 0}
    e = test[mask] - ref[mask]
    value = {"pixels": n, "rmse": float(np.sqrt(np.mean(e*e))),
             "mae": float(np.abs(e).mean()), "gradient": float(gradient(test)[mask].mean()),
             "ref_gradient": float(gradient(ref)[mask].mean())}
    if old_test is not None:
        value["temporal_delta_error"] = float(np.abs(e - (old_test[mask] - old_ref[mask])).mean())
    return value


def aggregate(rows):
    rows = [r for r in rows if r["pixels"]]
    if not rows:
        return {"samples": 0}
    n = sum(r["pixels"] for r in rows)
    def weighted(key):
        chosen = [r for r in rows if key in r]
        count = sum(r["pixels"] for r in chosen)
        if count:
            return sum(r[key] * r["pixels"] for r in chosen) / count
        return None
    rg = weighted("ref_gradient")
    return {"samples": n, "frames": len(rows), "linear_rgb_mae": weighted("mae"),
            "linear_rgb_rmse": (sum((r["rmse"]**2)*r["pixels"] for r in rows) / n)**.5,
            "luma_gradient_ratio": weighted("gradient") / rg if rg > 0 else None,
            "temporal_delta_rgb_mae": weighted("temporal_delta_error")}


def render_image(data):
    linear = np.maximum(data, 0)
    x = linear / (1 + linear)
    srgb = np.where(x <= .0031308, 12.92*x, 1.055*x**(1/2.4) - .055)
    return Image.fromarray(np.rint(srgb[::-1]*255).clip(0, 255).astype(np.uint8))


def load_records(root, timeline, modes, width, height, scale, samples, cut):
    records = {}
    for mode in modes:
        directory = root / f"{timeline}-{mode}"
        records[mode] = [json.loads(line) for line in (directory / "frames.ndjson").read_text(encoding="utf-8").splitlines()]
        if len(records[mode]) != samples:
            raise ValueError(f"{directory}: expected {samples} captured frames")
        factor = scale if mode == "reference" else 1
        for i, r in enumerate(records[mode]):
            expected_time = 0 if timeline == "still" else i / 60
            resolved = mode in ("taa", "unclipped")
            if (r["index"] != i or (r["width"], r["height"]) != (width*factor, height*factor)
                    or abs(r["scene_time"] - expected_time) > 1e-9 or r["resolved"] != resolved
                    or r["aa_mode"] != ("taa" if resolved else "off") or (resolved and r["clip"] != (mode == "taa"))
                    or (not resolved and r["jitter_uv"] != [0, 0])):
                raise ValueError(f"Frame settings mismatch {directory}, index {i}")
            if resolved:
                if (timeline == "moving" and i == cut) or i == 0:
                    if r["history_age"] != 0 or r["accepted"] != 0:
                        raise ValueError(f"Expected fresh history at {directory}, index {i}")
                elif r["accepted"] <= 0 or r["accepted"] == width*height:
                    raise ValueError(f"Missing mixed history acceptance at {directory}, index {i}")
                with Image.open(directory / r["reason"]) as reason_file:
                    codes = np.asarray(reason_file)
                    labels, counts = np.unique(codes, return_counts=True)
                histogram = {str(k): int(v) for k, v in zip(labels, counts)}
                if (codes.shape != (height, width) or histogram != r["reason_counts"]
                        or histogram.get("0", 0) != r["accepted"] or r["accepted"] + r["rejected"] != width*height):
                    raise ValueError(f"Reason readback mismatch {directory}, index {i}")
    return records


def load_ref(root, timeline, rec, width, height, scale):
    directory = root / f"{timeline}-reference"
    image = pfm(directory / rec["color"], 3, width*scale, height*scale)
    depth = pfm(directory / rec["depth"], 1, width*scale, height*scale)
    # Track the red slab's coverage and true deeper replacement surfaces only in
    # the upper-centre front view. Use independent high-res colour/depth samples.
    x0, y0, x1, y1 = SLAB
    red = np.zeros_like(depth, dtype=bool)
    patch = image[y0*scale:y1*scale, x0*scale:x1*scale]
    red[y0*scale:y1*scale, x0*scale:x1*scale] = (patch[..., 0] > 1.6*patch[..., 1]) & (patch[..., 0] > 0.04)
    return box(image, height, width, scale).astype(np.float32), red, depth


def recovery(test, ref, previous_ref, mask):
    if not np.any(mask):
        return None
    # Project residual colour along the old-surface minus new-surface direction.
    # One means the whole previous reference contrast persists; clamp only negative
    # projections (opposite-colour errors are still counted in ordinary RGB MAE).
    direction = previous_ref[mask] - ref[mask]
    denom = np.sum(direction * direction, axis=1)
    significant = denom >= .02**2
    if not np.any(significant):
        return None
    direction = direction[significant]
    positive = np.maximum(0, np.sum((test[mask] - ref[mask])[significant] * direction, axis=1) / denom[significant])
    return {"pixels": int(positive.size), "positive_fraction": float(positive.mean())}


def make_sheet(root, snapshots, modes):
    w, h = 320, 200
    row_h = 242
    canvas = Image.new("RGB", (len(modes)*w, 44 + row_h*len(snapshots)), (23, 27, 32))
    pen = ImageDraw.Draw(canvas)
    for c, mode in enumerate(modes):
        pen.text((c*w+8, 12), {"off":"No AA","taa":"TAA / RGB clip","unclipped":"TAA / no clip",
                               "reference":"4x4 box reference"}[mode], fill="white")
    for k, (timeline, ix, frames, recs) in enumerate(snapshots):
        y = 44 + row_h*k
        for c, mode in enumerate(modes):
            rec = recs[mode]
            tile = render_image(frames[mode])
            if k:
                # OpenGL [96,68,224,140) occupies Pillow [96,60,224,132).
                tile = tile.crop((96, 60, 224, 132)).resize((256, 144), Image.Resampling.NEAREST)
            canvas.paste(tile, (c*w + (w - tile.width)//2, y + (h - tile.height)//2))
            pen.text((c*w+5, y+h+2), f"{timeline}  f{ix+1}  t={rec['scene_time']:.3f}s"
                     f"  phase={rec['phase']}  age={rec['history_age']}", fill="white")
            pen.text((c*w+5, y+h+18), "Whole viewport, 1:1" if not k else "Crop [96,68,224,140), 2x nearest", fill="#bac6cf")
    canvas.save(root / "contact-sheet.png")


def analyze_sequences(root, width, height, scale, samples, cut, modes, save_json, sha256):
    summary = {
        "resolution": [width, height], "reference": [width*scale, height*scale],
        "samples_per_sequence": samples, "fixed_dt_seconds": 1/60, "one_based_cut": cut+1,
        "region_bounds_xyxy_bottom_left": {"diagonal":DIAGONAL, "fence":FENCE, "polished_sphere":POLISHED, "slab":SLAB},
        "method": {
            "reference":"Unjittered opaque Lit HDR at 4x each axis; 4x4 box per frame at the same simulation time, direct lights only.",
            "metrics":"Pooled linear RGB MAE/RMSE. Luma gradient ratio uses mean spatial forward-difference gradient magnitude on the same pixels. Temporal MAE uses consecutive-frame (test-reference) differences.",
            "windows":"Steady front view uses zero-based frames 8..23. Static diagonal mask has reference luma gradient >0.025. Fence uses its entire ROI. Highlight uses polished-sphere ROI with reference peak channel >1. Cut metrics cover index 24 alone and six subsequent frames.",
            "recovery":"Pre-cut stationary camera. A pixel joins a cohort if >=4/16 subpixels previously red (R>1.6G, R>0.04) become non-red and >0.2m deeper. Observe the same screen pixels through lag 3 while red coverage never increases. Residual projected toward pre-reveal RGB / squared old-to-current contrast (RGB norm >=0.02), negative projections floored at zero. Weighted by valid pixel observations.",
            "limitations":"Finite 4x4 box and front-view fixed ROIs. Linear highlight metrics are sensitive to sample placement; angular rotation changes the visible region at cut. Ghost estimate includes spatial reconstruction error. No subjective preference or FPS inferred."},
        "runs": {}, "metrics": {}}
    frame_rows, snapshots, provenance = [], [], []
    evidence = []
    for timeline in ("still","moving"):
        records = load_records(root,timeline,modes,width,height,scale,samples,cut)
        for mode in modes:
            directory = root / f"{timeline}-{mode}"
            receipt = json.loads((root / f"{timeline}-{mode}-run.json").read_text(encoding="utf-8"))
            summary["runs"][directory.name] = receipt
            for r in records[mode]:
                provenance.append((r["source_sha"], r["build_config"]))
            for file in sorted(directory.iterdir()):
                if file.is_file():
                    evidence.append({"path": str(file.relative_to(root)), "bytes": file.stat().st_size, "sha256": sha256(file)})
        result = {}
        events = []
        old_frames, old_red, old_depth = {}, None, None
        ghost_data = {m: {k: [] for k in range(4)} for m in modes[:-1]}
        series = {m: {} for m in modes[:-1]}
        ref_peak = 0.
        for i in range(samples):
            ref, red, depth = load_ref(root, timeline, records["reference"][i], width, height, scale)
            ref_peak = max(ref_peak, float(ref.max()))
            frames = {"reference": ref}
            for m in modes[:-1]:
                directory = root / f"{timeline}-{m}"
                frames[m] = pfm(directory / records[m][i]["color"], 3, width, height)
            coverage = box(red, height, width, scale)
            masks = {}
            if 8 <= i < cut:
                masks["full"] = np.ones((height,width), dtype=bool)
                masks["diagonal_edge"] = roi(DIAGONAL,width,height) & (gradient(ref) > .025)
                masks["thin_fence"] = roi(FENCE,width,height)
                masks["hdr_highlight"] = roi(POLISHED,width,height) & (ref.max(axis=2) > 1)
            if timeline == "moving" and i == cut:
                masks["cut_first"] = np.ones((height,width),dtype=bool)
            elif timeline == "moving" and cut < i <= cut+6:
                masks["cut_following"] = np.ones((height,width),dtype=bool)

            if timeline == "moving" and 8 <= i < cut:
                revealed = box(old_red & ~red & (depth > old_depth + .20), height,width,scale) >= .25
                events = [(t, start_ref, valid & (coverage <= prev_cov), coverage)
                          for t, start_ref, valid, prev_cov in events if i-t <= 3]
                events.append((i, old_frames["reference"], revealed, coverage))
                masks["reveal_first"] = revealed
                for t, start_ref, valid, _ in events:
                    for m in modes[:-1]:
                        observation = recovery(frames[m], ref, start_ref, valid)
                        if observation:
                            ghost_data[m][i-t].append(observation)

            for m in modes[:-1]:
                values = {}
                for name, mask in masks.items():
                    values[name] = frame_stat(frames[m],ref,mask,old_frames.get(m),old_frames.get("reference"))
                    series[m].setdefault(name, []).append(values[name])
                frame_rows.append({"timeline":timeline,"mode":m,"index":i,"scene_time":records[m][i]["scene_time"],
                                   "accepted":records[m][i]["accepted"],"peak":records[m][i]["peak"],"metrics":values})
            if (timeline == "still" and i == 31) or (timeline == "moving" and i in (15,22,23,24,25)):
                snapshots.append((timeline, i, frames, {m: records[m][i] for m in modes}))
            old_frames, old_depth, old_red = frames, depth, red
        for m in modes[:-1]:
            result[m] = {name: aggregate(rows) for name, rows in series[m].items()}
            if timeline == "moving":
                result[m]["ghost_by_lag"] = []
                for lag, g in ghost_data[m].items():
                    n = sum(r["pixels"] for r in g)
                    residual = sum(r["pixels"]*r["positive_fraction"] for r in g)/n if n else None
                    result[m]["ghost_by_lag"].append({"lag":lag,"samples":n,"positive_fraction":residual})
        result["reference_peak"] = ref_peak
        summary["metrics"][timeline] = result
    if len(set(provenance)) != 1:
        raise ValueError(f"Mixed source/build identities: {set(provenance)}")
    summary["source_sha"], summary["build_config"] = provenance[0]
    save_json(root/"raw-manifest.json", evidence)
    summary["raw_manifest"] = {"files":len(evidence),"bytes":sum(e["bytes"] for e in evidence),
                               "sha256":sha256(root/"raw-manifest.json")}
    with (root/"per-frame.ndjson").open("w",encoding="utf-8") as stream:
        for row in frame_rows:
            stream.write(json.dumps(row,allow_nan=False)+"\n")
    make_sheet(root,snapshots,modes)
    save_json(root/"metrics.json",summary)
