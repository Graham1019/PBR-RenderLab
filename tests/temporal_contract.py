"""Independent pinhole and sampling fixtures for temporal rendering (no GL context)."""

import argparse
import json
import math
from fractions import Fraction as F


# Pixel-edge coordinates with the origin at the bottom-left. For a 90-degree
# vertical FOV the pinhole distance to the image plane is height / 2 pixels.
WIDTH, HEIGHT = 800, 600


def pinhole(point):
    x, y, z = point
    return (WIDTH / 2 + HEIGHT / 2 * x / -z, HEIGHT / 2 + HEIGHT / 2 * y / -z)


def ndc_depth(distance, near, far):
    return (far + near - 2 * far * near / distance) / (far - near)


def close(name, actual, expected, tolerance=1e-10):
    if len(actual) != len(expected) or any(
        not math.isfinite(value) or abs(value - ref) > tolerance
        for value, ref in zip(actual, expected)
    ):
        raise AssertionError(f"{name}: observed {actual}, expected {expected} (+/- {tolerance})")


def reject_mutation(name, actual, expected):
    """Require the affected numeric observable to disagree."""
    try:
        close(name, actual, expected)
    except AssertionError as error:
        if not str(error).startswith(name + ":"):
            raise
        return
    raise AssertionError(f"{name}: mutation escaped its numeric check")


def offset(index, base):
    value, denominator = F(0), 1
    while index:
        index, digit = divmod(index, base)
        denominator *= base
        value += F(digit, denominator)
    return value - F(1, 2)


def motion_cases():
    def motion(previous, current):
        return tuple(b - a for a, b in zip(pinhole(previous), pinhole(current)))

    static = (1, 0, -4)
    close("static", motion(static, static), (0, 0))
    # Both axes, same rigid translation at twice the distance.
    for depth, expected in ((4, (15, -7.5)), (8, (7.5, -3.75))):
        close("rigid translation", motion((0, 0, -depth), (.2, -.1, -depth)), expected)
    close("camera moves right", motion((0, 0, -4), (-.2, 0, -4)), (-15, 0))
    close("rigid +90 deg Y around (0,0,-4)", motion((1, 0, -4), (0, 0, -5)), (-75, 0))
    reject_mutation("missing previous Model", motion((.2, -.1, -4), (.2, -.1, -4)), (15, -7.5))
    reject_mutation("velocity sign", motion((.2, -.1, -4), (0, 0, -4)), (15, -7.5))

    # Triangle at current NDC (-.5,-.5), (.5,-.5), (0,.5), depth (2,4,8).
    # A center ray intersects its plane at current view depth 4. Previous view
    # had z shifted back by 1 and x shifted left by .5 in unit-aspect coordinates.
    depth = (2, 4, 8)
    barycentric = (.25, .25, .5)
    reciprocal_sum = sum(weight / d for weight, d in zip(barycentric, depth))
    surface = [weight / d / reciprocal_sum for weight, d in zip(barycentric, depth)]
    previous_x = (-1.5, 1.5, -.5)
    previous_w = (3, 5, 9)
    clip_x = sum(a * x for a, x in zip(surface, previous_x))
    clip_w = sum(a * w for a, w in zip(surface, previous_w))
    close("perspective previous UV", (.5 + .5 * clip_x / clip_w,), (.45,))
    wrong_uv = sum(a * (.5 + .5 * x / w) for a, x, w in zip(surface, previous_x, previous_w))
    reject_mutation("vertex divide followed by smooth interpolation", (wrong_uv,), (.45,))
    return {"rigid_previous_m": [0, 0, -4], "rigid_current_m": [.2, -.1, -4],
            "rigid_velocity_px": [15, -7.5], "perspective_previous_u": .45}


