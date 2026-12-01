"""Check M4 production captures, floating-point probes, and compiling shader controls on desktop GL."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

from run_pbr_checks import read_capture

# The program must reach the expected floating-point assertion with each mutation.
MUTANTS = [
    ("pi", "ibl_bake.frag", "return sum / weights;",
     "return (diffuse ? PI : 1.0) * sum / weights;", "constant E over pi"),
    ("face", "ibl_bake.frag", "vec3(1, -st.y, -st.x)",
     "vec3(1, -st.y, st.x)", "cube face orientation"),
    ("convolution", "ibl_bake.frag", "return sum / weights;",
     "return !diffuse && uRoughness > .99 ? textureLod(uEnvironment,n,0.0).rgb : sum / weights;", "rough GGX convolution"),
    ("lut-channels", "ibl_bake.frag", "vec2(1.0-fc,fc)*weight",
     "vec2(fc,1.0-fc)*weight", "correlated LUT A B"),
    ("reflect-sign", "material.frag", "reflect(-eye, normal)",
     "reflect(eye, normal)", "reflection direction"),
]


def check_surface_change(scene, off, on, output):
    w,h,direct = read_capture(off)
    w2,h2,combined = read_capture(on)
    if (w,h)!=(w2,h2):
        raise RuntimeError(f"{scene}: inconsistent capture dimensions")
    clear = direct[:3]
    changed = 0
    visible = 0
    # Ignore the environment sky. Use only pixels distinguishable from the
    # known flat clear color in the DIRECT capture. Keep the camera fixed.
    for i in range(0,len(direct),12):
        if max(abs(direct[i+k]-clear[k]) for k in range(3)) <= 2:
            continue
        visible += 1
        if max(abs(direct[i+k]-combined[i+k]) for k in range(3)) >= 4:
            changed += 1
    if visible < 128 or changed < max(64,visible//50):
        raise RuntimeError(f"{scene}: insufficient lit surface change ({changed}/{visible})")
    report = f"{scene} direct vs direct+IBL surface samples changed by >=4 codes: {changed}/{visible} (stride 4)\n"
    (output/f"{scene}-ab.txt").write_text(report,encoding="utf-8")
    print(report.strip(),flush=True)


def suite(exe, output, temp):
    bundle = temp/"发布 程序"
    bundle.mkdir()
    app = Path(shutil.copy2(exe,bundle))
    assets = bundle/"assets"
    shutil.copytree(exe.parent/"assets",assets)
    count = 0

    def run(name, args, failure=None):
        nonlocal count
        cmd = [str(app),*args,"--smoke","--frames","2"]
        result = subprocess.run(cmd,cwd=temp,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                                encoding="utf-8",errors="replace",timeout=180)
        text = result.stdout
        (output/f"{name}.log").write_text(f"argv={cmd!r}\n{text}exit={result.returncode}\n",encoding="utf-8")
        count += 1
        if failure:
            if result.returncode!=1 or "IBL assertion failed: "+failure not in text:
                raise RuntimeError(f"{name}: expected pixel rejection {failure!r}; see {output}/{name}.log")
        elif result.returncode or "smoke passed:" not in text or ("--ibl" in args and "M4 IBL assertions=" not in text):
            raise RuntimeError(f"{name}: positive failed; see {output}/{name}.log")
        print(f"{name}: PASS",flush=True)

    for scene in ("pbr","assets"):
        off = temp/f"{scene}-off.ppm"
        on = temp/f"{scene}-on.ppm"
        args = ["--scene",scene,"--view","lit"]
        run(scene+"-direct",[*args,"--capture",str(off)])
        run(scene+"-ibl",[*args,"--ibl","--capture",str(on)])
        check_surface_change(scene,off,on,output)
    for name,filename,old,new,label in MUTANTS:
        shader=assets/"shaders"/filename
        source=shader.read_text(encoding="utf-8")
        if source.count(old)!=1:
            raise RuntimeError(f"{name}: ambiguous shader mutation")
        shader.write_text(source.replace(old,new),encoding="utf-8")
        try:
            run(name,["--scene","assets","--view","lit","--ibl"],label)
        finally:
            shader.write_text(source,encoding="utf-8")
    print(f"M4 GPU processes passed={count} mutants={len(MUTANTS)}",flush=True)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable",type=Path)
    parser.add_argument("--output",type=Path,required=True)
    args=parser.parse_args()
    output=args.output.resolve()
    output.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="M4 IBL 图形 ") as temp:
        suite(args.executable.resolve(strict=True),output,Path(temp).resolve())


if __name__=="__main__":
    main()
