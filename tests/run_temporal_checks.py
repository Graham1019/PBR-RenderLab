"""Exercise production temporal shaders and a compiling mutation in a separate asset tree."""
import argparse
import hashlib
import re
import sys
from pathlib import Path
import shutil
import subprocess
import tempfile


def run_command(command, directory, output, name, expected_exit, required):
    result = subprocess.run(command, cwd=directory, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="utf-8", errors="replace", timeout=120)
    log = output / (name + ".log")
    log.write_text(f"argv={command!r}\ncwd={directory}\n{result.stdout}\nexit={result.returncode}\n",
                   encoding="utf-8")
    if result.returncode != expected_exit or any(marker not in result.stdout for marker in required):
        raise RuntimeError(f"{name} did not reach the expected check; see {log}")
    print(f"{name}: PASS (exit {result.returncode}, {', '.join(required)})", flush=True)

    return result.stdout


def run(exe, assets, directory, output, name, expected_exit, required):
    return run_command([str(exe), "--assets", str(assets), "--scene", "temporal", "--smoke", "--frames", "3"],
                       directory, output, name, expected_exit, required)


def check_native_trace(trace):
    def between(start, end):
        if start not in trace or end not in trace.partition(start)[2]:
            raise RuntimeError(f"Missing ordered native events {start!r} -> {end!r}")
        return trace.partition(start)[2].partition(end)[0]

    for size in ("392x644", "860x512"):
        section = trace.partition(f"window={size} framebuffer=")[2]
        framebuffer = re.match(r"(\d+)x(\d+)", section)
        if not framebuffer or f"HDR {framebuffer[0]} " not in section.split("\nwindow=", 1)[0]:
            raise RuntimeError(f"Missing temporal allocation at the actual framebuffer size after {size}")
    between("window=iconified", "window=restored")
    between("focus=lost", "probe own-window focus transfer=observed")
    between("probe own-window focus transfer=observed", "focus=gained")

    def wheel_state(start, end):
        match = re.search(r"mouse-capture=([01]) distance-before=([\d.eE+-]+) distance-after=([\d.eE+-]+)",
                          between(start, end))
        if not match:
            raise RuntimeError(f"No renderer wheel observation after {start}")
        return int(match[1]), float(match[2]), float(match[3])

    captured, panel_before, panel_after = wheel_state("probe wheel over panel", "probe wheel over scene")
    outside, scene_before, scene_after = wheel_state("probe wheel over scene", "probe sent Space freeze")
    if captured != 1 or panel_before != panel_after or outside != 0 or scene_after >= scene_before:
        raise RuntimeError(f"Incorrect wheel capture: panel {panel_before}->{panel_after} ({captured}), "
                           f"scene {scene_before}->{scene_after} ({outside})")
    print(f"ImGui captured wheel {panel_before}->{panel_after}; scene wheel {scene_before}->{scene_after}", flush=True)

    def snapshots(text):
        return [(kind, int(age), float(time), int(phase)) for kind, age, time, phase in re.findall(
            r"temporal event=(draw|hold) age=(\d+) time=([\d.eE+-]+) phase=(\d+)", text)]

    frozen = snapshots(between("probe sent Space freeze", "probe sent N step"))
    stepped = snapshots(between("probe sent N step", "probe sent Space resume"))
    resumed = snapshots(between("probe sent Space resume", "probe sent Escape"))
    holds = [state[1:] for state in frozen if state[0] == "hold"]
    if len(holds) < 2 or len(set(holds)) != 1:
        raise RuntimeError("Freeze must hold age, scene time and phase across at least two UI frames")
    draws = [state[1:] for state in stepped if state[0] == "draw"]
    if len(draws) != 1:
        raise RuntimeError(f"Single step drew {len(draws)} scene frames")
    old_age, old_time, old_phase = holds[0]
    age, instant, phase = draws[0]
    if age != old_age+1 or instant <= old_time or phase != (old_phase+1)%8:
        raise RuntimeError(f"Unexpected step {holds[0]} -> {draws[0]}")
    if [state[1:] for state in stepped if state[0] == "hold"][-1:] != [draws[0]]:
        raise RuntimeError("Sample state did not freeze again after single step")
    if len([state for state in resumed if state[0] == "draw" and state[1] > age]) < 2:
        raise RuntimeError("Scene did not resume continuous rendering")
    print(f"Native freeze {holds[0]} -> single step {draws[0]} -> resume PASS", flush=True)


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
                                                               "T4 numerical clip assertions=",
                                                               "T5 temporal target assertions=", "smoke passed:"])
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

        if sys.platform == "darwin":
            trace = run_command([str(exe.with_name("renderlab_window_resize")), "--temporal"],
                                directory, output, "temporal-native", 0,
                                ["scene=temporal", "exit=Escape", "macOS temporal resize focus and Escape PASS"])
            check_native_trace(trace)
            run_command([str(exe.with_name("renderlab_window_temporal_retry"))], directory, output,
                        "allocation-retry", 0, ["macOS temporal allocation retry PASS"])
            for case in ("B01", "B02", "B03", "B04", "B05"):
                name = "budget-cut-" + case
                run_command([str(exe.with_name("renderlab_window_temporal_budget_cut")), case, str(output / name)],
                            directory, output, name, 0, [case + " budget recovery and subsequent accumulation PASS"])
            for view in ("lit", "base", "diffuse"):
                run_command([str(exe.with_name("renderlab_window_temporal_freeze")), view], directory, output,
                            "freeze-" + view, 0, ["macOS freeze pixels " + view + " PASS"])
            run_command([str(exe.with_name("renderlab_window_temporal_edits"))], directory, output,
                        "temporal-edits", 0, ["scene=assets", "macOS temporal panel edits PASS"])
            run_command([str(exe.with_name("renderlab_window_close")), "--temporal"], directory, output,
                        "temporal-system-close", 0,
                        ["scene=temporal", "exit=window-close", "macOS system close smoke PASS"])


if __name__ == "__main__":
    main()
