# PixieEngine Roadmap

**Document ID:** GLOBAL-ROADMAP

**Schema version:** 1

**Kind:** roadmap/status

**Lifecycle:** current

**Subject:** what the engine is and is not, direction, guardrails, and freezes

**Surface:** roadmap

**Boundary:** global

**Authority role:** roadmap

**Mutation:** authored

**Indexing:** include

**Direction decision date:** 2026-11-05

Shared entries below link to a dated public summary. The installed workspace owns
the current records in `../.governance/workplaces/void-workplace/`. Use the same
IDs there for decisions that require shared approval. The public guide explains
how to proceed with standalone checks and where to record a new decision.

## Purpose

This document owns what PixieEngine is, what it is not, where it is heading,
and which boundaries must be preserved, with phase outcomes, rationale and
acceptance criteria. It does not authorize implementation;
[`TODO.md`](TODO.md) is the only scheduler. Unpromoted ideas live in
[`docs/proposals/`](docs/proposals/README.md), and the rationale behind the
decisions below is in the [archive](docs/archive/README.md).

## What PixieEngine is

- A game engine whose first target is **2D**.
- A **C++ runtime** rendering through **OpenGL 4.5 core**.
- A **standalone player** executable as the deployable form of a game.
- An **SDK** consumed by games and the independent **C# PixieEditor**.
  Editor source, build and product documentation belong to its own repository.
- A consumer of **PixieLib**, which supplies the basic primitives and forwards
  to math libraries.

## What PixieEngine is not

- Not a 3D engine in its first cut. 3D is not ruled out, but 2D comes first.
- Not an OpenGL 4.1 or older renderer.
- Not a macOS engine: macOS is not a target platform, for the engine, the
  player, or the editor.
- Not an owner of its own primitive or math types. These belong to PixieLib.

## Current direction

PixieEngine develops reusable 2D runtime and authoring capabilities from concrete
consumer needs. Boids, flocks and particles remain small engine/editor anchors;
LogicSandbox is the circuit consumer. The side-scrolling circuit puzzle game
adds three quality priorities: atmosphere, lighting and fluid movement.

Circuit simulation and puzzle rules remain game-owned. Engine capabilities
should be proven in a representative scene before broadening their scope.
Confirmed consumer needs and proposed acceptance scenarios are separated in the
[requirements analysis](docs/circuit-puzzle-requirements.md).

## Planning horizons

### Promoted work

