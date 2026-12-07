"""Run production M3 scenes, radiometric probes and compiling shader mutations on a desktop GPU."""
import argparse
import hashlib
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


# Each mutant compiles and links. A named, failing RGB comparison must be observed.
MUTATIONS = [
    ("wrong-alpha", "material.frag", "float alpha = roughness * roughness;",
     "float alpha = roughness;", "dielectric specular"),
    ("uncorrelated-smith", "material.frag", "float projectedVisibility = 0.5 * ls / smith;",
     "float projectedVisibility = nl / ((nv + sqrt(a2 + (1.0-a2)*nv*nv)) * "
     "(nl + sqrt(a2 + (1.0-a2)*nl*nl)));", "asymmetric Smith specular"),
    ("metal-diffuse", "material.frag", "(1.0 - metallic) * c / PI", "c / PI", "conductor diffuse"),
    ("wrong-distance", "material.frag", "vec3 incident = uPointRGB[i] / distance2;",
     "vec3 incident = uPointRGB[i] / sqrt(distance2);", "point distance 2"),
    ("clipped-hdr", "material.frag", "outColor = vec4(color, 1.0);",
     "outColor = vec4(clamp(color, 0.0, 1.0), 1.0);", "unclipped HDR peak r=0"),
    ("ao-on-direct", "material.frag", "diffuse + specular + emissive",
     "(diffuse + specular) * ao + emissive", "imported textured normal on"),
    ("missing-encoding", "present.frag", "outColor = vec4(linearToSRGB(mapped), 1.0);",
     "outColor = vec4(mapped, 1.0);", "display HDR 1 EV 0"),
    ("double-encoding", "present.frag", "outColor = vec4(linearToSRGB(mapped), 1.0);",
     "outColor = vec4(linearToSRGB(linearToSRGB(mapped)), 1.0);", "display HDR 1 EV 0"),
]


def read_capture(path):
    magic, size, maximum, pixels = path.read_bytes().split(b"\n", 3)
    w, h = (int(i) for i in size.split())
    if magic != b"P6" or maximum != b"255" or len(pixels) != 3*w*h:
        raise RuntimeError(f"Invalid 8-bit RGB capture: {path}")
    return w, h, pixels


