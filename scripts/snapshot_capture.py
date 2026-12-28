"""Development-only capture/comparison helpers. Requires Pillow; never writes approved references."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile

from PIL import Image, ImageChops


EXACT = {"max_channel_difference": 0, "max_differing_pixel_share": 0}


def graphics_identity(log, steps):
    """Require positive evidence of the rendering stack and the requested completed frame."""
    identity = {}
    for field in ("vendor", "renderer", "version"):
        values = {s.strip() for s in re.findall(rf"\bGL_{field.upper()}:[ \t]*(.*)$", log, re.MULTILINE)}
        if len(values) != 1 or next(iter(values)).lower() in ("", "(null)", "unknown"):
            raise ValueError(f"missing or conflicting GL_{field.upper()} in capture log")
        identity[field] = values.pop()
    frames = re.findall(r"\bCompleted (\d+) fixed steps; capture alpha: (\S+)", log)
    if frames != [(str(steps), "1")]:
        raise ValueError(f"expected one completed frame at {steps} fixed steps and alpha 1, got {frames}")
    return identity


def binary_identity(player):
    path = Path(player).resolve(strict=True)
    # A player can be unchanged when the shared Engine changes.
    files = {"player": path}
    engine = path.with_name("pixie.dll")
    if engine.is_file():
        files["engine"] = engine
    return {name: hashlib.sha256(file.read_bytes()).hexdigest() for name, file in files.items()}


def scenario_name(value):
    if not re.fullmatch(r"[A-Za-z0-9_-]+", value):
        raise ValueError("scenario and sample names must contain only letters, digits, '_' or '-'")
    return value


def capture(player, project, scenario, output):
    output.mkdir(parents=True, exist_ok=True)
    image = output / "actual.png"
    image.unlink(missing_ok=True)  # Only this invocation's known output, never a reference.
    command = [str(Path(player).resolve()), "--quit-after-steps", str(scenario["steps"]),
               "--seed", str(scenario["seed"]), "--size", scenario["size"],
               "--vsync", "off", "--screenshot", str(image.resolve())]
    if project:
        command += ["--project", str(Path(project).resolve())]
    if "fps" in scenario:
        command += ["--fps", str(scenario["fps"])]
    if "quit_after" in scenario:
        command += ["--quit-after", str(scenario["quit_after"])]
    result = subprocess.run(command, text=True, encoding="utf-8", errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    (output / "capture.log").write_text(result.stdout, encoding="utf-8")
    if result.returncode or not image.is_file():
        raise RuntimeError(f"capture failed ({result.returncode}); see {output / 'capture.log'}")
    graphics = graphics_identity(result.stdout, scenario["steps"])
    with Image.open(image) as pixels:
        expected = tuple(int(x) for x in scenario["size"].split("x"))
        if pixels.size != expected:
            raise RuntimeError(f"capture size {pixels.size} differs from {expected}")
    receipt = {"command": command, **graphics, "binaries": binary_identity(player),
               "steps": scenario["steps"], "seed": scenario["seed"], "size": scenario["size"]}
    (output / "capture.json").write_text(json.dumps(receipt, indent=2), encoding="utf-8")
    return image, receipt


def compare(actual, reference, tolerance, output):
    # Both limits apply: the largest channel delta, and the share of pixels with any delta.
    channel_limit = tolerance["max_channel_difference"]
    share_limit = tolerance["max_differing_pixel_share"]
    if not 0 <= channel_limit <= 255 or not 0 <= share_limit <= 1:
        raise ValueError("invalid per-scenario tolerance")
    with Image.open(actual) as left, Image.open(reference) as right:
        if left.size != right.size:
            result = {"passed": False, "reason": "image dimensions differ"}
            diff = Image.new("RGB", (max(left.width, right.width), max(left.height, right.height)))
            diff.paste(left.convert("RGB"))
            diff.save(output / "diff.png")
        else:
            delta = ImageChops.difference(left.convert("RGBA"), right.convert("RGBA"))
            # A changed pixel counts once, including an alpha-only change.
            red, green, blue, alpha = delta.split()
            peaks = ImageChops.lighter(ImageChops.lighter(red, green), ImageChops.lighter(blue, alpha))
            largest = peaks.getextrema()[1]
            total = left.width * left.height
            differing = (total - peaks.histogram()[0]) / total
            shares = {name: (total - channel.histogram()[0]) / total
                      for name, channel in zip("RGBA", (red, green, blue, alpha))}
            result = {"passed": largest <= channel_limit and differing <= share_limit,
                      "max_channel_difference": largest, "differing_pixel_share": differing,
                      "differing_channel_shares": shares}
            if not result["passed"]:
                visible = Image.merge("RGB", tuple(ImageChops.lighter(band, alpha) for band in (red, green, blue)))
                visible.point(lambda value: min(value * 4, 255)).save(output / "diff.png")
    (output / "comparison.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    return result


def reference_check(result, tolerance, same_renderer, require_reference):
    """Keep the approved whole-pixel comparison separate from cross-renderer diagnostics."""
    if same_renderer:
        return {"mode": "reference", "passed": result["passed"]}
    if require_reference:
        return {"mode": "reference", "passed": False, "reason": "reference renderer required"}
    if "differing_channel_shares" not in result:
        return {"mode": "cross-renderer", "passed": False, "reason": result["reason"]}
    # Distinct channels may round at different locations. Limit each independently,
    # never grant a second quantization level and never discount alpha.
    shares = result["differing_channel_shares"]
    passed = (result["max_channel_difference"] <= min(1, tolerance["max_channel_difference"])
              and shares["A"] == 0
              and max(shares[c] for c in "RGB") <= tolerance["max_differing_pixel_share"])
    return {"mode": "cross-renderer", "passed": passed}


def exact_check(image, receipt, control, other, output, *, previous_build=False):
    for field in ("vendor", "renderer", "version"):
        if receipt[field] != other[field]:
            return {"passed": False, "reason": f"different GL_{field.upper()}"}
    identical = receipt["binaries"] == other["binaries"]
    if previous_build and identical:
        return {"passed": False, "reason": "baseline and candidate binaries are identical"}
    if not previous_build and not identical:
        return {"passed": False, "reason": "binaries changed during repeat"}
    return compare(image, control, EXACT, output)


def validate(args, scenario, reference, run):
    renderer = scenario["renderer"]
    if not isinstance(renderer, str) or not renderer.strip():
        raise ValueError("approved reference must declare a renderer")
    image, receipt = capture(args.player, args.project, scenario, run)
    original = compare(image, reference, scenario["tolerance"], run)
    same = receipt["renderer"] == renderer
    check = reference_check(original, scenario["tolerance"], same, args.require_reference_renderer)
    print(f"Renderer: {receipt['renderer']}, reference: {renderer}")
    print(f"Original whole-pixel comparison: {original}")
    repeat, repeated = capture(args.player, args.project, scenario, run / "repeat")
    checks = {check["mode"]: check,
              "repeat": exact_check(image, receipt, repeat, repeated, repeat.parent)}
    if args.baseline_player:
        previous, baseline = capture(args.baseline_player, args.project, scenario, run / "baseline")
        checks["previous-build"] = exact_check(image, receipt, previous, baseline, previous.parent,
                                                previous_build=True)
    return {"passed": all(item["passed"] for item in checks.values()), "checks": checks,
            "reference_renderer": renderer, "renderer": receipt["renderer"],
            "reference_comparison": original, "tolerance": scenario["tolerance"],
            "baseline_requested": bool(args.baseline_player)}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--player", required=True)
    parser.add_argument("--project")
    parser.add_argument("--manifest", required=True)
    parser.add_argument("--scenario", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--require-reference-renderer", action="store_true",
                        help="Fail on a renderer mismatch even if the pixels agree")
    parser.add_argument("--baseline-player", help="Compare exactly with a different build on this graphics stack")
    args = parser.parse_args()
    manifest = Path(args.manifest).resolve()
    scenario = json.loads(manifest.read_text(encoding="utf-8"))["scenarios"][scenario_name(args.scenario)]
    if scenario.get("approved") is not True:
        raise ValueError("snapshot tests require an explicitly approved reference")
    reference = (manifest.parent / scenario["reference"]).resolve()
    if not reference.is_relative_to(manifest.parent):
        raise ValueError("reference must remain inside the snapshots folder")
    output = Path(args.output).resolve()
    if output == manifest.parent or output.is_relative_to(manifest.parent):
        raise ValueError("test output must remain outside the snapshots folder")
    output.mkdir(parents=True, exist_ok=True)
    run = Path(tempfile.mkdtemp(prefix="run-", dir=output))
    print(f"Snapshot evidence: {run}")
    try:
        result = validate(args, scenario, reference, run)
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        result = {"passed": False, "error": str(error)}
    (run / "validation.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    if "error" in result:
        print(f"Snapshot failed: {result['error']}")
    else:
        for name, check in result["checks"].items():
            verdict = "PASS" if check["passed"] else "FAIL"
            print(f"{verdict} {name} {check.get('reason', '')}".rstrip())
        if not args.baseline_player:
            print("Previous build comparison not requested.")
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