The 2026-11-02 owner decision prioritizes a coherent C++ authoring/editing loop:
usable Behaviour code and input, predictable viewport interaction, then reviewed
fields/presets and editor composition. World/Scene backend work keeps its separate
contract and acceptance; later diagnostics/resources do not block the core loop.
[PIXIE-ROADMAP-056](#pixie-roadmap-056) owns its accepted outcome and criteria;
[PIXIE-TODO-056](TODO.md#pixie-todo-056--editor-and-c-authoring-consolidation)
routes its ordered work and dependencies.

The 2026-11-04 owner decision promotes SDK/runtime/Editor separation.
[PIXIE-TODO-060](TODO.md#pixie-todo-060--separate-engine-sdk-game-runtime-and-editor-delivery)
owns its contract preparation, conditional blocks, implementation gates and
artifact qualification. It preserves completed World/Scene behavior and the
other authoring fronts; promotion does not dispatch every block.

[TODO.md](TODO.md#current-promoted-work) owns the current execution queue,
dependencies and gates. [TASKLIST.md](TASKLIST.md) owns task decomposition.
The [delivery phases below](#active-delivery-phases) own scope and acceptance.
Neither a roadmap direction nor a requirement schedules implementation.
Completed work is routed through the [history index](docs/history/README.md)
and the [legacy archive](docs/archive/README.md), rather than repeated here.

### Accepted direction: expansion required

The owner retained colliders, physics and lighting as roadmap directions and
confirmed the game's atmosphere/movement priorities. This horizon predates
the delivered collision, dynamics and lighting slices; it is not a list of
unimplemented features. The [feature guides](docs/README.md#features-and-samples)
and [evidence index](docs/evidence/README.md) describe those baselines and limits.
Further expansion needs bounded work in TODO. The
[direction record](docs/archive/roadmap-reconciliation-2026-10-22.md#owner-dispositions-after-review)
preserves the decisions and earlier design suggestions.

| Direction | Intended result | Design concerns |
|---|---|---|
| Colliders, triggers and queries | Reusable geometry queries and predictable interaction events | Shapes/transforms, filtering, event order, backend and edge-case behavior |
| Basic 2D physics | Bodies, gravity and coherent scene lifecycle | Library/boundary, units, ECS synchronization and verification scenarios |
| 2D lighting | Scene lighting and occlusion with readable gameplay and panels | Compositing, shadows, occluders, editor preview and quality budgets |
| Fluid movement | Responsive traversal and reliable platform interactions | Character rules, controller design and representative movement tests |
| Atmosphere and presentation | Coherent world composition, sound and camera behavior | Art/sound direction and the smallest reusable audio, camera and animation facilities |
| Dynamic particles | A spawner marks its particles dynamic; static and dynamic particles share one pool, and only the dynamic ones feel gravity and colliders (each particle's look, set by its spawner, was delivered by PIXIE-TODO-047) | Per-kind payload, collider responses (bounce, stop, die), and how the dynamic part's cost is reported |

The [particle data design note](docs/particle-memory-layout.md#particle-data-design-note--2026-10-26)
preserves the owner's layout/payload rationale and separates open designs from
the delivered particle baseline.

The owner requested detailed body-dynamics planning before proceeding to lighting
and representative test rooms. The [physics requirements and proposed design](docs/rigid-body-physics-requirements.md)
expand that sequence, including character coupling and staged acceptance. This
planning expansion does not itself promote implementation work.

These directions do not settle a library, public API, rendering technique or
execution order. Collision queries support movement; lighting and movement
quality should be explored early in the representative scene. The consumer's
proposed slice and performance reference remain proposals in the requirements
analysis, not accepted engine budgets.

### Conditional investigations

Each candidate needs evidence of useful reuse and a bounded scope before
promotion. None is an automatic follow-up to completed telemetry work.

| Candidate | Entry condition |
|---|---|
| Shared path geometry and accelerated picking | Loaded-consumer profiling justifies the cost; preserve drawing, interpolation and selection semantics |
| Presentation membership and shared visible queries | Hidden-entity traversal is material; visibility changes preserve simulation timing and state |
| Active-work queues and reusable scratch storage | A second consumer demonstrates reusable semantics beyond circuit scheduling |
| Shared serialized definitions | A second consumer establishes identity, overrides, mutable-instance isolation and compatibility needs |
| Single-build player startup | Owner disposition of [PIXIE-PROPOSAL-012](docs/proposals/player-builds-once.md), preserving editor Play/Stop behavior |

### Deferred investigation

- **Particle authoring through the editor:** reported inability to recreate the
  sample effect in a blank project. Review is deferred to 2026-10-23; root cause
  and a fix remain unconfirmed. The [runtime finding](docs/modules/runtime/FINDINGS.md#runtime-finding-001-particle-authoring-in-a-blank-project)
  owns the report, evidence limits and reproduction questions.
- **OpenGL 4.3 graphics on VMware (2026-11-06).** The experimental build opened
  the exported player and standalone Editor on Windows 11 with OpenGL 4.3 core
  and VMware SVGA3D (Mesa 24.1.0). Editor Play/Stop worked. The player showed
  broken shadows and objects that nearly disappeared into the lighting. In the
  Editor, lighting disappeared abruptly while the scene was stationary, well
  after Stop. The cause remains unresolved. Revisit if accelerated graphics in
  a clean VMware guest becomes useful enough to justify visual qualification.
  This is an optional investigation outside the execution queue.

### Boundary decisions

The approved native split keeps Core, Platform, Render and App as separate
ownership/dependency boundaries. Platform and Render depend on Core and never
on each other; App composes them. The split implementation is the baseline for
the distribution work, not evidence that all of its documentation has been reconciled.

On 2026-10-28 the owner promoted [PIXIE-PROPOSAL-010](docs/proposals/shared-engine-and-export.md):
one shared native engine, directly linked game players, development-only game
modules and allowlisted folder exports. Packaging those boundaries into one
DLL does not remove their dependency directions. The owner also included a
separate local MCP development channel for Engine/Inspector operations. Its
operations and dependencies must be absent from game exports, publish and
remote-release artifacts. The owner included proposals 013/014 for distinct
World and Inspector/history paths, repeatable capture and approved snapshot
qualification; this does not approve reference images or enable channel save.
Execution, the EnTT-first gate and qualification are
owned by [PIXIE-TODO-051](docs/archive/todo-051-shared-engine-export-mcp-2026-11-01.md#pixie-todo-051--shared-engine-game-export-and-local-mcp-development-channel).

On 2026-11-04 the owner promoted
[PIXIE-PROPOSAL-021](docs/proposals/engine-sdk-editor-separation.md): an
independently consumable Engine SDK, qualified authoring/shipping runtime
delivery and an independently owned Editor consuming that SDK. The single
native runtime remains the baseline; Inspector and Lib retain independent
ownership and release identities. New local projects may live outside Engine,
but installed consumers must not depend on sibling folders or producer sources.
Product documentation must remain coherent under the available repository rules;
future VAW installation/rebind is a separate, nonblocking follow-up. Product,
compatibility and packaging choices retain the gates in
[PIXIE-TODO-060](TODO.md#pixie-todo-060--separate-engine-sdk-game-runtime-and-editor-delivery).

On 2026-11-05 the owner promoted the detailed
[standalone Editor extraction plan](docs/proposals/standalone-editor-extraction.md).
PixieEditor consumes installed Engine SDK artifacts from its own
repository. See the [Editor migration guide](editor/README.md). The extraction
retains OpenGL 4.5. The OpenGL 4.3 VMware test is recorded under
[deferred investigation](#deferred-investigation).

## Active delivery phases

Transferred phases route to workspace-owned outcomes and accepted work.
Engine technical contracts and the guardrails below retain their local ownership.

| Phase | Outcome |
|---|---|
| [053](#pixie-roadmap-053) | Reviewed Inspector fields and interactions |
| [054](#pixie-roadmap-054) | Field chaining and manual edit locks |
| [055](#pixie-roadmap-055) | Entity input and C++ component authoring |
| [056](#pixie-roadmap-056) | Coherent Editor and C++ authoring loop |
| [060](#pixie-roadmap-060) | Independent SDK, runtime and Editor delivery |
| [062](#pixie-roadmap-062) | Public SDK capabilities for standalone native tools |
| [065](#pixie-roadmap-065) | Reusable static 3D models in authored scenes |

### PIXIE-ROADMAP-053

Current owner: workspace ROADMAP. [Public outcome summary](https://github.com/Sakamoto0110/PixieEngineWorkspace/blob/docs/maintainer-handover/COORDINATION.md#pixie-053).
This compatibility location carries no mutable status or acceptance criteria.
[Pinned pre-transfer reference](docs/workspace-reference.md#pixie-roadmap-053) is historical context only.

### PIXIE-ROADMAP-054

Current owner: workspace ROADMAP. [Public outcome summary](https://github.com/Sakamoto0110/PixieEngineWorkspace/blob/docs/maintainer-handover/COORDINATION.md#pixie-054).
This compatibility location carries no mutable status or acceptance criteria.
[Pinned pre-transfer reference](docs/workspace-reference.md#pixie-roadmap-054) is historical context only.

### PIXIE-ROADMAP-055

Current owner: workspace ROADMAP. [Public outcome summary](https://github.com/Sakamoto0110/PixieEngineWorkspace/blob/docs/maintainer-handover/COORDINATION.md#pixie-055).
This compatibility location carries no mutable status or acceptance criteria.
[Pinned pre-transfer reference](docs/workspace-reference.md#pixie-roadmap-055) is historical context only.

### PIXIE-ROADMAP-056

Current owner: workspace ROADMAP. [Public outcome summary](https://github.com/Sakamoto0110/PixieEngineWorkspace/blob/docs/maintainer-handover/COORDINATION.md#pixie-056).
This compatibility location carries no mutable status or acceptance criteria.
[Pinned pre-transfer reference](docs/workspace-reference.md#pixie-roadmap-056) is historical context only.

### PIXIE-ROADMAP-060

Current owner: workspace ROADMAP. [Public outcome summary](https://github.com/Sakamoto0110/PixieEngineWorkspace/blob/docs/maintainer-handover/COORDINATION.md#pixie-060).
This compatibility location carries no mutable status or acceptance criteria.
[Pinned pre-transfer reference](docs/workspace-reference.md#pixie-roadmap-060) is historical context only.

### PIXIE-ROADMAP-061

Current owner: workspace ROADMAP. [Public outcome summary](https://github.com/Sakamoto0110/PixieEngineWorkspace/blob/docs/maintainer-handover/COORDINATION.md#pixie-061).
This compatibility location carries no mutable status or acceptance criteria.
[Pinned pre-transfer reference](docs/workspace-reference.md#pixie-roadmap-061) is historical context only.

### PIXIE-ROADMAP-062

Standalone native tools need reusable support for window input, frequently
updated 3D drawing, and readable controls and text. The scope is composed of
public SDK capabilities within the existing 2D-first and OpenGL 4.5 core
guardrails.

Acceptance requires an independent C++ consumer using the installed SDK to
exercise these capabilities through the public interfaces and record the
result. The [Engine TODO](TODO.md#pixie-todo-062--standalone-window-input-binding)
owns the planned work.

### PIXIE-ROADMAP-065

Let creators build and revise 3D props and environments in Blender and place
them in PixieEditor without editing or recompiling project code. A shared asset
lets changes to a model's geometry and appearance reach every placement while
keeping each entity's transform and gameplay settings.

Acceptance requires a textured Blender model placed at least twice in a saved
scene. Reopening the project and running it in the player must render both
placements with their authored transforms and shared model resources. Reimport
an edited model and verify that both placements update and retain their scene
settings. A failed reimport must leave the last usable model in place and show
an actionable diagnostic. The
[Engine TODO](TODO.md#pixie-todo-065--import-static-3d-models-for-scene-authoring)
owns the planned work.

## Active guardrails

- **2D first.** Accepted 2026-10-09.
- **OpenGL 4.5 core.** Accepted 2026-10-09. Rationale and cost in the
  [inception record](docs/archive/inception-2026-10-09.md#rationale-opengl-45-core).
- **The engine never depends on the editor.** Dependencies point one way: the
  editor depends on the engine, never the reverse. What the editor needs on
  the native side (picking, debug drawing, scene saving, play mode) enters the
  engine as a general feature usable by the player, tools, and tests, never as
  an editor-specific one. The player building and running with nothing from
  the editor is the proof. Accepted 2026-10-10.
- **C++20, without modules.** Accepted 2026-10-10. Rationale in the
  [inception record](docs/archive/inception-2026-10-09.md#recommendations-not-yet-accepted).
  Moving to C++26 is to be evaluated later; it is an intention, not a plan.
- **CMake builds the native side.** Accepted 2026-10-10. The independent C#
  Editor owns its project and build; the workspace solution aggregates entry
  points without replacing either project's build ownership.
- **Object model: an EC-style API over ECS storage.** Game logic is written as
  C++ `Behaviour` classes with `Update()`; components are data-only structs in
  contiguous storage, iterated by engine systems. There is one runtime, and no
  object model is chosen at boot. A step runs in phases: `PreUpdate` (engine),
  `Update` (Behaviours, which write only their own state), and `PostUpdate`
  (engine). Accepted 2026-10-13.
- **The editor is a C# ImGui application first.** It uses Hexa.NET.ImGui
  through PixieInspector.ImGui and shows the engine's output as a texture
  rendered offscreen in a shared OpenGL 4.5 core context. Accepted 2026-10-13.
- **The editor reaches the engine through a C API.** A shared library with a
  C-only interface (`capi`), consumed through P/Invoke; the native World is the
  single source of truth, and C# holds handles only; its inspectors are built
  from the engine's field descriptors
  ([PIXIE-PROPOSAL-002](docs/proposals/editor-native-bridge.md)). Accepted
  2026-10-13.
- **The native registry is the single source of field metadata.** Names,
  kinds, and inspector metadata (labels, tooltips, ranges, scrub, units) are
  declared once, in `ComponentTypes`; the C API exports them and tools build
  on them, with no per-component class on the tool side. C++26 reflection may
  generate the same descriptors once MSVC supports it; until then the project
  stays on C++20. Accepted 2026-10-13.
- **The scene is the document; the World is the instance.** A scene file
  holds the entities that belong to the scene, written through the field
  descriptors; the World is built from it. In the editor, edits change the
  World, Save writes it back, and Stop builds the World again from the scene
  as it was at Play. Accepted 2026-10-14.
- **Projects are portable folders, created and opened from the editor.** A
  project holds only paths relative to its folder and never records where the
  engine is; the editor that opens it supplies its own engine. Making or
  opening a project needs no command-line tool, `PATH` change, or environment
  variable, and a project without code needs no compiler. The editor creates
  no version-control files: versioning belongs to the user. Accepted
  2026-10-14.
- **Time is passed explicitly.** `Update` and `Render` receive a `FrameTime`
  struct (the step or frame delta, the render interpolation alpha, simulated
  elapsed time, and the call index); there is no global timestep. Time belongs to a World, not to the
  process. Accepted 2026-10-10.
- **Players install no Visual C++ runtime prerequisite.** The 2026-10-28
  shared-engine decision replaces the static-runtime mechanism accepted on
  2026-10-11: native targets share /MD (/MDd in Debug), and game exports carry
  the required Visual C++ runtime DLLs app-locally. This is an accepted target;
  its implementation and deployment proof remain gated by PIXIE-TODO-051.
- **GLEW is the GL loader to start with.** Accepted 2026-10-09; glad 2 remains
  a candidate in [`DEPENDENCIES.md`](DEPENDENCIES.md).
- **PixieLib owns primitives and math forwarding.** Accepted 2026-10-09.
- **macOS is not a target.** No choice is weighed against macOS support.
  Accepted 2026-10-12.
- **Editor portability.** The editor is gaining hosts on more than one
  platform; engine-side choices must not assume a Windows-only editor.
  Accepted 2026-10-09.
- **Documentation in English** under the
  [documentation policy](docs/governance/documentation-policy.md). Accepted
  2026-10-09.
- **Repository location.** The repository stays in its current directory until
  the agent workplace tooling is reliable enough to host it. Accepted
  2026-10-09.

## Native dependency distribution

### D09 GLFW distribution

The [accepted D09 policy](TASKLIST.md#d09--accepted-glfw-distribution-policy)
requires Windows x64 Editor builds and their matching SDK profile and
configuration to use byte-identical GLFW binaries. The owner authorized
implementation and qualification on 2026-11-12. The shared provider passed
[local OpenGL 4.5 qualification](docs/evidence/d09-shared-glfw-2026-11-12.md)
for public authoring in Release and Debug and private development in Debug.
D09 closed locally after the Editor's SDK picker switched from the packaged
Release provider to the selected SDK's Debug provider and reopened the project.

## Explicit non-goals

None accepted beyond "What PixieEngine is not". The first-cut exclusions in
[PIXIE-PROPOSAL-001](docs/proposals/engine-module-boundaries.md) are proposal
history, not a blanket prohibition on the physics and atmosphere directions
above. Scripting and any later 3D work still require their own direction/scope
decisions.
