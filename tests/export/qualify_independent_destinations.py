"""Verify and run an independent destination project from an installed shipping SDK."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

from export_fixtures import package_copy


def sha(path):
    with path.open("rb") as handle:
        return hashlib.file_digest(handle, "sha256").hexdigest()


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def write_json(path, data):
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")


def run(work, label, args, *, cwd=None, env=None, success=True, marker=None):
    result = subprocess.run([str(arg) for arg in args], cwd=cwd, env=env,
                            text=True, encoding="utf-8", errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180)
    (work / (label + ".log")).write_text(result.stdout, encoding="utf-8")
    write_json(work / (label + ".command.json"), {
        "arguments": [str(arg) for arg in args], "cwd": str(cwd) if cwd else None,
        "exitCode": result.returncode,
    })
    if (result.returncode == 0) != success or (marker and marker not in result.stdout):
        raise RuntimeError(f"{label} failed, exit {result.returncode}. See {work / (label + '.log')}")
    return result.stdout


def payload(version, entity_id):
    data = {
        "format": "pixie-scene", "version": version, "seed": 1,
        "entities": [{
            "id": f"{entity_id:016x}", "name": "actor",
            "components": {
                "Transform2D": {"v": 1, "position": [0, 0], "rotation": 0, "scale": [1, 1]},
                "Shape": {"v": 1, "kind": "Circle", "size": [20, 20], "color": [190, 50, 50, 255]},
            },
        }],
    }
    if version == 2:
        data["sceneScopes"] = []
    return data


def create_project(project, catalog, authoring):
    (project / "payloads").mkdir(parents=True)
    (project / "scenes").mkdir()
    (project / ".pixie-code").mkdir()
    requirement = {key: authoring[key] for key in ("sdkId", "profile", "platform", "architecture",
                                                  "compilerVersion", "cpuFeatures")}
    write_json(project / ".pixie-code/sdk.json", {
        "schemaVersion": 1, **requirement,
        "projectContract": catalog["projectCompatibility"]["currentContract"],
    })
    write_json(project / "Route.pixie", {
        "format": "pixie-project", "version": 2, "name": "Independent Destinations",
        "startScene": "payloads/world.scene",
        "independentScenes": [
            {"id": f"{dest:016x}", "name": "Same display name", "path": f"payloads/{name}.scene"}
            for dest, name in ((0xA0, "a"), (0xB0, "b"), (0xC0, "optional"))
        ],
    })
    for entity_id, (name, version) in enumerate((("world", 1), ("a", 2), ("b", 3), ("optional", 2)), 100):
        write_json(project / f"payloads/{name}.scene", payload(version, entity_id))
    (project / "scenes/unregistered.scene").write_text("unregistered; exporter must ignore it", encoding="utf-8")
    shutil.copyfile(Path(__file__).with_name("IndependentDestinationGame.cpp"), project / "Game.cpp")
    (project / "CMakeLists.txt").write_text('''cmake_minimum_required(VERSION 3.25)
project(IndependentRoute LANGUAGES C CXX)
set(PIXIE_ENGINE_MODE PACKAGE)
include("${PIXIE_SDK_ROOT}/cmake/PixieProject.cmake")
pixie_game(independent-route SOURCES Game.cpp CANDIDATE_AUTHORING)
''', encoding="utf-8")


def qualify(sdk, work):
    work.mkdir()
    catalog_path = sdk / "sdk.json"
    catalog = read_json(catalog_path)
    authoring = read_json(sdk / "profiles/authoring/Release/profile.json")
    shipping = read_json(sdk / "profiles/shipping/Release/profile.json")
    exporter = sdk / catalog["tools"]["exporter"]["path"]
    run(work, "sdk-verify", [sys.executable, "-B", sdk / "tools/sdk/verify_sdk.py", sdk, "--complete"])

    # The copy owns all game source. It configures against the installed SDK only.
    project, cache, output = work / "project", work / "export-work", work / "shipping"
    create_project(project, catalog, authoring)
    frozen = {"sdk": sha(catalog_path), "exporter": sha(exporter)}
    build_env = os.environ.copy()
    for key in ("PIXIE_ENGINE_DIR", "PIXIE_SDK_ROOT", "PixieBuildSdkRoot", "PIXIE_TEST_ENGINE_FIXTURE_ROOT"):
        build_env.pop(key, None)
    run(work, "export", [exporter, "--sdk", sdk, "--work", cache, project, output], env=build_env)
    manifest_path = cache / "export-manifest.json"
    manifest = read_json(manifest_path)
    run(work, "verify", [exporter, "--sdk", sdk, "--verify", manifest_path, output])
    files = {entry["destination"]: entry for entry in manifest["files"]}
    scene_files = {"payloads/world.scene", "payloads/a.scene", "payloads/b.scene", "payloads/optional.scene"}
    if {path for path, entry in files.items() if entry["role"] == "scene"} != scene_files:
        raise RuntimeError("export manifest does not match the destination catalog")
    for path in {"pixie.dll", "Route.pixie", manifest["player"], *scene_files}:
        if sha(output / path) != files[path]["sha256"]:
            raise RuntimeError(f"runtime or project copied different bytes: {path}")

    broken_manifest = work / "missing-destination-manifest.json"
    write_json(broken_manifest, {**manifest, "files": [entry for entry in manifest["files"]
                                                      if entry["destination"] != "payloads/b.scene"]})
    run(work, "missing-manifest-destination", [exporter, "--sdk", sdk, "--from-manifest",
        broken_manifest, work / "omitted"], success=False, marker="export omits independent destination")

    clean_run = {key: value for key, value in os.environ.items()
                 if key.upper() in ("SYSTEMROOT", "WINDIR", "COMSPEC", "TEMP", "TMP")}
    clean_run["PATH"] = ""
    player = manifest["player"]
    complete = "independent export: World route and saved-state return passed"
    unknown = "independent export: unknown destination refused in A"
    normal = run(work, "shipping-play", [output / player, "--quit-after", "15"], cwd=output,
                 env=clean_run, marker=complete)
    if unknown not in normal:
        raise RuntimeError("shipping route did not run every expected admission check")
    with package_copy(output, work, "shipping-invalid") as negative:
        (negative / "try-invalid").touch()
        (negative / "payloads/optional.scene").write_text(
            '{"format":"pixie-scene","version":2,"entities":[]}', encoding="utf-8")
        refused = run(work, "shipping-invalid-play", [negative / player, "--quit-after", "15"], cwd=negative,
                      env=clean_run, marker=complete)
        if unknown not in refused or "independent export: invalid payload refused in B" not in refused:
            raise RuntimeError("invalid destination did not leave B active")
        fault_hash = sha(negative / "payloads/optional.scene")
    if frozen != {"sdk": sha(catalog_path), "exporter": sha(exporter)}:
        raise RuntimeError("installed inputs changed during export")
    write_json(work / "result.json", {
        "sdkId": catalog["sdkId"], "catalogSha256": frozen["sdk"], "exporterSha256": frozen["exporter"],
        "shippingBuildId": shipping["sdkBuildId"], "manifest": str(manifest_path),
        "manifestSha256": sha(manifest_path), "files": {key: value["sha256"] for key, value in files.items()},
        "fault": f"{negative.name}/payloads/optional.scene replaced with a v2 document missing sceneScopes",
        "faultSha256": fault_hash,
    })


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True, help="A fresh output directory")
    inputs = parser.parse_args()
    qualify(inputs.sdk.resolve(strict=True), inputs.work.resolve())
