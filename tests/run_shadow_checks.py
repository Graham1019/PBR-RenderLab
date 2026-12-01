"""Run M5 production shadow scenes and deliberate shader faults in separate GL processes."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

from run_pbr_checks import read_capture


MUTANTS = [
    ("reversed-depth", "p.z - uShadowBias <= storedDepth", "p.z - uShadowBias >= storedDepth", "empty map lit"),
    ("wrong-pcf-weight", "return visible / 9.0;", "return visible / 8.0;", "PCF edge votes"),
    ("point-shadow", "uPointRGB[i] / distance2;", "directionalVisibility() * uPointRGB[i] / distance2;",
     "point light survives shadow"),
    ("missing-far-guard", "any(greaterThan(p, vec3(1.0)))", "any(greaterThan(p.xy, vec2(1.0)))",
     "outside light frustum"),
]


def compare_gallery(captures):
    off, hard, pcf, depth = (read_capture(captures/mode) for mode in ("off.ppm","hard.ppm","pcf.ppm","depth.ppm"))
    if len({image[:2] for image in (off,hard,pcf,depth)}) != 1:
        raise RuntimeError("Camera or depth preview size changed")
    shadowed = softened = 0
    levels = set()
    for i in range(0,len(hard[2]),12):
        a,b,c = (image[2][i:i+3] for image in (off,hard,pcf))
        shadowed += max(a[k]-b[k] for k in range(3)) >= 4
        softened += max(abs(c[k]-b[k]) for k in range(3)) >= 3
        r,g,b = depth[2][i:i+3]
        if max(r,g,b)-min(r,g,b)>1:
            raise RuntimeError("Depth preview contains color")
        levels.add(r)
    if shadowed < 64 or softened < 16 or max(levels) < 254 or len(levels) < 8:
        raise RuntimeError(f"Gallery shadow A/B or depth preview failed: {shadowed=} {softened=} {len(levels)=}")
    return (f"Gallery pixels, stride 4: hard darker than off by >=4: {shadowed}; "
            f"PCF vs hard difference >=3: {softened}; depth preview distinct gray levels: {len(levels)}")


def suite(exe, output, temp):
    bundle = temp/"阴影 程序"
    bundle.mkdir()
    binary=Path(shutil.copy2(exe,bundle))
    shutil.copytree(exe.parent/"assets",bundle/"assets")
    shader=bundle/"assets/shaders/material.frag"
    count=0

    def run(label, args, expected_failure=None, success_marker="M5 shadow assertions="):
        nonlocal count
        command=[str(binary),"--smoke","--frames","2","--shadow",*args]
        result=subprocess.run(command,cwd=temp,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                              encoding="utf-8",errors="replace",timeout=180)
        count+=1
        log=output/(label+".log")
        log.write_text(f"argv={command!r}\n{result.stdout}exit={result.returncode}\n",encoding="utf-8")
        if expected_failure:
            if result.returncode!=1 or "Shadow assertion failed: "+expected_failure not in result.stdout:
                raise RuntimeError(f"{label}: expected pixel rejection {expected_failure!r}; see {log}")
        elif result.returncode or success_marker not in result.stdout or "smoke passed:" not in result.stdout:
            raise RuntimeError(f"{label}: scene or hardware assertion failed; see {log}")
        print(f"{label}: PASS",flush=True)

    for mode in ("off","hard","pcf"):
        run("gallery-"+mode,["--scene","pbr","--view","lit","--shadow-filter",mode,"--shadow-size","512",
                              "--capture",str(temp/(mode+".ppm"))])
    run("gallery-depth",["--scene","pbr","--view","shadow-depth","--shadow-size","512",
                         "--capture",str(temp/"depth.ppm")])
    run("water-bottle",["--scene","assets","--view","lit","--ibl"])
    for pose in ("orbit", "zoom"):
        label = "receiver-" + pose
        run(label, ["--scene", "pbr", "--receiver-pose", pose, "--capture", str(output/(label+".ppm"))],
            success_marker="Receiver camera assertions=")
    evidence=compare_gallery(temp)
    (output/"gallery-comparison.txt").write_text(evidence+"\n",encoding="utf-8")
    print(evidence,flush=True)
    source=shader.read_text(encoding="utf-8")
    for name,old,new,assertion in MUTANTS:
        if source.count(old)!=1:
            raise RuntimeError(f"{name}: ambiguous shader mutation")
        shader.write_text(source.replace(old,new),encoding="utf-8")
        try:
            run(name,["--scene","assets","--view","lit"],assertion)
        finally:
            shader.write_text(source,encoding="utf-8")
    print(f"M5 GPU processes passed={count} mutants={len(MUTANTS)}",flush=True)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable",type=Path)
    parser.add_argument("--output",type=Path,required=True)
    args=parser.parse_args()
    output=args.output.resolve()
    output.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="M5 shadow 测试 ") as temp:
        suite(args.executable.resolve(strict=True),output,Path(temp).resolve())


if __name__=="__main__":
    main()
