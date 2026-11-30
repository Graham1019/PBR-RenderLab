"""Run the installed application and its pixel/driver failure controls in a desktop GL session."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile


def replace_once(file, original, replacement):
    text = file.read_text(encoding="utf-8")
    if text.count(original) != 1:
        raise ValueError(f"Cannot inject control into {file.name}: expected exactly one {original!r}")
    file.write_text(text.replace(original, replacement), encoding="utf-8")


def run_suite(executable, output, launch_dir):
    bundle = launch_dir / "渲染 程序"
    bundle.mkdir()
    app = Path(shutil.copy2(executable, bundle))
    assets = bundle / "assets"
    shutil.copytree(executable.parent / "assets", assets)
    frames = ["--smoke", "--frames", "5"]
    passed = "smoke passed: 5 drawn frames"

    def run(name, args, expected_exit, markers):
        command = [str(app), *args, *frames]
        result = subprocess.run(command, cwd=launch_dir, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, encoding="utf-8", errors="replace", timeout=45)
        log = output / f"{name}.log"
        log.write_text(f"cwd={launch_dir}\nargv={command!r}\n{result.stdout}exit={result.returncode}\n",
                       encoding="utf-8")
        missing = [marker for marker in markers if marker not in result.stdout]
        if result.returncode != expected_exit or missing:
            raise RuntimeError(f"{name}: exit {result.returncode} (expected {expected_exit}), "
                               f"missing {missing!r}. See {log}")
        print(f"{name:<18} PASS  exit={result.returncode}  {log.name}", flush=True)

    run("triangle", ["--scene", "triangle"], 0,
        ["scene=triangle", f"assets={assets}", "smoke background", "smoke red", "smoke green", "smoke blue", passed])
    run("geometry-default", [], 0,
        ["scene=geometry", f"assets={assets}", "unlit order=near,far", "world normal", "linear far", passed])

    def copy_override(name):
        root = launch_dir / f"{name} 中文 资源"
        shutil.copytree(assets, root)
        return root

    # Malformed GLSL and a separately valid pair with incompatible stage interfaces.
    root = copy_override("compile")
    replace_once(root / "shaders/geometry.frag", "vec3 color = uColor;", "vec3 color = undefined_test_color;")
    run("bad-compile", ["--assets", root.name], 1, ["Shader compiler", "geometry.frag", "Shader compilation failed"])

    root = copy_override("link")
    frag = root / "shaders/geometry.frag"
    replace_once(frag, "in float eyeDepth;", "in vec2 eyeDepth;")
    replace_once(frag, "(eyeDepth - 1.0)", "(eyeDepth.x - 1.0)")
    run("bad-link", ["--assets", root.name], 1,
        ["Program linker", "geometry.vert", "geometry.frag", "Shader link failed"])

    # Equalize every fragment depth. With LESS the far surface (submitted first) wins.
    root = copy_override("constant-depth")
    replace_once(root / "shaders/geometry.frag", "outColor = vec4(color, 1.0);",
                 "outColor = vec4(color, 1.0);\n    gl_FragDepth = 0.5;")
    run("wrong-depth", ["--assets", root.name], 1,
        ["unlit order=far,near", "overlap pixel=", "FAIL", "near surface did not win overlap"])

    # Keep the required uniform live. Every fixture transform takes the direct-model branch.
    root = copy_override("direct-normal")
    replace_once(root / "shaders/geometry.vert", "normalize(uNormalMatrix * normal)",
                 "normalize((uNormalMatrix[0][0] > 1000.0 ? uNormalMatrix : mat3(uModel)) * normal)")
    run("wrong-normal", ["--assets", root.name], 1,
        ["world normal pixel=", "FAIL", "world normal differs from the world-space edge cross product"])

    root = copy_override("valid")
    run("geometry-recheck", ["--scene", "geometry", "--assets", root.name], 0,
        [f"assets={root}", "interpolated world normal", passed])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path, help="pbr_renderlab executable with its adjacent assets")
    parser.add_argument("--output", required=True, type=Path, help="directory for one configuration's logs")
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    digest = hashlib.sha256(executable.read_bytes()).hexdigest()
    (output / "executable.txt").write_text(f"{digest}  {executable}\n", encoding="utf-8")
    with tempfile.TemporaryDirectory(prefix="PBR M1 图形 ") as temp:
        run_suite(executable, output, Path(temp).resolve())


if __name__ == "__main__":
    main()
