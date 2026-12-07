#!/usr/bin/env python3
"""Install a native PBR-RenderLab build, archive it, and verify the relocated package."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile


sys.dont_write_bytecode = True
from runtime_provenance import architecture, candidate_inputs, check_candidate, clean_revision


MANIFEST = "runtime-manifest.json"
# Pin original binary downloads. For license source comparisons only, normalize Git
# checkout line endings. The package manifest records the exact delivered bytes.
ASSET_HASHES = {
    "assets/models/WaterBottle/WaterBottle.glb": "b337e526fd6a162013c2984aeec163f5fbb4f717252724dfc3f3458bd51df94b",
    "assets/environments/studio_small_09_1k.hdr": "e7cfda5f4e98e623db12b8bfd0184e048488e4855d9c83e2751fb44a32e80c45",
}
LICENSE_HASHES = {
    "assets/models/WaterBottle/Upstream-README.md": "4ddb88bb6b835ab1b658041f1c5391b5b2128be65725d1ef84b1e434d818eb1c",
    "assets/models/WaterBottle/CC0-1.0.txt": "a43fc2004d1e073f1107a1f6146664d08dae6cea93cb828742a4bec6da828e91",
    "assets/environments/CC0-1.0.txt": "a43fc2004d1e073f1107a1f6146664d08dae6cea93cb828742a4bec6da828e91",
    "assets/licenses/Apache-2.0.txt": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30",
    "assets/licenses/CC0-1.0.txt": "a2010f343487d3f7618affe54f789f5487602331c0a8d03f49e9a7c547cf0499",
    "assets/licenses/GLFW.md": "149704059b5d0bf551637e50042dd4de9c2cae921021f6636298911e3a5f9462",
    "assets/licenses/GLM.txt": "62d2d642c7d054d4fb4c9b42faad617d6c88fcd91e317f8035aa9f277cc159c3",
    "assets/licenses/ImGui.txt": "c80c5789748d955c4a650562baa0d750494e2c7128c2ca66aaebe2e3c4e198bf",
    "assets/licenses/LICENSE": "cbb325cd4ac5bd06717ffa34a322b984f9d285e4c67c8ca1b7380d6ef08c2a77",
    "assets/licenses/cgltf.txt": "f619925f80ef862497aaf8e8155ef218fa6a2190055129523ca3df9119a9ba95",
    "assets/licenses/mikktspace.h": "17fc433894f24c73753d548086cc4d8c5c0379f4a6edfb98b5da243e4f0bc3d0",
    "assets/licenses/stb.txt": "eb36e45c704dd0b59730115523e089b051852625b4db0a6fe76c991900af20e7",
}


def digest(path):
    hasher = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            hasher.update(block)
    return hasher.hexdigest()


def inventory(root):
    records = {}
    for file in sorted(root.rglob("*")):
        if file.is_symlink():
            raise ValueError(f"Unexpected symlink in runtime: {file}")
        relative = file.relative_to(root).as_posix()
        if file.is_file() and relative != MANIFEST:
            records[relative] = {"bytes": file.stat().st_size, "sha256": digest(file)}
    return records


def check_contents(root, system, records):
    for name, wanted in ASSET_HASHES.items():
        if records.get(name, {}).get("sha256") != wanted:
            raise ValueError(f"Missing or incorrect upstream asset: {name}")
    for name, wanted in LICENSE_HASHES.items():
        if hashlib.sha256((root/name).read_bytes().replace(b"\r\n", b"\n")).hexdigest() != wanted:
            raise ValueError(f"License or attribution differs from the pinned text: {name}")
    required = {"RUN_PACKAGE.md", "assets/environments/SOURCE.md",
                "assets/models/diagnostic/diagnostic.glb", "assets/models/diagnostic/varying.gltf",
                "assets/models/diagnostic/seam.gltf", "assets/shaders/material.frag",
                "assets/shaders/ibl_bake.frag", "assets/shaders/shadow_depth.vert",
                "assets/shaders/motion_view.frag", "assets/shaders/temporal_resolve.frag",
                "assets/shaders/temporal_reasons.frag"}
    if system == "Windows":
        required.update({"pbr_renderlab.exe", "msvcp140.dll", "vcruntime140.dll",
                         "vcruntime140_1.dll", "assets/licenses/MSVC-Runtime.txt"})
        if any(name.lower().endswith("d.dll") for name in records):
            raise ValueError("Unexpected debug CRT in Windows distribution")
    else:
        required.add("pbr_renderlab")
    missing = required - records.keys()
    if missing:
        raise ValueError(f"Missing runtime files: {sorted(missing)}")


def binary_stamp(root, system):
    if system != platform.system():
        raise ValueError(f"Executable metadata must be checked on {system}, current host is {platform.system()}")
    exe = root / ("pbr_renderlab.exe" if system == "Windows" else "pbr_renderlab")
    with tempfile.TemporaryDirectory(prefix="pbr metadata cwd ") as cwd:
        result = subprocess.check_output([str(exe), "--version"], cwd=cwd, timeout=30, text=True)
    stamp = re.fullmatch(r"source_sha=([0-9a-f]{40}(?:-dirty)?|unversioned)\nbuild_config=(Debug|Release|RelWithDebInfo|MinSizeRel)\n?", result)
    if not stamp:
        raise ValueError("Installed executable did not identify its compiled source revision and configuration")
    return stamp.group(1), stamp.group(2)


def check_executable(root, system):
    exe = root / ("pbr_renderlab.exe" if system == "Windows" else "pbr_renderlab")
    if system == "Darwin":
        if not os.access(exe, os.X_OK):
            raise ValueError("Installed executable lost its execute bit")
        listing = subprocess.check_output(["otool", "-L", str(exe)], text=True)
        libraries = [line.strip().split(" (compatibility version")[0] for line in listing.splitlines()[1:]]
        if not libraries or any(not lib.startswith(("/System/Library/", "/usr/lib/")) for lib in libraries):
            raise ValueError(f"Unexpected non-system macOS dependency: {libraries}")
    with tempfile.TemporaryDirectory(prefix="pbr independent cwd ") as cwd:
        help_text = subprocess.check_output([str(exe), "--help"], cwd=cwd, timeout=30)
        if any(token not in help_text for token in
               (b"--scene", b"--benchmark", b"temporal", b"--taa", b"--motion-view")):
            raise ValueError("Relocated executable failed its CLI check")


def verify(root, trusted_inputs=None):
    data = json.loads((root/MANIFEST).read_text(encoding="utf-8"))
    records = inventory(root)
    if data.get("schema") not in (1, 2) or data.get("files") != records:
        raise ValueError(f"Package inventory or byte hashes differ from {MANIFEST}")
    if trusted_inputs is not None and (data.get("schema") != 2 or data.get("provenance") != trusted_inputs):
        raise ValueError("Package provenance differs from the independent build and Git records")
    if data["schema"] == 2:
        inputs = data["provenance"]
        check_candidate(root, records, inputs, LICENSE_HASHES)
        exe = root / ("pbr_renderlab.exe" if data["system"] == "Windows" else "pbr_renderlab")
        if (data["source"], data["config"]) != (inputs["build"]["source"], inputs["build"]["config"]):
            raise ValueError("Package identity differs from the build receipt")
        if data["architecture"] != architecture(exe, data["system"]):
            raise ValueError("Package architecture differs from the executable")
    check_contents(root, data["system"], records)
    if binary_stamp(root, data["system"]) != (data["source"], data["config"]):
        raise ValueError("Installed executable's compiled identity disagrees with the package manifest")
    check_executable(root, data["system"])
    expected_dirs = {parent for name in records for parent in Path(name).parents if parent != Path(".")}
    if {p.relative_to(root) for p in root.rglob("*") if p.is_dir()} != expected_dirs:
        raise ValueError("Unexpected empty directories in runtime package")
    total = sum(record["bytes"] for record in records.values())
    print(f"Verified {root}: {len(records)} payload files, {total} bytes, "
          f"{data['system']} {data['config']}, source {data['source']}", flush=True)
    return data


def installed_manifest(config, root, inputs=None):
    # Check every source runtime input against the file installed from it.
    source = Path(__file__).resolve().parents[1]
    if inputs is None:
        assets = source/"assets"
        for original in assets.rglob("*"):
            if not original.is_file() or any(part.startswith(".") for part in original.relative_to(assets).parts):
                continue
            installed = root / original.relative_to(source)
            if not installed.is_file() or digest(installed) != digest(original):
                raise ValueError(f"Installation omitted or changed source resource {original.relative_to(source)}")
        if digest(root/"RUN_PACKAGE.md") != digest(source/"docs"/"RUN_PACKAGE.md"):
            raise ValueError("Installed run instructions differ from the checkout")
    records = inventory(root)
    system = platform.system()
    check_contents(root, system, records)
    source_id, binary_config = binary_stamp(root, system)
    if binary_config != config:
        raise ValueError(f"Requested {config}, installed executable reports {binary_config}")
    data = {"schema": 1, "source": source_id, "system": system, "config": binary_config, "files": records}
    if inputs is not None:
        if source_id != inputs["build"]["source"]:
            raise ValueError(f"Expected source {inputs['build']['source']}, executable reports {source_id}")
        check_candidate(root, records, inputs, LICENSE_HASHES)
        exe = root / ("pbr_renderlab.exe" if system == "Windows" else "pbr_renderlab")
        data.update(schema=2, provenance=inputs, architecture=architecture(exe, system))
    (root/MANIFEST).write_text(json.dumps(data, indent=2, ensure_ascii=False)+"\n", encoding="utf-8")


def make_package(build, config, prefix, archive, expected_source=None):
    if archive.suffix.lower() != ".zip" or prefix == archive or prefix in archive.parents:
        raise ValueError("Place the .zip archive outside the installation directory")
    if platform.system() == "Windows" and config.lower() == "debug":
        raise ValueError("The redistributable Windows package uses the release CRT. Build with --config Release.")
    repo = Path(__file__).resolve().parents[1]
    inputs = candidate_inputs(repo, expected_source, build, config, platform.system()) if expected_source else None
    previous = None
    if prefix.exists() and any(prefix.iterdir()):
        previous = verify(prefix)  # Update only an intact installation produced by this tool.
    prefix.parent.mkdir(parents=True, exist_ok=True)
    archive.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="pbr-package-", dir=prefix.parent) as temp:
        stage = Path(temp)/"install"
        subprocess.run(["cmake", "--install", str(build), "--config", config, "--prefix", str(stage)], check=True)
        installed_manifest(config, stage, inputs)
        data = verify(stage, inputs)
        # Use a fixed ZIP header time and canonical permissions. The same input
        # files on the same zlib build produce identical archive bytes.
        with tempfile.TemporaryDirectory(prefix="pbr-archive-", dir=archive.parent) as archive_temp:
            packed = Path(archive_temp)/"runtime.zip"
            with zipfile.ZipFile(packed, "w", compression=zipfile.ZIP_DEFLATED) as out:
                for name in sorted([MANIFEST, *data["files"]]):
                    header = zipfile.ZipInfo(name, date_time=(1980,1,1,0,0,0))
                    header.create_system = 3
                    executable = name in ("pbr_renderlab", "pbr_renderlab.exe") or name.lower().endswith(".dll")
                    header.external_attr = (0o100755 if executable else 0o100644) << 16
                    header.compress_type = zipfile.ZIP_DEFLATED
                    with (stage/name).open("rb") as src, out.open(header, "w") as dest:
                        shutil.copyfileobj(src, dest)
            relocated = Path(temp)/"复验 moved ZIP"
            relocated.mkdir()
            subprocess.run(["cmake", "-E", "tar", "xf", str(packed)], check=True, cwd=relocated)
            if verify(relocated, inputs) != data:
                raise ValueError("Final ZIP differs from verified installed payload")
            if expected_source:
                clean_revision(repo, expected_source)
            # The archive and directory have already passed independent extraction/CLI checks.
            os.replace(packed, archive)
            old = Path(temp)/"old verified install"
            if previous:
                prefix.rename(old)
            elif prefix.exists():
                prefix.rmdir()  # Known empty directory.
            try:
                stage.rename(prefix)
            except OSError:
                if previous:
                    old.rename(prefix)
                raise
    print(f"Installed {prefix}\nZIP {archive}\nbytes={archive.stat().st_size} sha256={digest(archive)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path)
    parser.add_argument("--config", choices=("Debug","Release","RelWithDebInfo","MinSizeRel"))
    parser.add_argument("--prefix", type=Path)
    parser.add_argument("--archive", type=Path)
    parser.add_argument("--expect-source", help="require this exact full source SHA before publishing the ZIP")
    parser.add_argument("--verify", type=Path, metavar="EXTRACTED_DIRECTORY")
    args = parser.parse_args()
    if args.verify:
        if any((args.config, args.prefix, args.archive)) or bool(args.build) != bool(args.expect_source):
            parser.error("--verify accepts --build and --expect-source together for independent verification")
        root = args.verify.resolve()
        inputs = None
        if args.expect_source:
            _, config = binary_stamp(root, platform.system())
            inputs = candidate_inputs(Path(__file__).resolve().parents[1], args.expect_source, args.build.resolve(),
                                      config, platform.system())
        verify(root, inputs)
        return
    if not all((args.build, args.config, args.prefix, args.archive)):
        parser.error("installation requires --build, --config, --prefix and --archive")
    if args.expect_source and not re.fullmatch(r"[0-9a-f]{40}", args.expect_source):
        parser.error("--expect-source requires a full 40-character commit hash")
    make_package(args.build.resolve(), args.config, args.prefix.resolve(), args.archive.resolve(), args.expect_source)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.SubprocessError, zipfile.BadZipFile) as exc:
        sys.exit(f"Package validation failed: {exc}")