def sampling_cases():
    phases = [(offset(i, 2), offset(i, 3)) for i in range(1, 9)]
    close("Halton 0", phases[0], (0, -1/6))
    close("Halton 1", phases[1], (-.25, 1/6))
    close("Halton 7", phases[7], (-7/16, 7/18))
    pixel = (400.5, 300.5)
    velocity = (3.25, -1.5)
    j_prev, j_cur = phases[:2]
    center = tuple(p + j for p, j in zip(pixel, j_cur))
    sample = tuple(math.floor(p) + .5 for p in center)
    history = tuple(p - v for p, v in zip(pixel, velocity))
    raw_previous = tuple(s - v + old - new
                         for s, v, old, new in zip(sample, velocity, j_prev, j_cur))
    close("current filter center", center, (400.25, 300 + 2/3))
    close("canonical history", history, (397.25, 302))
    close("same sample previous raw depth", raw_previous, (397.5, 301 + 2/3))
    reject_mutation("raw depth sampled in canonical domain", history, raw_previous)
    reject_mutation("jitter added twice to color", tuple(h + p - c for h, p, c
                    in zip(history, j_prev, j_cur)), history)

    # A translated linear radiance ramp has a known canonical value at every phase.
    def ramp(x, y):
        return (x + 2 * y) / 100

    def reconstruct(x, y, jitter):
        x0 = math.floor(x - .5) + .5
        y0 = math.floor(y - .5) + .5
        return sum((1 - abs(x - sx)) * (1 - abs(y - sy)) * ramp(sx - jitter[0], sy - jitter[1])
                   for sx in (x0, x0 + 1) for sy in (y0, y0 + 1))

    for phase in phases:
        center_xy = tuple(p + j for p, j in zip(pixel, phase))
        close("ramp reconstructed at canonical center", (reconstruct(*center_xy, phase),), (ramp(*pixel),))
    reject_mutation("jitter ignored at reconstruction", (reconstruct(*pixel, j_cur),), (ramp(*pixel),))

    # Changing the logical window dimensions leaves physical pixel displacements identical.
    for framebuffer in [(800, 600), (1600, 1200)]:
        clip_w = 5.0
        clip_xy = (.2, -.5)
        raster = [c + 2 * float(j) / size * clip_w for c, j, size in zip(clip_xy, j_cur, framebuffer)]
        measured = [(c1 / clip_w - c0 / clip_w) * size / 2
                    for c0, c1, size in zip(clip_xy, raster, framebuffer)]
        close("physical jitter", measured, j_cur)
    return {"halton_px": [[float(x), float(y)] for x, y in phases], "canonical_px": pixel,
            "velocity_px": velocity, "current_center_px": center, "representative_px": sample,
            "previous_canonical_px": history, "previous_raw_px": raw_previous}


def depth_cases():
    previous, current = (1, 0, -5), (1, 0, -4)
    close("dolly x", (pinhole(current)[0] - pinhole(previous)[0],), (15,))
    # Near/far values move with orbit distance. NDC/hardware Z changes even
    # though the world point has a valid previous depth and projected position.
    previous_z = ndc_depth(5, 2, 10)
    current_z = ndc_depth(4, 1, 9)
    close("varying frustum", (previous_z, current_z), (.5, .6875))
    close("previous depth", (-previous[2],), (5,))
    reject_mutation("compare current instead of previous view depth", (-current[2],), (5,))
    reject_mutation("accept newly exposed far surface", (2,), (5,))
    return {"previous_view_depth_m": 5, "current_view_depth_m": 4,
            "dolly_velocity_px": [15, 0], "exposed_previous_occluder_m": 2}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json", action="store_true", help="print fixed analytic fixture values")
    options = parser.parse_args()
    result = {"framebuffer_px": [WIDTH, HEIGHT], "fov_y_deg": 90, "motion": motion_cases(),
              "sampling": sampling_cases(), "depth": depth_cases()}
    if options.json:
        print(json.dumps(result, indent=2, default=float, allow_nan=False))
    else:
        print("PASS temporal CPU contract: rigid motion, interpolation, sampling phase and previous depth")


if __name__ == "__main__":
    main()
