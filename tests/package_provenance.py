#!/usr/bin/env python3
"""Run candidate packager failure cases in a disposable checkout and install fixture."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def run(command, **kwargs):
    return subprocess.run(command, check=True, **kwargs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("config")
    parser.add_argument("wrong_exe", type=Path)
    args = parser.parse_args()
    build = args.build.resolve()
    repo = Path(__file__).resolve().parents[1]
    revision = (build/"candidate-configured.txt").read_text().strip()
    with tempfile.TemporaryDirectory(prefix="PBR 来源 cases ") as temp:
        work = Path(temp)
        clone = work/"checkout"
        run(["git", "clone", "--quiet", "--no-hardlinks", str(repo), str(clone)])
        run(["git", "checkout", "--quiet", "--detach", revision], cwd=clone)
        fixture = work/"install fixture"
        fixture.mkdir()
        for name in ("candidate-configured.txt", f"candidate-link-{args.config}.json"):
            shutil.copyfile(build/name, fixture/name)
        # The real compiled target, CRT and install rules supply the initial payload.
        # A second install action simulates a replaced file before manifest creation.
        script = fixture/"cmake_install.cmake"
        install = f'include([[{(build/"cmake_install.cmake").as_posix()}]])\n'
        script.write_text(install, encoding="utf-8")
        archive = work/"result.zip"
        prefix = work/"正式 安装"
        pack = [sys.executable, "-B", str(clone/"tools/package_runtime.py"), "--expect-source", revision,
                "--build", str(fixture), "--config", args.config, "--prefix", str(prefix), "--archive", str(archive)]

        def reject(case, match):
            result = subprocess.run(pack, cwd=work, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                    encoding="utf-8", errors="replace")
            last = result.stdout.splitlines()[-1] if result.stdout else ""
            if result.returncode == 0 or match not in last or archive.exists() or prefix.exists():
                raise AssertionError(f"{case}: expected {match}, code={result.returncode}\n{result.stdout}")
            print(case, last, flush=True)

        shader_name = "assets/shaders/temporal_resolve.frag"
        shader = clone/shader_name
        original = shader.read_bytes()
        shader.write_bytes(original + b"\n// injected after build\n")
        reject("B dirty working shader, no rebuild", "dirty")
        shader.write_bytes(original)
        script.write_text(install + f'file(APPEND "${{CMAKE_INSTALL_PREFIX}}/{shader_name}" "\\n// replaced\\n")\n',
                          encoding="utf-8")
        reject("C changed installed shader", f"Git blob mismatch: {shader_name}")
        exe_name = "pbr_renderlab.exe" if sys.platform == "win32" else "pbr_renderlab"
        installed_exe = '"${CMAKE_INSTALL_PREFIX}/' + exe_name + '"'
        script.write_text(install + f'file(COPY_FILE [[{args.wrong_exe.resolve().as_posix()}]] {installed_exe})\n',
                          encoding="utf-8")
        reject("D binary with different embedded source", "executable reports " + "0"*40)

        script.write_text(install, encoding="utf-8")
        run(pack, cwd=work)
        receipt = json.loads((prefix/"runtime-manifest.json").read_text(encoding="utf-8"))
        if receipt["schema"] != 2 or receipt["source"] != revision:
            raise AssertionError("Restored candidate did not produce a source-bound inventory")
        print("E clean native candidate package passed", flush=True)

        # Rehashing a modified extracted payload into its own manifest must still fail.
        data = original + b"\n// forged inventory\n"
        (prefix/shader_name).write_bytes(data)
        import hashlib
        receipt["files"][shader_name] = {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
        (prefix/"runtime-manifest.json").write_text(json.dumps(receipt), encoding="utf-8")
        verify = [sys.executable, "-B", str(clone/"tools/package_runtime.py"), "--verify", str(prefix),
                  "--build", str(fixture), "--expect-source", revision]
        result = subprocess.run(verify, cwd=work, capture_output=True, text=True)
        if result.returncode == 0 or f"Git blob mismatch: {shader_name}" not in result.stderr:
            raise AssertionError(f"Extracted ZIP corruption was not rejected: {result.stderr}")
        print("C extracted payload with rewritten inventory", result.stderr.strip(), flush=True)


if __name__ == "__main__":
    main()
