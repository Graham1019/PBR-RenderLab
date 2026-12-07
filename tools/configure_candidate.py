#!/usr/bin/env python3
"""Configure an empty, revision-bound native candidate build."""
import argparse
import json
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True

from runtime_provenance import clean_revision, dependency_trees


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preset", choices=("mac-debug", "mac-release", "windows-vs2022"), required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--expect-source", required=True)
    parser.add_argument("--archives", type=Path, help="offline directory with glfw, glm and imgui .tar.gz archives")
    args = parser.parse_args()
    source = Path(__file__).resolve().parents[1]
    clean_revision(source, args.expect_source)
    build = args.build.resolve()
    if build.exists() and any(build.iterdir()):
        parser.error("use an empty build directory for a fresh candidate compilation")
    command = ["cmake", "--preset", args.preset, "-B", str(build),
               f"-DRENDERLAB_CANDIDATE_SOURCE={args.expect_source}"]
    if args.archives:
        command.append(f"-DRENDERLAB_ARCHIVES={args.archives.resolve().as_posix()}")
    subprocess.run(command, cwd=source, check=True)
    (build/"candidate-deps.json").write_text(json.dumps(dependency_trees(build), sort_keys=True), encoding="utf-8")
    (build/"candidate-configured.txt").write_text(args.expect_source+"\n", encoding="ascii")


if __name__ == "__main__":
    main()
