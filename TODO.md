# PixieEngine Promoted Work

**Document ID:** GLOBAL-TODO

**Schema version:** 1

**Kind:** roadmap/status

**Lifecycle:** current

**Subject:** accepted work, status, dependencies and links to roadmap acceptance

**Surface:** work-scheduler

**Boundary:** global

**Authority role:** scheduler

**Mutation:** authored

**Indexing:** include

**Last promotion decision:** 2026-12-03

## Purpose and admission rule

This file routes Engine contributions and transferred workspace coordination.
The canonical workspace roadmap owns shared scope and acceptance;
this file states what remains, with dependencies and links to decomposition. It does not hold ideas
([`docs/proposals/`](docs/proposals/README.md)), direction
([`ROADMAP.md`](ROADMAP.md)), or execution narratives
([evidence](docs/evidence/README.md) and [history](docs/history/README.md)).

An entry whose scope is large, or that decomposes into many small tasks, keeps
one entry here and its breakdown in [`TASKLIST.md`](TASKLIST.md). The rules are
in the [documentation policy](docs/governance/documentation-policy.md#scheduling-todomd-and-tasklistmd).

Unchecked or `promoted` entries are not automatically authorized to start; an
entry may keep an explicit gate after promotion.

## Current promoted work

### SDK 0.4 compatible-successor release

Owner authorization, 2026-11-22: "Pode fazer então" following the proposed
corrections, final-package qualification, versioning, commit/push/publication
and subsequent VAW baseline promotion. Status: done, 2026-11-22. Final-artifact
qualification and CI passed; both releases were published and VAW generation 2
propagation completed. See the [publication and adoption evidence](docs/evidence/sdk-040-publication-2026-11-22.md).

Scope: writable generation from read-only SDK templates; directional source
compatibility for 0.3.1 predecessors in CMake, Editor and export; exact native
module admission; candidate build/reload, sprites/animations, reopen and export
validation. Preserve existing work and SDK installations. No historical cleanup
or unrelated feature migration. The [C API reference](docs/modules/capi/REFERENCE.md#source-project-compatibility)
owns the project compatibility contract. Editor implementation and release remain
owned by its repository.

### `PIXIE-TODO-053` — Inspector fields, options and interactions overhaul

Current owner: [workspace TODO entry](../.governance/workplaces/void-workplace/TODO.md#pixie-todo-053--inspector-fields-options-and-interactions-overhaul).
This compatibility location carries no mutable status or acceptance criteria.
[Pinned pre-transfer reference](docs/workspace-reference.md#pixie-todo-053--inspector-fields-options-and-interactions-overhaul) is historical context only.

### `PIXIE-TODO-054` — Field chaining and manual edit locks

Current owner: [workspace TODO entry](../.governance/workplaces/void-workplace/TODO.md#pixie-todo-054--field-chaining-and-manual-edit-locks).
This compatibility location carries no mutable status or acceptance criteria.
[Pinned pre-transfer reference](docs/workspace-reference.md#pixie-todo-054--field-chaining-and-manual-edit-locks) is historical context only.

### `PIXIE-TODO-055` — Entity input controls and C++ component authoring

Current owner: [workspace TODO entry](../.governance/workplaces/void-workplace/TODO.md#pixie-todo-055--entity-input-controls-and-c-component-authoring).
This compatibility location carries no mutable status or acceptance criteria.
[Pinned pre-transfer reference](docs/workspace-reference.md#pixie-todo-055--entity-input-controls-and-c-component-authoring) is historical context only.

### `PIXIE-TODO-056` — Editor and C++ authoring consolidation

Current owner: [workspace TODO entry](../.governance/workplaces/void-workplace/TODO.md#pixie-todo-056--editor-and-c-authoring-consolidation).
This compatibility location carries no mutable status or acceptance criteria.
[Pinned pre-transfer reference](docs/workspace-reference.md#pixie-todo-056--editor-and-c-authoring-consolidation) is historical context only.

### `PIXIE-TODO-060` — Separate Engine SDK, game runtime and Editor delivery

Current owner: [workspace TODO entry](../.governance/workplaces/void-workplace/TODO.md#pixie-todo-060--separate-engine-sdk-game-runtime-and-editor-delivery).
This compatibility location carries no mutable status or acceptance criteria.
[Pinned pre-transfer reference](docs/workspace-reference.md#pixie-todo-060--separate-engine-sdk-game-runtime-and-editor-delivery) is historical context only.

### `PIXIE-TODO-061` — Native entity parenting

Current owner: [workspace TODO entry](../.governance/workplaces/void-workplace/TODO.md#pixie-todo-061--native-entity-parenting).
This compatibility location carries no mutable status or acceptance criteria.
[Pinned pre-transfer reference](docs/workspace-reference.md#pixie-todo-061--native-entity-parenting) is historical context only.

### `PIXIE-TODO-062` — Standalone window input binding

Owner decision for `PIXIE-TODO-062` through `PIXIE-TODO-064` on 2026-12-02,
English translation — “Document these three items in the TODO list.” The
entries follow observations from an independent native consumer of SDK `0.6.0.0`.

**Status:** planned
**Roadmap:** [PIXIE-ROADMAP-062](ROADMAP.md#pixie-roadmap-062)

Provide a public way to connect a standalone `Window` event source to
`pixie::Input`. The consumer currently bridges GLFW callbacks directly.
Acceptance covers ordered keyboard, pointer and scroll events, framebuffer
coordinate conversion, focus-loss cancellation, and callback lifetime in an
installed-SDK consumer. Preserve the existing
[GLFW distribution contract](ROADMAP.md#d09-glfw-distribution).

### `PIXIE-TODO-063` — Dynamic 3D lines and markers

**Status:** planned
**Roadmap:** [PIXIE-ROADMAP-062](ROADMAP.md#pixie-roadmap-062)

Evaluate a batched path for 3D line segments and instanced markers. The
consumer groups markers and connections into static meshes and rebuilds
geometry for changed outlines. Acceptance covers rendering frequently updated
segments and markers through the public SDK, with draw counts, upload costs
and frame timings recorded for a representative changing workload.

### `PIXIE-TODO-064` — Standalone tool controls and Unicode text

**Status:** planned
**Roadmap:** [PIXIE-ROADMAP-062](ROADMAP.md#pixie-roadmap-062)

Define a reusable public path for a small standalone panel with scrolling and
pointer hit testing. The consumer implements those controls from drawing
primitives. Extend glyph coverage beyond the current Latin-1 atlas. Acceptance
covers an installed-SDK panel that scrolls and selects a row, text with glyphs
from a supplied font beyond Latin-1, and predictable replacement for missing
glyphs.

### `PIXIE-TODO-065` — Import static 3D models for scene authoring

Owner decision on 2026-12-03, English translation — “Formalize this idea and
add it to the TODO list.”

**Status:** planned
**Roadmap:** [PIXIE-ROADMAP-065](ROADMAP.md#pixie-roadmap-065)

Use a Blender-exported glTF 2.0 binary (`.glb`) as the initial source format for
static props and environment pieces. Import indexed triangle geometry, normals,
UVs, and base-color materials with textures into the
[native 3D rendering path](docs/modules/render/REFERENCE.md#native-3d).
Account for source transforms and Pixie's coordinate conventions during import.

Persist a project-relative model reference in a scene component. Share mesh and
material resources between instances while keeping each entity's transform and
other components independent. Preserve the asset reference on reimport so a
replacement updates every instance. Keep the last usable asset if reimport fails
and report the cause in the Editor.

Deliver the loading and scene contract through the Engine SDK and runtime.
PixieEditor owns the import, selection, placement, and reimport UI and consumes
that contract through the SDK.

## Completion records

Use the [history index](docs/history/README.md) for completed outcomes and the
[legacy archive](docs/archive/README.md) for earlier records. The
[evidence index](docs/evidence/README.md) also covers delivered slices of still-open work.

<!-- vaw-tracking:1 -->

<!-- vaw:block id="PXE-DOCS-T001" -->
## Connect the existing records

**Work ID:** PXE-DOCS-T001

**Parent:** [Trace an investigation to its outcome](ROADMAP.md#trace-an-investigation-to-its-outcome)

**Status:** completed

**Evidence:** [PXE-DOCS-RUN-001](docs/VALIDATIONS.md#documentation-route-check)

**Acceptance:** [Check the documentation routes](docs/VALIDATION_REQUIREMENTS.md#verify-the-documentation-routes) without replacing legacy records.

**Child report:** none

<!-- vaw:end -->
