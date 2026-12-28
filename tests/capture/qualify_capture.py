"""Exercise development capture and comparison using retained synthetic fixtures, never goldens."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from snapshot_capture import capture, compare, exact_check, graphics_identity, reference_check


def qualify_comparisons(run, record):
    tolerance = {"max_channel_difference": 1, "max_differing_pixel_share": 0.15}
    reference = run / "neutral.png"
    probe = run / "probe.png"
    neutral = Image.new("RGBA", (10, 10), (100, 100, 100, 255))
    neutral.save(reference)

    def measure(image):
        image.save(probe)
        return compare(probe, reference, tolerance, run)

    def portable(result):
        return reference_check(result, tolerance, same_renderer=False, require_reference=False)["passed"]

    # Two disjoint sets of 15 pixels. The approved whole-pixel comparison must still fail.
    rounded = neutral.copy()
    rounded.paste((101, 100, 100, 255), (0, 0, 5, 3))
    rounded.paste((100, 99, 100, 255), (5, 0, 10, 3))
    result = measure(rounded)
    assert result["differing_pixel_share"] == 0.30 and not result["passed"]
    assert result["differing_channel_shares"] == {"R": 0.15, "G": 0.15, "B": 0, "A": 0}
    assert not reference_check(result, tolerance, True, False)["passed"]
    assert portable(result)
    assert not reference_check(measure(neutral), tolerance, False, True)["passed"]
    record({"case": "reference-and-cross-renderer-are-distinct", "passed": True})

    rounded.putpixel((0, 4), (101, 100, 100, 255))
    assert not portable(measure(rounded))
    for pixel in ((102, 100, 100, 255), (100, 100, 100, 254)):
        changed = neutral.copy()
        changed.putpixel((0, 0), pixel)
        assert not portable(measure(changed))
    biased = Image.new("RGBA", neutral.size, (100, 101, 100, 255))
    assert not portable(measure(biased))
    biased.paste((100, 99, 100, 255), (0, 0, 5, 10))
    assert not portable(measure(biased))
    assert not portable(measure(neutral.crop((0, 0, 9, 10))))
    record({"case": "channel-overflow-alpha-bias-and-size-rejected", "passed": True})

    log = "GL_VENDOR: V\nGL_RENDERER: R\nGL_VERSION: 4.5\nCompleted 12 fixed steps; capture alpha: 1\n"
    for invalid in (log.replace("GL_RENDERER: R", ""), log.replace(": R", ": (null)"),
                    log + "GL_VERSION: 4.6\n", log.replace("12 fixed", "11 fixed"), log.replace("alpha: 1", "alpha: 0")):
        try:
            graphics_identity(invalid, 12)
        except ValueError:
            continue
        raise AssertionError("invalid capture accepted")
    record({"case": "missing-or-conflicting-stack-and-wrong-frame-rejected", "passed": True})

    receipt = dict(graphics_identity(log, 12), binaries={"player": "same", "engine": "a"})
    previous = dict(receipt, binaries={"player": "same", "engine": "b"})
    for field in ("vendor", "renderer", "version"):
        other = dict(previous, **{field: "different"})
        assert not exact_check(reference, receipt, reference, other, run, previous_build=True)["passed"]
    assert not exact_check(reference, receipt, reference, receipt, run, previous_build=True)["passed"]
    assert not exact_check(reference, receipt, reference, previous, run)["passed"]
    assert exact_check(reference, receipt, reference, previous, run, previous_build=True)["passed"]
    changed = neutral.copy()
    changed.putpixel((3, 2), (100, 100, 99, 255))
    assert portable(measure(changed))
    assert not exact_check(reference, receipt, probe, receipt, run)["passed"]
    assert not exact_check(reference, receipt, probe, previous, run, previous_build=True)["passed"]
    record({"case": "exact-repeat-and-distinct-previous-build", "passed": True})


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--editor")
    args = parser.parse_args()
    work = Path(args.work).resolve()
    work.mkdir(parents=True, exist_ok=True)
    run = Path(tempfile.mkdtemp(prefix="run-", dir=work))
    records = []

    def record(value):
        records.append(value)
        (run / "results.json").write_text(json.dumps(records, indent=2), encoding="utf-8")

    qualify_comparisons(run, record)
    strict = {"max_channel_difference": 0, "max_differing_pixel_share": 0}
    for sample in ("boids", "flocks", "particles", "sparks"):
        scenario = {"steps": 12, "seed": 42, "size": "320x180"}
        player = Path(args.bin).resolve() / (sample + ".exe")
        first, receipt = capture(player, ROOT / "samples" / sample, scenario, run / (sample + "-a"))
        second, _ = capture(player, ROOT / "samples" / sample, dict(scenario, fps=30, quit_after=.001), run / (sample + "-b"))
        for image in (first, second):
            log = (image.parent / "capture.log").read_text(encoding="utf-8")
            assert "Completed 12 fixed steps; capture alpha: 1" in log
        result = compare(first, second, strict, run / (sample + "-b"))
        assert result["passed"], (sample, result)
        record({"case": sample + "-repeat", "sha256": hashlib.sha256(first.read_bytes()).hexdigest(), **receipt})

    # Remove the authored seed only in this synthetic project to observe the initial seed option.
    project = run / "seed-project"
    (project / "scenes").mkdir(parents=True)
    (project / "boids.pixie").write_bytes((ROOT / "samples/boids/boids.pixie").read_bytes())
    scene = json.loads((ROOT / "samples/boids/scenes/main.scene").read_text(encoding="utf-8"))
    scene.pop("seed")
    (project / "scenes/main.scene").write_text(json.dumps(scene), encoding="utf-8")
    player = Path(args.bin).resolve() / "boids.exe"
    scenario = {"steps": 12, "seed": 42, "size": "320x180"}
    first, _ = capture(player, project, scenario, run / "seed42")
    repeated, _ = capture(player, project, scenario, run / "seed42-repeat")
    other, _ = capture(player, project, dict(scenario, seed=43), run / "seed43")
    other_step, _ = capture(player, project, dict(scenario, steps=13), run / "step13")
    assert first.read_bytes() == repeated.read_bytes()
    assert first.read_bytes() != other.read_bytes()
    assert first.read_bytes() != other_step.read_bytes()
    record({"case": "initial-seed-repeat-and-change", "passed": True,
            "scope": "synthetic scene without authored seed"})

    with Image.open(first) as image:
        changed = image.convert("RGBA")
    red, green, blue, alpha = changed.getpixel((0, 0))
    changed.putpixel((0, 0), ((red + 1) % 256, green, blue, alpha))
    mutation = run / "seed42/mutated.png"
    changed.save(mutation)
    assert not compare(mutation, first, strict, first.parent)["passed"]
    assert (first.parent / "diff.png").is_file()
    assert compare(first, first, strict, first.parent)["passed"]
    record({"case": "pixel-mutation-rejected-clean-restored", "passed": True})

    changed.putpixel((0, 0), (red, green, blue, 254 if alpha == 255 else alpha + 1))
    changed.save(mutation)
    one_pixel = {"max_channel_difference": 1, "max_differing_pixel_share": 1 / (changed.width * changed.height)}
    assert compare(mutation, first, one_pixel, first.parent)["passed"]
    assert not compare(mutation, first, dict(one_pixel, max_differing_pixel_share=0), first.parent)["passed"]
    assert not compare(mutation, first, dict(one_pixel, max_channel_difference=0), first.parent)["passed"]
    record({"case": "alpha-only-change-respects-both-limits", "passed": True})

    if args.editor:
        images = []
        for index in range(2):
            output = run / f"editor-{index}.png"
            result = subprocess.run([str(Path(args.editor).resolve()), "--game", "boids", "--seed", "42",
                                     "--quit-after-steps", "12", "--quit-after", ".001",
                                     "--screenshot", str(output), "--recent", "off"],
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                    text=True, encoding="utf-8", errors="replace", timeout=60)
            (run / f"editor-{index}.log").write_text(result.stdout, encoding="utf-8")
            assert result.returncode == 0 and re.search(r"in 12 steps", result.stdout), result.stdout
            images.append(output.read_bytes())
        assert images[0] == images[1], "editor repeat differs"
        record({"case": "editor-repeat", "sha256": hashlib.sha256(images[0]).hexdigest()})
    print(f"PASS: {len(records)} capture cases. Evidence: {run}")


if __name__ == "__main__":
    main()
