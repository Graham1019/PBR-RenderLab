"""Exercise production temporal shaders and a compiling mutation in a separate asset tree."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile


def run(exe, assets, directory, output, name, expected_exit, required):
    command = [str(exe), "--assets", str(assets), "--scene", "temporal", "--smoke", "--frames", "3"]
    result = subprocess.run(command, cwd=directory, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="utf-8", errors="replace", timeout=120)
    log = output / (name + ".log")
    log.write_text(f"argv={command!r}\ncwd={directory}\n{result.stdout}\nexit={result.returncode}\n",
                   encoding="utf-8")
    if result.returncode != expected_exit or any(marker not in result.stdout for marker in required):
        raise RuntimeError(f"{name} did not reach the expected check; see {log}")
    print(f"{name}: PASS (exit {result.returncode}, {', '.join(required)})", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    exe = args.executable.resolve(strict=True)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    version = subprocess.run([str(exe), "--version"], check=True, capture_output=True, text=True)
    (output / "build.txt").write_text(version.stdout + "binary_sha256=" +
                                      hashlib.sha256(exe.read_bytes()).hexdigest() + "\n", encoding="utf-8")
    with tempfile.TemporaryDirectory(prefix="Temporal 读回 ") as temp:
        directory = Path(temp).resolve()
        assets = directory / "assets"
        shutil.copytree(exe.parent / "assets", assets)
        run(exe, assets, directory, output, "motion", 0, ["T1 numerical motion assertions=", "T2 numerical resolve assertions=",
                                                               "T3 numerical reprojection assertions=",
                                                               "T4 numerical clip assertions=", "smoke passed:"])
        mutations = [
            ("reversed-velocity", "material.frag",
             "0.5 * (currentNdc.xy - previousNdc.xy)", "0.5 * (previousNdc.xy - currentNdc.xy)",
             "T1 rigid x UV measured=-", "T1 motion assertion: rigid x UV"),
            ("disabled-depth", "temporal_resolve.frag",
             "if (!depthMatches(previousRawUV, motion.z, size)) {",
             "if (!depthMatches(previousRawUV, motion.z, size) && uHistoryWeight < 0.0) {",
             "T3 newly exposed depth rejection measured=0", "T3 motion assertion: newly exposed depth rejection"),
            ("missing-jitter-phase", "temporal_resolve.frag",
             "sampleRawUV - motion.xy + uJitter.zw - uJitter.xy", "sampleRawUV - motion.xy",
             "T3 phased raw depth accepted measured=4", "T3 motion assertion: phased raw depth accepted"),
        ]
        for name, filename, before, after, measured, label in mutations:
            shader = assets / "shaders" / filename
            original = shader.read_text(encoding="utf-8")
            if original.count(before) != 1:
                raise RuntimeError(f"{shader} has no unique mutation site for {name}")
            try:
                shader.write_text(original.replace(before, after), encoding="utf-8")
                run(exe, assets, directory, output, name, 1, [measured, label])
            finally:
                shader.write_text(original, encoding="utf-8")


if __name__ == "__main__":
    main()
