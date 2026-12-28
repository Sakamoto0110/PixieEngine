"""Exercise the actual player presets and cache checks without compiling the engine."""

import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cmake", default="cmake")
    parser.add_argument("--generator", default="Ninja Multi-Config")
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    run = Path(tempfile.mkdtemp(prefix="player-profiles-", dir=args.work)).resolve()
    with tempfile.TemporaryDirectory(prefix="fixture-", dir=run) as folder:
        qualify(args, run, Path(folder))


def qualify(args, run, project):
    root = Path(__file__).resolve().parents[2]
    (project / "CMakePresets.json").write_text(json.dumps({
        "version": 6, "include": [(root / "CMakePresets.json").as_posix()]
    }), encoding="utf-8")
    (project / "CMakeLists.txt").write_text(
        'cmake_minimum_required(VERSION 3.25)\n'
        'project(PlayerProfile NONE)\n'
        f'include("{root.as_posix()}/cmake/PixiePlayerProfile.cmake")\n'
        'file(WRITE "${CMAKE_BINARY_DIR}/tuple.txt" "${PIXIE_PLAYER_PROFILE}|${PIXIE_SDK_PROFILE}|'
        '${PIXIE_DEVELOPMENT}|${PIXIE_DEV_CHANNEL}|${CMAKE_CONFIGURATION_TYPES}|'
        '${PIXIE_ENGINE_BUILD_TESTS}|${PIXIE_BUILD_SAMPLES}")\n', encoding="utf-8")
    results = []

    def check(case, *options, expected=None, error=None, reuse=None):
        build = project / (reuse or case)
        command = [args.cmake, "-S", str(project), "-B", str(build), "-G", args.generator, *options]
        result = subprocess.run(command, cwd=project, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                encoding="utf-8", errors="replace", timeout=60)
        (run / f"{case}.log").write_text(result.stdout, encoding="utf-8")
        actual = None
        if error:
            passed = result.returncode != 0 and error in result.stdout
        else:
            if result.returncode == 0:
                actual = (build / "tuple.txt").read_text(encoding="utf-8").split("|")
            passed = actual is not None and actual[:len(expected)] == expected
        results.append(dict(case=case, exit=result.returncode, expected=error or expected, actual=actual, passed=passed))
        (run / "results.json").write_text(json.dumps(results, indent=2), encoding="utf-8")
        if not passed:
            raise RuntimeError(f"{results[-1]}\n{result.stdout}\nEvidence: {run}")

    profiles = [
        ["Shipping", "shipping", "OFF", "OFF"],
        ["Debug", "authoring", "ON", "OFF"],
        ["DevOps", "local-development", "ON", "ON"],
    ]
    check("legacy-defaults", expected=profiles[2])
    for profile in profiles:
        player, sdk, development, channel = profile
        flags = [f"-DPIXIE_DEVELOPMENT={development}", f"-DPIXIE_DEV_CHANNEL={channel}"]
        check("legacy-" + player, *flags, expected=profile)
        check("explicit-" + player, f"-DPIXIE_PLAYER_PROFILE={player}", expected=profile)
        preset = "player-" + player.lower()
        settings = ["Release", "OFF", "OFF"] if player == "Shipping" else ["Debug;Release"]
        check(preset, "--preset", preset, expected=profile + settings)
        check("repeat-" + player, reuse=preset, expected=profile + settings)
        other = "Debug" if player != "Debug" else "DevOps"
        check("contradiction-" + player, f"-DPIXIE_PLAYER_PROFILE={other}", *flags,
              f"-DPIXIE_SDK_PROFILE={sdk}", error="Incompatible player profile")
    check("unknown-player", "-DPIXIE_PLAYER_PROFILE=Release", error="Unknown PIXIE_PLAYER_PROFILE")
    check("unknown-sdk", "-DPIXIE_SDK_PROFILE=Debug", error="Unknown PIXIE_SDK_PROFILE")
    check("sdk-conflict", "-DPIXIE_PLAYER_PROFILE=Shipping", "-DPIXIE_SDK_PROFILE=authoring",
          error="Incompatible player profile")
    check("channel-without-development", "-DPIXIE_DEVELOPMENT=OFF", "-DPIXIE_DEV_CHANNEL=ON",
          error="PIXIE_DEV_CHANNEL requires PIXIE_DEVELOPMENT")
    check("reconfigure-all", "-DPIXIE_PLAYER_PROFILE=Shipping", "-DPIXIE_SDK_PROFILE=shipping",
          "-DPIXIE_DEVELOPMENT=OFF", "-DPIXIE_DEV_CHANNEL=OFF", reuse="player-devops",
          error="This build directory belongs to DevOps")
    print(f"PASS: {len(results)} player profile cases. Evidence: {run}")


if __name__ == "__main__":
    main()
