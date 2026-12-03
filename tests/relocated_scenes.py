#!/usr/bin/env python3
"""Exercise the four actual scene entry points from a separately extracted candidate ZIP."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--mesa", type=Path, help="CI-only directory of pinned Mesa x64 WGL libraries")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="PBR 迁移 GPU ") as tmp:
        root = Path(tmp)
        install = root/"候选 ZIP"
        install.mkdir()
        subprocess.run(["cmake", "-E", "tar", "xf", str(args.archive.resolve())], cwd=install, check=True)
        exe = install/("pbr_renderlab.exe" if os.name == "nt" else "pbr_renderlab")
        env = dict(os.environ)
        if args.mesa:
            # The Windows runner has no physical GPU. Its temporary per-app WGL driver
            # goes beside a disposable extracted copy; the delivered archive is untouched.
            for dll in ("opengl32.dll", "libgallium_wgl.dll", "dxil.dll"):
                shutil.copyfile(args.mesa/dll, install/dll)
            (install/"pbr_renderlab.exe.local").touch()
            env["GALLIUM_DRIVER"] = "llvmpipe"
        print(f"extracted={install} working_directory={root}", flush=True)
        for scene, flags in (("temporal", []), ("pbr", ["--ibl", "--shadow", "--taa"]),
                             ("assets", ["--view", "lit", "--taa"]), ("triangle", [])):
            command = [str(exe), "--scene", scene, *flags, "--run-frames", "8"]
            result = subprocess.run(command, cwd=root, env=env, timeout=120, text=True, errors="replace",
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            print(result.stdout, flush=True)
            result.check_returncode()
            if args.mesa and not any("llvmpipe" in line.lower() for line in result.stdout.splitlines()
                                     if line.startswith("GL_RENDERER=")):
                raise ValueError("Relocated scene did not use the designated software OpenGL renderer")
            print(f"PASS scene={scene} frames_requested=8 exit={result.returncode}", flush=True)


if __name__ == "__main__":
    main()