def compare_bottle(on, off, reports, output):
    first, second = map(read_capture, (on, off))
    if first[:2] != second[:2]:
        raise RuntimeError("WaterBottle camera viewport changed")
    def depth(log):
        match = re.search(r"M3 asset foreground pixels=(\d+).*depthHash=(\d+)", log)
        if not match:
            raise RuntimeError("Missing foreground coverage and depth hash")
        return match.groups()
    coverage, depth_hash = depth(reports[0])
    if depth(reports[1]) != (coverage, depth_hash):
        raise RuntimeError("Normal toggle changed scene depth")
    a, b = first[2], second[2]
    changed = 0
    examples = []
    # Sample every fourth pixel in screen order. Ignore small UNORM rounding differences.
    for i in range(0,len(a),12):
        if max(abs(a[i+k]-b[i+k]) for k in range(3)) >= 5:
            changed += 1
            if len(examples) < 3:
                px = i // 3
                examples.append((px % first[0], px // first[0], tuple(a[i:i+3]), tuple(b[i:i+3])))
    if changed <= max(8, int(coverage)//4000):
        raise RuntimeError("WaterBottle normals did not change lit surface RGB")
    report = (f"WaterBottle A/B top-left pixel coordinates, size={first[:2]}, depthHash={depth_hash}, "
              f"foreground={coverage}, changed samples (stride=4, delta>=5)={changed}, "
              f"examples (x,y,on,off)={examples}\n")
    (output / "water-bottle-ab.txt").write_text(report,encoding="utf-8")
    print(report.strip(),flush=True)


def check_window(log):
    previous = -1
    for marker in ("window=830x540 framebuffer=", "window=iconified", "window=restored",
                   "window=960x620 framebuffer=", "exit=window-close"):
        position = log.find(marker, previous+1)
        if position < 0:
            raise RuntimeError(f"Missing ordered window event {marker!r}")
        previous = position
        if "framebuffer=" in marker:
            size = re.match(r"(\d+)x(\d+)",log[position+len(marker):])
            if not size or int(size[1])<=0 or int(size[2])<=0:
                raise RuntimeError(f"Missing actual framebuffer dimensions for {marker}")
            rebuilt = f"HDR {size[1]}x{size[2]} "
            allocation = log.find(rebuilt, position)
            next_event = re.search(r"^window=",log[position+len(marker):],re.MULTILINE)
            end = position+len(marker)+next_event.start() if next_event else len(log)
            if not position < allocation < end:
                raise RuntimeError(f"Missing framebuffer-sized allocation {rebuilt!r} after {marker!r}")


def run_suite(executable, output, temp):
    bundle = temp / "发布 目录"
    bundle.mkdir()
    app = shutil.copy2(executable, bundle)
    assets = bundle / "assets"
    shutil.copytree(executable.parent / "assets", assets)
    process_count = 0

    def run_command(name, command, code, markers):
        nonlocal process_count
        result = subprocess.run(command, cwd=temp, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                encoding="utf-8", errors="replace", timeout=90)
        process_count += 1
        log = output / (name + ".log")
        log.write_text(f"cwd={temp}\nargv={command!r}\n{result.stdout}exit={result.returncode}\n", encoding="utf-8")
        missing = [m for m in markers if m not in result.stdout]
        if result.returncode != code or missing:
            raise RuntimeError(f"{name}: exit={result.returncode}, expected={code}, missing={missing}; see {log}")
        return result.stdout

    def run(name,args,code,markers):
        return run_command(name,[str(app), *args, "--smoke", "--frames", "3"],code,markers)

    bottle = temp / "normal-on.ppm"
    for scene, view in [("pbr","lit"),("pbr","metallic"),("pbr","roughness"),("assets","lit")]:
        name = f"{scene}-{view}"
        markers = ["smoke passed: 3 drawn frames"]
        if scene == "assets":
            markers += ["WaterBottle.glb", "triangles=4510", "M3 asset foreground pixels="]
        else:
            markers += ["M3 numerical assertions="]
            markers += ["M3 gallery foreground pixels="] if view=="lit" else ["M3 gallery factor assertions=25"]
            markers += ["Single sphere 48/75 FOV entry foreground="]
        extra = ["--capture",str(bottle)] if scene=="assets" else []
        log = run(name, ["--scene",scene,"--view",view,*extra], 0, markers)
        if scene == "assets":
            fit = re.search(r"M3 asset foreground pixels=(\d+) peak=([\d.eE+-]+)", log)
            if not fit or int(fit[1]) == 0 or float(fit[2]) <= .05:
                raise RuntimeError(f"WaterBottle has no illuminated surface; see {output}/{name}.log")
            bottle_on_log = log
        counts = re.findall(r"(?:\w+ )?assertions=\d+",log)
        print(f"{name}: PASS ({', '.join(counts)})",flush=True)

    flat = temp / "normal-off.ppm"
    flat_log = run("assets-lit-flat",["--scene","assets","--view","lit","--no-normal-map","--capture",str(flat)],
                   0,["WaterBottle.glb","M3 asset foreground pixels=","smoke passed: 3 drawn frames"])
    compare_bottle(bottle,flat,(bottle_on_log,flat_log),output)

    if sys.platform=="darwin":
        resize_app = shutil.copy2(executable.with_name("renderlab_window_resize"),bundle)
        log = run_command("window-resize", [str(resize_app)], 0,
                          ["macOS HDR resize, miniaturize, restore and close PASS"])
        check_window(log)
        print("window-resize: PASS (two framebuffer-sized reallocations, miniaturize, restore and close)",flush=True)

    for name, filename, before, after, label in MUTATIONS:
        shader = assets / "shaders" / filename
        original = shader.read_text(encoding="utf-8")
        if original.count(before) != 1:
            raise RuntimeError(f"{shader}: missing unique mutation site for {name}")
        shader.write_text(original.replace(before,after),encoding="utf-8")
        try:
            # Base-color gallery bypasses lighting display, so the dedicated pixel
            # fixture identifies the faulty equation before any unrelated scene metric.
            log = run(name, ["--scene","pbr","--view","base"], 1,
                      [label+" measured=", "M3 pixel failure: "+label])
            reached = re.search(r"M3 assertion (\d+) FAIL: "+re.escape(label),log)
            if not reached:
                raise RuntimeError(f"{name}: assertion counter missing")
            print(f"{name}: PASS (assertion {reached[1]} rejected {label!r})",flush=True)
        finally:
            shader.write_text(original,encoding="utf-8")
    print(f"M3 GPU processes passed={process_count} mutants={len(MUTATIONS)}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable",type=Path)
    parser.add_argument("--output",type=Path,required=True)
    args = parser.parse_args()
    exe = args.executable.resolve(strict=True)
    output = args.output.resolve()
    output.mkdir(parents=True,exist_ok=True)
    sha = hashlib.sha256(exe.read_bytes()).hexdigest()
    (output/"executable.txt").write_text(f"{sha}  {exe}\n",encoding="utf-8")
    with tempfile.TemporaryDirectory(prefix="M3 实机 ") as tmp:
        run_suite(exe,output,Path(tmp).resolve())


if __name__ == "__main__":
    main()
