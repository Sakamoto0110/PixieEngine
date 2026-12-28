# Deterministic Capture

**Document ID:** GLOBAL-DETERMINISTIC-CAPTURE

**Schema version:** 1

**Kind:** guide

**Lifecycle:** current

**Subject:** development fixed-step capture and snapshot candidate workflow

**Surface:** guide

**Boundary:** global

**Authority role:** non-normative

**Mutation:** authored

**Indexing:** include

## Status and scope

Proposal 014 is delivered in increments under
[PIXIE-TODO-051](archive/todo-051-shared-engine-export-mcp-2026-11-01.md#pixie-todo-051--shared-engine-game-export-and-local-mcp-development-channel).
Local Visual Studio and Ninja Debug/Release matrices passed, including fixed-step
capture and export exclusions. Snapshot registration/comparison fixtures and
editor repetition passed separately. On 2026-10-31 the owner approved the initial
`light-lab/rooms-running` reference and its scenario-specific tolerance. The
[qualification record](shared-engine-export-validation.md) distinguishes
executed checks from remaining work.

The approved scenario captures the existing lighting rooms after 120 fixed steps,
seed 1, at 960x540 pixels on Mesa 26.2.4 llvmpipe. Its tolerance is a maximum channel
difference of 1 and a maximum differing-pixel share of 0.15, accommodating the
measured RX 7600/llvmpipe rounding difference. The reference SHA-256 is
`d64e5bfb536dac2ab821e9f4c31772352c7255f3b39caef3edb4277e9ba1e39d`.
CTest registers `snapshot-light-lab-rooms-running`. Other images/scenarios are not
approved by this decision.

## Capture inputs

Development player/sample builds accept `--quit-after-steps <n>`, `--seed <n>`
and `--size <width>x<height>`. For example:

```powershell
bin/Release/boids.exe --project samples/boids --quit-after-steps 12 --seed 42 --size 320x180 --vsync off --screenshot build/boids-capture.png
```

The step budget includes zero for the initial state and takes precedence over
a simultaneous wall-time quit request. The capture draws the completed state
with interpolation alpha one. Size describes framebuffer pixels. Existing
wall-time `--quit-after` and `--screenshot` behavior remains available separately.
The new common development options are excluded from shipping builds; existing
sample-specific options keep their contracts.

Seed is an initial World seed. An authored scene seed retains precedence;
changing the command-line seed does not override that authored value. A test
of seed sensitivity must use a scene without an authored seed. Same inputs
promise repeatability on the same renderer, not pixel identity across drivers.

The editor adds development-only step-count termination through its existing
paused-session Step/Render path. It suppresses volatile timing labels for that
capture. Its screenshot is the editor window; the native player's framebuffer
size option does not imply an identically sized editor viewport capture.

## Candidates and comparisons

Python tooling requires the development dependency pinned in
`scripts/requirements-snapshots.txt`. `scripts/snapshot_capture.py` uses the
scenario's steps, seed and size. Each capture must identify the OpenGL vendor,
renderer and version and report completion of the requested steps at alpha one.

Approved per-sample scenario manifests live under `samples/<sample>/snapshots/`;
CTest registers only scenarios explicitly marked `approved: true`. Tests never
overwrite references. Each invocation gets a new directory under
`snapshots/<config>/<sample>/<scenario>/` in the build tree. Read
`validation.json` for the checks that ran and their combined result.

1. **Repeatability.** Two runs of the candidate with the same inputs and graphics
   stack must produce identical RGBA pixels. The executable and adjacent
   `pixie.dll` hashes must remain stable.
2. **Reference.** The original comparison in `comparison.json` always counts
   pixels with any changed channel and applies both limits from the manifest.
   On the designated renderer this decides the reference check. CI also sets
   `PIXIE_SNAPSHOT_REQUIRE_REFERENCE_RENDERER=ON` so a wrong renderer fails even
   with identical pixels. The direct switch is `--require-reference-renderer`.
3. **Other renderers.** Outside that required mode, a different renderer runs
   a separate portability check. Alpha must match exactly. RGB differences
   may be at most one level or the manifest's maximum, whichever is smaller.
   Each RGB channel independently must stay within the manifest's share limit.
   Different channels can round at different pixel positions, so their union
   can exceed that limit. A portability pass does not approve a new reference
   or change the whole-pixel verdict. Small localized changes within that
   budget require a same-stack comparison to distinguish them from rounding.
4. **Previous build (optional).** Set `PIXIE_SNAPSHOT_BASELINE_BIN` to the
   previous build's bin root at configure time. CTest selects the matching
   configuration and player name. The CLI takes the executable directly via
   `--baseline-player`. Use a trusted build and the same sample data. This
   additional check requires different binaries, the same OpenGL vendor,
   renderer and version, and identical RGBA pixels. An omitted baseline
   produces no previous-build verdict.

Inspect the original capture, log and comparison, plus the `repeat/` and
optional `baseline/` results. A failed pixel comparison writes `diff.png`,
including when a different renderer passes its separate portability check.

`scripts/update_snapshots.py <sample> [scenario]` generates review candidates
under `build/snapshot-candidates/`. An optional `--manifest <file>` accepts an
external candidate manifest without creating repository references. Its
explicit `--approve` mode replaces
references and records the renderer only after the owner has approved that
change and its reason. The presence of that switch grants no approval to use
it. No approved manifests or golden images are implied by the initial tooling.

Capture/comparison tools remain outside game exports and published editor
payloads. Local synthetic tests do not establish Mesa, remote CI, MCP capture
or the full visual regression matrix.
