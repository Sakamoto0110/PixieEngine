# PixieEngine

Workspace contributors: start with the [Engine filesystem map](FILESYSTEM.md) for
local ownership and the [Pixie workspace entry](https://github.com/Sakamoto0110/PixieEngineWorkspace/blob/docs/maintainer-handover/README.md)
for applicable shared rules and cross-project navigation. These documentation routes
do not make a workspace or sibling checkout a build/runtime dependency.

[![CI](https://github.com/Sakamoto0110/PixieEngine/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/Sakamoto0110/PixieEngine/actions/workflows/ci.yml)

A 2D-first game engine with a C++20 runtime on OpenGL 4.5 core. This repository
owns the native engine, SDK, player and game-export tooling. PixieEditor is an
independent C# application that consumes an installed Engine SDK.

**Making a game? Start with the [consumer handbook](docs/handbook/README.md)**
for [SDK setup](docs/handbook/setup.md#obtain-the-inputs), public API usage and
examples. The [Editor walkthrough](https://github.com/Sakamoto0110/PixieEditor/blob/d1760e14549da826fecddec3550244123f9ea715/docs/handbook.md#1-choose-the-sdk-and-create-a-project)
takes you through save, code build, Play/Stop and export.

For a reproducible four-repository build, use the [workspace instructions](https://github.com/Sakamoto0110/PixieEngineWorkspace#install-the-pinned-sdk).
They identify the exact SDK by catalog hash. The Engine release ZIP with the
same version has different contents.

For the older Windows x64 0.4.0.0 pair, download `PixieEditor-0.4.0.0-windows-x64.zip`
from the [Editor release](https://github.com/Sakamoto0110/PixieEditor/releases/tag/v0.4.0.0)
and `PixieEngine-SDK-0.4.0.0-windows-x64.zip` from the
[Engine release](https://github.com/Sakamoto0110/PixieEngine/releases/tag/v0.4.0.0).
Extract each whole ZIP separately; **Choose SDK** selects the extracted SDK
directory containing `sdk.json`. The Runtime ZIP is a player package, not an
authoring SDK. Follow the setup guide's prerequisites before launching.

| Component | Purpose | Guide |
|---|---|---|
| Engine SDK | Headers, libraries, build support and authoring/shipping profiles for external consumers | [Installed SDK](docs/development.md#installed-sdk-and-local-rehearsal) |
| Game runtime | The player and runtime dependencies used by exported games | [Game export](docs/game-export.md) |
| PixieEditor | Project and scene authoring from its own repository | [Editor migration and entry point](editor/README.md) |

Core, Platform, Render, App, Runtime and C API retain their ownership boundaries
inside the shared engine. [PixieLib](https://github.com/Sakamoto0110/PixieLib)
supplies primitives and math; the Editor uses
[PixieInspector](https://github.com/Sakamoto0110/PixieInspector) for inspection UI.

## Build a sample

From the repository root in the Visual Studio 2026 developer prompt with the
C++ workload, bundled CMake and Python 3 installed:

```bash
cmake --preset vs2026
cmake --build --preset vs2026-debug
bin/Debug/boids
```

The configure step writes the native solution at `build/PixieEngine.slnx`.
The [development guide](docs/development.md) covers workspace integration,
SDK consumption and release preparation. Existing qualification and its limits
are indexed under [evidence](docs/evidence/README.md).

## Documentation

- [Guides, native API references and samples](docs/README.md).
- [Engine architecture and ownership](docs/architecture.md).
- [Taking over Pixie (PDF, 1 January 2027)](https://github.com/Sakamoto0110/PixieEngineWorkspace/blob/docs/maintainer-handover/Pixie-Maintainer-Handover.pdf)
  covers repository access, workspace setup and the maintainer handover checklist.
- [Maintainer guide](https://github.com/Sakamoto0110/PixieEngineWorkspace/blob/docs/maintainer-handover/README.md) with shared decisions, reproducible checks and recovery instructions.
- [Roadmap](ROADMAP.md): objectives, rationale, acceptance criteria and freezes.
- [TODO](TODO.md) and [task breakdowns](TASKLIST.md): active work and dependencies.
- [Dependencies](DEPENDENCIES.md): versions, ownership and candidates.
- [History](docs/history/README.md): completed outcomes and links to evidence.

## License

PixieEngine is released under the [MIT License](LICENSE). Vendored dependencies keep their own
licenses, listed in [`DEPENDENCIES.md`](DEPENDENCIES.md).
