"""Verify inputs to a native candidate against the designated Git tree and fresh build."""
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess


VENDORED = {
    "assets/licenses/cgltf.txt": "third_party/cgltf/LICENSE",
    "assets/licenses/stb.txt": "third_party/stb/LICENSE",
    "assets/licenses/mikktspace.h": "third_party/mikktspace/mikktspace.h",
    **{"assets/licenses/" + name: "third_party/glad/" + name
       for name in ("LICENSE", "CC0-1.0.txt", "Apache-2.0.txt")},
}


def dependency_trees(build):
    """Digest names and bytes in private FetchContent extractions to detect later edits."""
    result = {}
    for name in ("glfw", "glm", "imgui"):
        tree = build/"_deps"/(name+"-src")
        if not tree.is_dir():
            raise ValueError(f"Missing private pinned archive extraction: {tree}")
        contents = hashlib.sha256()
        for path in sorted(tree.rglob("*"), key=lambda p: p.relative_to(tree).as_posix()):
            if path.is_file():
                contents.update(path.relative_to(tree).as_posix().encode("utf-8") + b"\0")
                contents.update(hashlib.sha256(path.read_bytes()).digest())
        result[name] = contents.hexdigest()
    return result


def clean_revision(repo, revision):
    if not re.fullmatch("[0-9a-f]{40}", revision):
        raise ValueError("expected a full Git revision")
    if subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=repo).decode().strip() != revision:
        raise ValueError(f"Candidate checkout HEAD differs from {revision}")
    changes = subprocess.check_output(["git", "status", "--porcelain", "--untracked-files=normal"], cwd=repo)
    if changes:
        raise ValueError(f"Candidate checkout is dirty: {changes.decode(errors='replace').strip()}")


def architecture(exe, system):
    with exe.open("rb") as stream:
        if system == "Darwin":
            if stream.read(8) == struct.pack("<II", 0xfeedfacf, 0x0100000c):
                return "arm64"
        elif system == "Windows" and stream.read(2) == b"MZ":
            stream.seek(0x3c)
            stream.seek(struct.unpack("<I", stream.read(4))[0])
            if stream.read(6) == b"PE\0\0\x64\x86":
                return "x64"
    raise ValueError(f"Unexpected executable architecture: {exe.name} ({system})")


def candidate_inputs(repo, revision, build, config, system):
    clean_revision(repo, revision)
    if (build/"candidate-configured.txt").read_text().strip() != revision:
        raise ValueError("Configure a fresh build with tools/configure_candidate.py")
    receipt = json.loads((build/f"candidate-link-{config}.json").read_text(encoding="utf-8"))
    if receipt["source"] != revision or receipt["config"] != config:
        raise ValueError("Link receipt does not match the expected revision/configuration")
    tracked = {"RUN_PACKAGE.md": "docs/RUN_PACKAGE.md", **VENDORED}
    if system == "Windows":
        tracked["assets/licenses/MSVC-Runtime.txt"] = "docs/MSVC-Runtime.txt"
    assets = subprocess.check_output(["git", "ls-tree", "-r", "--name-only", "-z", revision, "assets"], cwd=repo)
    for name in assets.decode("utf-8").split("\0"):
        if name:
            tracked[name] = name
    origins = {}
    for dest, git_path in tracked.items():
        blob = subprocess.check_output(["git", "cat-file", "blob", f"{revision}:{git_path}"], cwd=repo)
        # Checkout conversion is allowed for human-readable notices only.
        text = git_path.endswith((".md", ".txt", "/LICENSE"))
        if text:
            blob = blob.replace(b"\r\n", b"\n")
        origins[dest] = {"git_path": git_path, "comparison": "lf" if text else "bytes",
                         "sha256": hashlib.sha256(blob).hexdigest()}
    return {"build": receipt, "tracked": origins}


def check_candidate(root, records, inputs, licenses):
    for dest, origin in inputs["tracked"].items():
        value = records.get(dest, {}).get("sha256")
        if value and origin["comparison"] == "lf":
            value = hashlib.sha256((root/dest).read_bytes().replace(b"\r\n", b"\n")).hexdigest()
        if value != origin["sha256"]:
            raise ValueError(f"Candidate Git blob mismatch: {dest} from {origin['git_path']}")
    built = inputs["build"]
    for dest, expected in built["outputs"].items():
        if records.get(dest, {}).get("sha256") != expected:
            raise ValueError(f"Build output differs from fresh build receipt: {dest}")
    if set(records) != set(inputs["tracked"]) | set(built["outputs"]) | set(licenses):
        raise ValueError("Runtime inventory includes a missing or unclassified file")


if __name__ == "__main__":
    import sys
    build = Path(sys.argv[1])
    recorded = json.loads((build/"candidate-deps.json").read_text(encoding="utf-8"))
    if recorded != dependency_trees(build):
        raise SystemExit("Private FetchContent source differs from the verified archive extraction")
