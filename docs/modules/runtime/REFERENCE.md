# Runtime Technical Reference

**Document ID:** RUNTIME-REFERENCE

**Schema version:** 1

**Kind:** reference

**Lifecycle:** current

**Subject:** the contract of the runtime module: World, Entity, Behaviour, systems, phases, time, randomness, the built-in components, and scenes

**Surface:** technical-reference

**Boundary:** runtime

**Authority role:** normative

**Mutation:** authored

**Indexing:** include

## Mental model

World owns a main-thread CPU telemetry collector, initially disabled. `GetTelemetry()` exposes it
without involving rendering; it records inclusive whole-step, aggregate Behaviour and named-system
durations when enabled. Resetting telemetry does not reset simulation time or scene state. The
[telemetry guide](../../telemetry.md) describes registration, lifetime, export and native controls;
the public API is [`Telemetry.hpp`](../../../engine/core/include/pixie/core/Telemetry.hpp).
Scene movement additionally records sync/rebuild, motor integration, event
identity publication and body pose publication, with per-tick rebuild/sync and
population gauges. Active-ID buffers retain capacity across syncs; the native
scene scan and body publication still visit the full relevant set. Exact timing
boundaries and immediate-command semantics are in the
[physics telemetry guide](../../physics-telemetry.md). This adds no C API change.

The object model is an EC-style API over ECS storage
([`ROADMAP.md`](../../../ROADMAP.md#active-guardrails)). Components are data-only structs, each
type in its own contiguous EnTT storage. Game logic is a `Behaviour`: a class with `Update()` that
is itself a component, so every Behaviour class also has contiguous storage. Work shared by many
entities (integration, and later spatial queries) is a system: a function over the whole World.

## Public entry points

All under `runtime/include/pixie/runtime/`:

| Header | Provides |
|---|---|
| `World.hpp` | `World`, `SystemPhase`, `System`, and the template members of `Entity` |
| `Entity.hpp` | `Entity`, a handle (World pointer and EnTT entity) |
| `Behaviour.hpp` | `Behaviour`, the base of logic classes with optional generic device callbacks |
| `InputControl.hpp` | Entity KeyboardControl/MouseControl with enabled-aware queries and callback opt-in |
| `Random.hpp` | `Random`, the seeded generator |
| `Transform2D.hpp` | `Transform2D` and `PreviousTransform2D` |
| `Parenting2D.hpp` | Parent links, local/world pose edits and hierarchical render interpolation |
| `Velocity2D.hpp` | `Velocity2D` |
| `Acceleration2D.hpp` | `Acceleration2D` |
| `SpatialGrid.hpp` | `SpatialGrid`, radius queries over points |
| `SpatialIndex.hpp` | `AddSpatialIndex`, the system that keeps a grid filled |
| `ParticleSystem.hpp` | `ParticleSystem`, a component owning a particle pool |
| `ParticleSpawner.hpp` | `ParticleSpawner`, a component that feeds a system, and `EmitFromSpawner` |
| `ParticleAffector.hpp` | `ParticleAffector`, the base of batch logic over a pool |
| `ParticleStep.hpp` | `AddParticleStep` and `DrawParticles` |
| `Attractor.hpp`, `AttractorAffector.hpp` | Attractor entities and the affector that pulls toward them |
| `InteractionAffector.hpp` | Short-range push between the particles of a pool |
| `ComponentTypes.hpp` | Field descriptors: `ComponentTypes`, `FieldKind`, `FieldValue`, `DescribeRuntimeComponents` |
| `Scene.hpp` | `SceneId`, `AddToScene`, `SceneEntityWith`, reading and writing scene files, and entity snapshots (`WriteEntities`, `ReadEntities`, `ReadFragmentMeta`) |
| `Picking.hpp` | `PickAt`, `PickIn`, `PickRadius`, and `RemoveParticleAt`, for a tool's selection |
| `Project.hpp` | `Project`, a game as the engine sees it, and `CreateProject` |
| `ProjectFile.hpp` | Project folders: `ProjectFile`, `OpenProjectFolder`, `CreateProjectFolder`, `WriteProjectFile` |
| `SceneProject.hpp` | `SceneProject`, a project whose World is only its scene, and `PanAndZoom` |
| `ProjectSession.hpp` | `ProjectSession`, a running project, `SessionSettings`, and `SessionMode` |
| `ProjectApp.hpp` | `ProjectApp`, which runs a project in `pixie::Run`'s window |
| `Shape.hpp` | `Shape`, an entity's look |
| `Sprite.hpp` | `Sprite`, an entity's look as an image |
| `SpriteAtlas.hpp` | `SpriteAtlas`, the atlas descriptor and frame reference contract |
| `Path.hpp` | `Path`, a line through points with rounded corners and a fill |
| `PathDrawing.hpp` | `SubmitPaths`, `PathLine`, and `PathContains` |
| `Culling.hpp` | `PaddedView`, and `SpriteInView`, `TextInView`, `PathInView`, and `ShapeInView`: what drawing skips off screen |
| `SpriteImages.hpp` | `SpriteImages`, the images a session's sprites draw |
| `SpriteAnimation.hpp` | Per-entity sprite playback, restart, and one-shot completion |
| `ScreenCanvas.hpp` | `ScreenCanvas`, what a project draws on the screen layer, and `TextStyle` |
| `Hud.hpp` | World-scoped HUD layers, viewport anchors, keyboard focus and input capture |
| `ActionInput.hpp` | Game-defined actions bound to keys and pointer buttons |
| `Fonts.hpp` | `Fonts`, the fonts a session's text names |
| `Text.hpp` | `Text`, text in the scene |
| `TextDrawing.hpp` | `TextBlock`, `TextCorners`, `TextContains`, and `SubmitText` |
| `UserData.hpp` | `UserDataFolder`, the folder for a game's own files, and `UserDataFolderName` |
| `Checkpoint.hpp` | Versioned checkpoint slots and restoring independent destinations with game data |
| `SpriteDrawing.hpp` | `SubmitSprites`, `TextSources`, `SpritePixelSize`, `SpritePoint`, `SpriteLocal`, `SpriteCorners`, `SpriteContains`, `ForEachDrawnInOrder`, and `ForEachSpriteInDrawOrder` |
| `Name.hpp` | `Name`, an optional label |
| `ShapeDrawing.hpp` | `SubmitShapes`, the render system for shapes |

Use `Entity`'s templates through `World.hpp`, which defines them. In an installed SDK, look for
these declarations under `include/pixie/runtime/`. Link `Pixie::Runtime`.

| Additional headers | Contract |
|---|---|
| `CollisionWorld2D.hpp`, `CharacterController2D.hpp` | [Explicit queries and capsule movement](#static-collision-and-character-movement) |
| `SceneMovement2D.hpp`, `RigidBody2D.hpp` | [Collider, body, motor and layer composition](#authored-scene-movement) |
| `ColliderEditing2D.hpp`, `PhysicsDebug2D.hpp` | [Authoring handles and copied debug geometry](#rigid-body-dynamics-foundation) |
| `LegacyKeyboardControl2D.hpp` | Adapter from input to `CharacterCommand2D`. See [Authored scene movement](#authored-scene-movement). |
| `ParticlePhysics2D.hpp` | [Dynamic particle tuning, diagnostics and movement](#native-dynamic-particles) |
| `Lighting2D.hpp`, `LightingDrawing.hpp`, `LightingEnvironment2D.hpp` | [Light sources, surface roles and viewport lighting](#lighting) |
| `Presentation2D.hpp`, `ViewportCamera2D.hpp` | [Authored presentation and resolved viewport camera](#canonical-presentation-and-viewport-camera-contexts) |
| `GameplayCamera.hpp` | [Game-controlled camera selection](#gameplay-camera) |
| `CameraFollow.hpp`, `CameraFollow2D.hpp` | [Smooth entity follow](#smooth-camera-follow) |
| `CameraBounds2D.hpp` | [Camera bounds](#camera-bounds) |
| `PlayerExit.hpp` | Player exit request stored in World context |
| `Export.hpp` | Platform import/export annotations |

### Entity identity and lifetime

`World::Create` returns an `Entity` value. `Entity::Id()` and `Number()` identify an entry in
that World’s EnTT registry. They can be reused across Worlds and do not survive reconstruction.
`IsAlive()` can detect removal while the original World lives. After a session discards or replaces
its World, discard its `Entity` handles, component references and registry views without probing
them. Use `ProjectSession::WorldRevision()` to detect replacement and use an authored [`SceneId`](#scenes)
to resolve a new handle if the entity still exists. An entity generated by `Project::Build` without
`SceneId` has no persisted identity. `ScopeId` names a logical scene scope and is separate from both.

Once the session has a live World again, call `ProjectSession::GetWorld()` and visit authored
entities with `World::Each<SceneId>`. The callback receives the current `Entity` and a `SceneId&`.
Compare `SceneId::value` to the persisted ID and keep the matching `Entity` by value. If no ID
matches, clear the cached handle and treat the entity as absent. C API hosts call
[`pixie_entity_find(session, id, &entity)`](../capi/REFERENCE.md#entities-and-fields) and use the
returned handle on `PIXIE_OK`. `PIXIE_ERROR_NOT_FOUND` means the ID is absent.

`Entity::Get<T>()` requires a live entity with `T`. Use `Has<T>()` for presence and `TryGet<T>()`
for an optional borrowed value. `Add<T>()` replaces an existing component and returns a reference
for stored types. Empty tags have no instances. `World::Each` and `Registry` expose live storage.
Use `World::Defer` when edits would invalidate iterated storage.

## The step

`World::Step(delta, input)` advances the World by `delta` seconds:

1. Refresh attached world poses and capture previous local poses. Run `PreUpdate` systems in
   registration order. The built-in system comes first and copies each `Transform2D` into
   `PreviousTransform2D`. The scene movement service, when installed, synchronizes here.
2. Visit Behaviour classes in first-registration order and each class’s instances in storage
   order. On first visit call `Start`, then deliver eligible device events, then call `Update`.
   The class count is captured after PreUpdate. A class first registered during Behaviour dispatch
   begins updating on the next tick.
3. Refresh attached poses, then run `Physics` systems in registration order. The built-in integrator
   comes first. It applies `linear += acceleration * delta`, then `position += linear * delta` and
   `rotation += angular * delta` (semi-implicit Euler). Entities with `CharacterMotor2D` or
   `RigidBody2D` are excluded from both passes. An installed scene movement service refreshes
   geometry again here and owns body and motor movement.
4. Refresh attached poses, then run `PostUpdate` systems in registration order. Systems such as
   the particle step can consume the completed movement.
5. Clear `IsStepping()`. Apply queued destructions and then deferred actions, each in request order.
   Refresh attached poses, advance camera follow from the completed positions, then advance
   the step count and elapsed time.

Each system and Behaviour receives the World's `FrameTime`: `delta`, `elapsed` (the World's
simulated seconds before this step), and `index` (the World's step count before this step); `alpha`
is 0. `Steps()` and `Elapsed()` report the totals. The World's time is its own: two Worlds, or a
paused one, keep separate clocks.

## Behaviours

- A Behaviour derives from `Behaviour` and overrides any of `Start`, `Update(time, input)`,
  `Stop`, and the optional device callbacks in the [entity input contract](../../entity-input-and-code-components.md#device-contract). `Self()` is its entity; `GetWorld()` its World.
- `Entity::AddBehaviour<T>(args...)` binds `Self()` and registers the class with the World.
  It replaces an existing `T` through the registry’s replacement path. Remove a started instance
  explicitly when its `Stop` hook must run before adding a new instance.
- Device callbacks are delivered per Behaviour in host event order between `Start` and `Update`.
  They require the matching enabled `KeyboardControl` or `MouseControl` on `Self()` and check
  the control again for each event. Polling reads the final tick state. Borrow event and input
  references only for the callback.
- `Stop` runs once, if `Start` ran, when the Behaviour leaves: removed with `Remove<T>()`, its
  entity destroyed, or the World destroyed. At World destruction, Behaviours stop class by class
  before any other component is removed, so `Stop` can still read its entity.
- `Update` should write only its own entity's components and read the rest. Shared results come
  from systems; that keeps a step independent of update order.
- Behaviours move when their storage grows or shrinks. Keep `Entity` handles, not pointers or
  references to Behaviours or components, across steps.

## Structural changes and destruction

- `World::Destroy(entity)` and `Entity::Destroy()` take effect at the end of the step when called
  during one, and immediately otherwise. Until then the entity stays alive and readable.
- Creating entities, or adding and removing components, while a step runs may move storage that a
  system or a Behaviour class is iterating. Do it through `World::Defer(action)`, which runs
  `action` after queued destruction (immediately outside the simulation phases). Nested calls to
  `Defer` from an action run immediately. `Step` itself remains non-reentrant until it returns.
- `Entity::Add<T>` replaces an existing `T`. A removed entity can still be identified as dead with
  `IsAlive()` while its World lives. See [handle lifetime](#entity-identity-and-lifetime).

## Built-in components

- `Transform2D`: `position` (`pxPoint`, world units), `rotation` (radians, from +X toward +Y, so
  clockwise on screen, since Y points down), `scale` (`pxVec2`, defaults to `{1, 1}`). Attached
  children expose their evaluated world pose here. Edit their local pose through [parenting](#2d-parenting).
- `PreviousTransform2D`: added with every `Transform2D` and refreshed at each step's start;
  `World::ResetInterpolation(entity)` makes it equal the current transform, so a jump is not
  drawn as motion.
- `Velocity2D`: `linear` (`pxVec2`, units per second) and `angular` (radians per second).
- `Acceleration2D`: `linear` (`pxVec2`, units per second squared). It persists until changed; a
  steering Behaviour overwrites it every step.
- `Shape`: a `ShapeKind`, a half extent `size` before the transform's scale, and a `pxColorRgba`.
- `Sprite`: an image drawn at the transform (see [Sprites](#sprites)): `image` (a PNG's path,
  relative to the project folder, with `/`), `region` (`pxRect` in image pixels; empty for the
  whole image), `pivot` (`pxVec2`, 0 to 1 within the drawn rectangle, (0.5, 0.5) by default),
  `color` (a tint), `layer` (`int`), and `filter` (`SpriteFilter`: `Smooth` or `Pixel`).
- `Text`: text in the scene (see [Text in the scene](#text-in-the-scene)): `text` (UTF-8), `font`
  (a `.ttf`'s path, a text field of asset kind `ttf`), `size` (the em size in world units), `color`,
  `align` (`TextAlign`: `Left`, `Center`, `Right`), `pivot` (0 to 1 over its block, (0.5, 0.5) by
  default), and `layer`.
- `Path`: a line (see [Paths](#paths)): `points` (a point list in the entity's space), `width`
  (world units, not scaled), `cornerRadius`, `color`, `fillColor`, and `fill` (0 to 1).
- `Shape`, `Sprite`, `Text`, and `Path` also have `visible` (`bool`, `true` by default): a hidden one
  is neither drawn nor picked, keeps its place, and is saved, as a game hides what it shows only at
  some zoom.
- `Name`: a string, added by `World::Create(name)` when the name is not empty.

## Order independence and neighbours

A step's result does not depend on the order Behaviours run in when each Behaviour writes only its
own components and reads others' state that no Behaviour writes during the step. The runtime is
shaped for that: positions and velocities change in `Physics` and `PostUpdate`, and a steering Behaviour
writes its `Acceleration2D`.

Neighbour queries read a snapshot. `SpatialGrid` is a uniform grid of square cells whose occupied
cells are found through a hash table sized to the items, so it has no bounds. Fill it with `Clear`,
`Add`, and `Build`; `ForEachWithin(center, radius, fn)` then calls `fn(id, position,
distanceSquared)` once for each item within `radius`, the boundary included. A cell size near the
usual query radius keeps queries cheap. `AddSpatialIndex<Member>(world, owner, cellSize)` gives
`owner` a `SpatialGrid` component and adds a `PreUpdate` system that refills it, at the start of
every step, from each entity with a `Transform2D` and a `Member` component.

## Particles

Particles are not entities. A `ParticleSystem` component owns a contiguous `std::vector` of
`Particle`, up to `capacity`, with its draw `style` and its affectors; it is move-only, since it
owns its affectors. A `Particle` is 40 bytes, declared by the engine library, whose
`ParticleRenderer` reads it as its vertex format: position, previous position, velocity, age and
lifetime in float, then its look: an RGBA8 `color`, its radius as a 16-bit half float (`ToHalf`,
`FromHalf`; `Size()` reads it), a flags byte with its shape in the low two bits (`Shape()`) and a
dynamic bit reserved for later, and a spare byte. A particle is born complete, through
`MakeParticle`, and keeps its look for life. Shapes are `Disc`, `Square`, `Ring`, a hollow disc,
and `Streak`, stretched behind the particle along its velocity over `kStreakSeconds`, 0.05 s.

`Emit` adds one particle directly, with the system's look, or with a color, size and shape given,
and fails while the pool is full. The style's `color`, `size` and `shape` are the system's default
look, which a new particle takes unless its spawner has its own, so changing them does not repaint
the particles already alive; `additive`, `fade` and `minPixels` apply to the whole pool. A scene
saves the system's `capacity` and its style; its particles and the affectors added in code are not
saved, while the affectors described as components (below) are.

A `ParticleSpawner` is a component on an entity of its own, with a `Transform2D`, that feeds the
system named by its `system` field; several spawners may feed one system, and a spawner whose
`system` is none emits nothing. It emits `rate` particles per second that live `lifetime` seconds
(0 is forever), at a speed in `[speedMin, speedMax]`:

- `shape` (`EmissionShape`) is where a particle starts, around the spawner and turned with its
  rotation: `Point`; `Circle`, anywhere inside a disc of `radius`; `Ring`, on a circle of `radius`;
  `Rectangle`, anywhere inside half extents `size`; `Segment`, anywhere from the spawner to the
  offset `segmentEnd`.
- `directionMode` (`DirectionMode`) is the angle the direction is measured from: `Fixed`, the
  spawner's rotation; `ShapeNormal`, outward from the shape where the particle starts (radial for a
  point, a circle, or a ring; the nearest edge's normal for a rectangle; the segment's left normal,
  +90 degrees); `TowardTarget`, toward the `target` entity's `Transform2D` (the rotation without
  one).
- With `ownLook`, its particles take its `particleColor`, `particleSize` (radius in world units)
  and `particleShape`; otherwise their system's look. Spawners of different looks can feed one
  system, drawn together in one call.
- `jitter`, in world units, scatters each start around the point the shape chose: a Gaussian
  offset with most particles (about 86%) within that distance; 0 keeps the shape's point.
- The particle leaves at that angle plus `direction`, within a cone `spread` wide. Angles are in
  radians.
- Each particle emitted in a step has its own moment within the step, when its share of `rate`
  came due: it is born at its start point then, so by the end of the step it has moved, and aged,
  only for the part of the step it lived, and its `previous` is its birth point. A fast stream
  therefore comes out evenly spaced instead of a stack per step; with `jitter`, a high rate does
  not start particles on top of each other, which an interaction would push apart all at once.

`AddParticleStep(world)` installs the `particles.step` system once per World (later calls do
nothing). Every World a `ProjectSession` builds gets it, after the project's `Build`, so a scene's
systems and spawners run without project code, in the editor's Play and in the player; a project
that adds it itself, earlier among its own systems, keeps that place. The system runs in `PostUpdate`, after the World's
integration, so spawners and attractors are where the step left them. For each system, in turn:

1. every particle's `previous` becomes its `position` and its age grows by the step; a particle
   past a non-zero lifetime leaves the pool, and the last particle takes its place, so pool order
   is not stable;
2. every spawner that feeds the system emits what it owes for the step, in storage order, while
   the pool is below `capacity` (a spawner that meets a full pool drops the rest of its step);
3. the enabled affectors run, in the order added; then the particles an affector killed
   (`KillParticle`, which marks the particle as past its lifetime) leave the pool, so they are not
   drawn again;
4. every particle moves by its velocity.

A `ParticleAffector` is the particles' counterpart of a Behaviour: a class whose
`Apply(world, system, particles, time)` receives the whole pool. Affectors should change
velocities and read positions, which none of them changes, so their result does not depend on
particle order. The runtime provides two:

- `AttractorAffector`: every entity with a `Transform2D` and an `Attractor` pulls each particle
  with `strength * offset / (distance^2 + softening^2)^(3/2)`, ignoring particles beyond a
  non-zero `reach`. A circular orbit at distance `r` has speed `sqrt(strength / r)`. The
  attractor's `size` is its body's radius, times the transform's larger scale; it does not change
  the pull. With `killOnContact`, a particle that comes within the body is removed.
- `InteractionAffector`: particles closer than `radius` push each other apart with
  `stiffness * overlap`, and `damping` pulls their velocities together while in contact. It builds
  a `SpatialGrid` over the pool every step (the grid's ids are then pool indices: grid ids are
  opaque 32-bit values), computes every change from the state before it, then applies them all.

Both are also scene components, for a project without code: on the entity that has the
`ParticleSystem`, `ParticleAttraction` (`enabled`, and `scale`, which multiplies every attractor's
strength for this pool: 1 is the attractor's own, 0 nothing, negative pushes away) and
`ParticleInteraction` (`enabled`, `radius`, `stiffness`, `damping`). The particle step applies them
after the affectors added in code, attraction before interaction, keeping their working buffers in
the registry's context, out of the scene. Add component accepts them only on an entity with a
`ParticleSystem`. A system with neither component and no affector in code is pulled by nothing:
attractors act on the systems that ask for them.

`DrawParticles(world, renderer, camera, alpha)` draws every pool with its `style`, interpolated on
the GPU.

### Native dynamic particles

ParticleSpawner.dynamic or ParticleSystem.EmitDynamic chooses the dynamic bit
at birth without changing the 40-byte layout. ParticlePhysics2D on the receiving
pool enables shared-world gravity and bounded circle-sweep bounce/friction for
that subset; static particles make no collider queries. The native scene physics
step precedes particles; no particle body or second world step is created.
Newborn dynamic particles integrate only their lived fraction, preserving their
birth previous position. Collider material and point velocity participate in
response. See [algorithm, telemetry and limits](../../particle-dynamics.md) and
[the playable sparks room](../../../samples/sparks/README.md). Per-particle
profiles/streams and character-capsule particle obstacles remain later work.

## Picking

`Picking.hpp` finds things by where they are, for a tool's selection. Only entities with a
`Transform2D` and a visible `Shape`, `Sprite`, `Text`, or `Path` can be picked: what is drawn can be
clicked. A shape covers `PickRadius`, its larger half extent times the transform's larger scale; a
sprite covers its rectangle and a text its block of lines, turned with the entity; a path covers the
points within half its width of its line. `PickAt(world, point, tolerance, sprites, fonts)` returns
what is drawn on top at the point, widened by `tolerance`: a shape, nearest center first; else a
sprite (when `sprites`, a `SpriteImages`, gives the images' sizes) or a text (when `fonts` measures
it) of a layer of 0 or more, the last drawn; else a path, the newest; else a sprite or a text of a
negative layer; else `entt::null`. That is the reverse of the drawing order. `PickIn(world, box)`
lists the entities with a shape, a sprite, or a text whose position lies in the box, and
those with a path whose whole line does, oldest first. Particles are not entities:
`RemoveParticleAt(world, point, radius)` removes the particle nearest the point within the radius,
from whichever pool holds it, at once. Positions are the current ones, in world units.

## Reflection

`ComponentTypes` lists the component types a tool may inspect and edit, each a
`ComponentDescriptor`: a name, the EnTT type hash, its fields, a version (1 unless `Version(n)`
sets it; saved with every instance in a scene), a `find` function that returns the component of an
entity or null (null for a destroyed entity too), an `add` function that returns the component,
added with its defaults when the entity has none (a Behaviour is added as `AddBehaviour` adds it;
null for a type that is not default-constructible, and the result is null for a destroyed entity),
and a `remove` function. `add` and `remove` are not for use during a step.

`AddData<T>(name)` is a separate declarative v2 import contract. `T` must be trivial,
trivially default-constructible, standard-layout and not a union. Its restricted builder
accepts direct scalar member fields: bool, float/double and integers/enums up to32 bits.
It does not expose upgrades, Behaviours, entity references, lists or arbitrary callbacks.
Builders can only be obtained from the catalog; callers cannot bind a C++ type to an
arbitrary descriptor index. They are construction-time objects and must not survive catalog
replacement. Registrations involving AddData reject duplicate component names/native type IDs
in either order; unrelated ordinary Add behavior is unchanged. Data fields reject duplicate
names, repeated direct members and reserved name `v` before appending. Named enum labels must
be nonempty and unique, so serialization cannot resolve two values through the same label.
Checked adapters refuse nonfinite values, native-range overflow
and fractional integer writes before assignment; reads are checked before serialization.
The existing warning/default rules for malformed field shapes still apply. Ordinary `Add`
keeps its legacy adapters and does not grant project types v2 admission. Unknown payload
remains opaque. This contract does not sandbox arbitrary native registry hooks.

`CanAdd(check)` optionally registers a native authoring admission reason. The descriptor's
`AdditionError(world, entity)` returns empty for an allowed or existing component, and a
reason for a missing default, dead entity or rejected combination. `Singleton()` marks types
that tools must not add to multiple entities. The C API enforces admission; scene loading
and direct `Entity::Add` remain permissive so invalid legacy data can be diagnosed/repaired.
Physics descriptors reject competing motor/body/collider owners and duplicate world settings.

A type is described in code, once:

```cpp
types.Add<Transform2D>("Transform2D")
    .Field<&Transform2D::position>("position")
    .Field<&Transform2D::rotation>("rotation");
```

A field may reach one level into a member: `Field<&ParticleSystem::style, &ParticleStyle::color>("color")`
reads and writes the member's field as the component's own, for values only (numbers, booleans,
enums, points, vectors, rectangles, colors, and entities), so a struct declared where no reflection
is available, such as the engine library's `ParticleStyle`, is described without copying it.

`std::vector<ComponentRecord<T>>` fields reflect as RecordList, where T is a
default-constructible registered descriptor type. `.ValueType()` registers record
metadata without permitting independent ECS authoring: add is null, admission
rejects it, and root scene encoding omits native ECS instances of that value type.
An imported root value component is retained as unavailable data by the normal
scene compatibility path. Record encoding/decoding still uses its full metadata.
The record owns its value and
unknown saved fields together, so removal/copying keeps compatibility data attached
to the correct item. The descriptor exposes count/item access, insertion/removal
and transactional list replacement. Lists contain at most 256 records; serialization
supports nesting through eight levels. Malformed lists remain at their defaults with
a warning rather than applying a partial list. Item unknown fields and future item
version tags survive round trips. Root scene/snapshot identity/reference rules apply.

CompoundCollider2D uses this facility for Collider2D records on one entity. It
replaces a single Collider2D and supplies one static or explicitly configured
RigidBody2D body, with per-shape material/filter/local pose and separate hit identities.
MovementOutlines2D returns all valid authoring outlines; the legacy singular function
returns the first. See the [workflow](../../editor-movement.md#compound-bodies).

Each `FieldDescriptor` has a name, a `FieldKind` deduced from the member's type (`bool`, other
integers, `float`, `double`, an enum, `pxPoint`, `pxVec2`, `pxRect`, `pxColorRgba`, `entt::entity`,
`std::string`, point lists and registered record lists; unsupported types do not compile), optional names for an enum's values 0, 1, ..., and
`read` and `write` functions that move the value in and out of a component instance as a
`FieldValue` (four doubles; the kind says which are used). Colors are clamped to 0 to 255 and
rounded when written. Three kinds are not a `FieldValue`: a `std::string` member is a `Text` field,
with `readText` and `writeText`, and a `std::vector<pxPoint>` member is a `PointList` field, with
`readPoints` and `writePoints`, and record lists use their record callbacks; their scalar `read` and `write` are null.

`ProjectSession` calls `DescribeRuntimeComponents` before the project’s `Describe`. The
catalog supplies authored field kinds, accessors, versions and metadata to the scene codec and
[C API](../capi/REFERENCE.md). The Editor’s `InspectorFactory` consumes the C descriptors and
uses its `ComponentHandle` for instance reads and edits. Registration exposes a type to these
routes. Attaching an unregistered type through `Entity::Add` only adds native ECS data.

Each field also carries a `FieldMetadata`: how a tool shows and edits it, in the vocabulary of
PixieInspector's node options. Builder calls chained after a `Field` set it for that field:
`Label`, `Tooltip`, `Help`, `Order` (by default the declaration position), `ReadOnly`, `Editor`
(`FieldEditor`: Auto, Number, Slider, Toggle, Choice, Color, Arc, LayerMask, LayerNames), `Range(min, max, step)`,
`Scrub(perPixel, axis)`, `Unit(suffix, factor, offset)` (shown = held * factor + offset),
`Degrees(suffix)` (radians shown in degrees), `Arc(spread)` (this angle is the center of an
arc whose width is the sibling field `spread`), `References(type)` (for an entity field, the
component type an entity needs to be a valid choice; for LayerMask, its scene name configuration), and `Asset(extension)` (for a text field, the
kind of file it names, such as `"png"`; the path is relative to the project folder). Range, step, and scrub are in the displayed unit.
The registry is the single source of this metadata
([`ROADMAP.md`](../../../ROADMAP.md#active-guardrails)): the C API exports it and the editor builds
its inspectors from it, so nothing about a field is written twice. Every field of the runtime and of
the three anchors carries a tooltip. Fields are reached
through accessor functions generated from member pointers rather than byte offsets, so a
component need not be standard layout. Empty tag types cannot be described.

`Derived()` and `RuntimeOnly()` keep a field visible to tools and read-only.
Scene and fragment writers omit both categories, including fields inside a
record. Readers ignore values for those known fields in older files.
`ReadOnly()` alone retains authored storage.

A project can lock an existing field for a specific entity through
`IsAuthoringFieldLocked`. `RefreshAuthoringPreview` updates generated
geometry after authored edits, before the next Edit render, save or Play.
`AuthoringCircle` can supply a read-only world-space circle for a selected
entity. These hooks default to no project-specific policy or preview.

A type marked with `Scenario()` holds a scenario: the values a scene is built from rather than live
state. A tool offers to rebuild the scene after editing one.

`DescribeRuntimeComponents` describes `Transform2D`, `Velocity2D`, `Acceleration2D`, `Shape`,
`Sprite` (its `image` a text field naming a PNG), `Path` (its `points` a point list), `Attractor`, `ParticleSystem` (its capacity and draw style), `ParticleAttraction`, `ParticleInteraction`, and
`ParticleSpawner`. The C API and scenes read and
write fields only through these descriptors.

`ComponentBuilder::Source(projectRelativeCppPath)` declares user implementation provenance;
engine-owned types have no source association. See [component authoring](../../entity-input-and-code-components.md#create-and-edit-a-component)
for registry ownership, preserving generation and Open code.

A Behaviour can be described like any component (`types.Add<Spinner>("Spinner").Field<...>`); it is
then saved in scenes and added back as a Behaviour.

## 2D parenting

`SetParent2D` attaches an entity to a live entity in the same
World and scope. Both need `Transform2D`. The default `KeepWorld` preserves
the evaluated pose. `KeepLocal` preserves the child's authored local pose and
uses its current world pose as local on first attachment. Pass an empty parent
to detach. `Parent2D` and `Children2D` expose live links. Direct children are
returned in live entity-handle order. `SetParents2D` reparents the roots of
the selection as one operation. Selected descendants retain their existing
links beneath selected ancestors. A failure rejects the whole batch.

`LocalTransform2D` reads the authoritative pose. `SetLocalTransform2D` edits
it and refreshes evaluated world poses immediately. `SetWorldTransform2D`
converts a world-space edit into local space for an attached entity. Structural and pose
edits run between steps, including through `World::Defer`. An empty error
string means success. Rejection preserves the graph and poses. Parents require
finite transforms and positive uniform scale. An attached child cannot carry `Velocity2D`,
`Acceleration2D`, `RigidBody2D`, `CharacterMotor2D`, `Collider2D` or `CompoundCollider2D`.
For example, put a collider or motor and `Transform2D` on the root and attach a visual child
with `Transform2D` and `Sprite`. Create both in the same scope. For authored links, assign both
scene IDs before attaching in an unscoped World.

The attached entity's `Transform2D` is the evaluated world pose. An explicit
local-pose edit is the supported write route. The World refreshes attached
poses before PreUpdate, before Physics, before PostUpdate and after deferred
work. It detects a direct write to a child's world pose and reports an error
before replacing it. Scope changes that would separate linked entities are
refused. Destroying a parent detaches surviving direct children with their
world poses preserved. Their own branches stay attached to them.

`InterpolatedTransform2D` samples the root and local poses before composing
them for rendering and viewport bounds. Reparent, detach and
`World::ResetInterpolation` reset the affected branch. Assign a scene ID to
an authored child and its authored parent before attachment. Runtime-only
children remain transient. Authored links use the version 3 scene family
described below. The Editor authoring contract is in
[Proposal 023](../../proposals/native-entity-parenting.md).

## Scenes

A scene is the document saved to disk; the World is the live instance built from it
([`ROADMAP.md`](../../../ROADMAP.md#active-guardrails)). An entity belongs to the scene when it has
a `SceneId`: a random 64-bit ID, never 0, that stays the same through saving and loading.
`AddToScene(entity)` gives an entity one if it has none and returns it. `NewSceneId()` uses a
separate generator and leaves the World’s `Random` alone. Entities without a `SceneId`, such as
those project code generates from a count, are transient. Replace an ID through `Entity::Add<SceneId>`
so the lookup index is notified. See [handle lifetime](#entity-identity-and-lifetime) for reconstruction.

`SceneEntityWith<T>(world, name, value)` is how a project's `Build` finds what its scene holds: an
entity with a `T`, or, when there is none (no scene was loaded, or it lacks one), a new scene entity
named `name` with `value`, which a save then keeps. The samples find their scenario and controls
this way, so they build the same World with and without a scene.

`WriteScene(world, types)` returns the scene as JSON text; `ReadScene(world, types, text)` adds its
entities to a World and returns a `SceneReport` (`ok`, `error`, and `warnings`).
`SaveSceneFile` writes through a temporary file beside the target (`<file>.saving`) and then
replaces it, so a failed save leaves the old file; `LoadSceneFile` reads one. Reading is not
allowed during a step.

Scene and project saves share a runtime-private destination-version check after admitted
serialization. A v2 candidate cannot replace an existing v1 scene: explicit
`ConvertSceneFileV1ToV2` conversion must first preserve the recoverable backup. An already-v2
file and a new destination remain writable for v2 output. For a v2 save, an unreadable, malformed or
unsupported destination envelope is refused before writing the staged payload.
The public `SaveSceneFile(World, ComponentTypes, path)` retains v2 component admission
through `WriteScene`. Generic `SaveTextFile` remains a lower-level text operation.

Writers reserve `<file>.saving` by exclusive creation. The reservation covers inspection,
staging and replacement across cooperating processes, including v1 conversion. A failed
writer removes only its own staging file. If a previous run left one behind, preserve
it and confirm that no writer is active before moving it aside. A previous version's
`.converting` file also blocks conversion.

`ProjectSession` keeps the exact bytes read when opening or selecting the Edit destination.
Only a successful save or conversion advances this reference. Restoring a snapshot,
resetting, playing or stopping cannot authorize overwriting a newer file. A missing or
changed file causes a conflict even for a clean save. A refusal leaves the pending
edits and saved reference available for recovery. Preserve the pending snapshot before
reopening and reconciling the versions. Retrying with the original file restored works.
Standalone file helpers have no session revision. Tools that ignore the reservation
can still race the final comparison and rename. See the [save regressions](../../../tests/runtime/SceneSaveTests.cpp).

Legacy version 1 example (`kSceneFormat` identifies the format; `kSceneVersion` is 3):

```json
{
  "format": "pixie-scene",
  "version": 1,
  "seed": 1,
  "entities": [
    {
      "id": "e1749eb32e65f035",
      "name": "pool",
      "components": {
        "Transform2D": {"v": 1, "position": [12.5, -3.0], "rotation": 0.75, "scale": [2.0, 0.5]},
        "ParticleSystem": {"v": 1, "capacity": 5000}
      }
    }
  ]
}
```

- `seed` is the World's seed; reading a scene reseeds the World's `Random` with it.
- `entities` lists the scene's entities oldest first, each with its `id` (16 hexadecimal digits;
  reading accepts 1 to 16), its `name` when it has a non-empty `Name`, and its `components` by type
  name, in the order of `ComponentTypes`. Version 1 has a flat authored entity list. The
  recognized parent key is `parent2D` in [version 3](#version-3-parenting-scenes). An opaque
  `parent` key remains ordinary compatibility data.
- Each component holds its descriptor's version as `v`, then its fields in declaration order. A
  bool is `true` or `false`; an integer, float, or double is a number (a float as the shortest
  decimal that reads back as the same float); an enum is the name of its value (a number when it
  has none); a point or a vector is `[x, y]`; a rectangle is `[x, y, width, height]`; a color is
  `[red, green, blue, alpha]`; an entity is the referenced entity's `id`, or `null` for none or
  for an entity outside the scene (which also adds a warning); text is a JSON string; a point list
  is an array of `[x, y]` pairs.
- Arrays of plain values stay on one line; everything else is indented by two spaces.

Reading checks the format, supported version, list and every ID before adding entities. Structural
admission requires present IDs that are unique in the document and absent from the destination.
A missing or invalid seed warns and leaves the World’s seed in use. Version 1 then applies its
legacy callbacks directly. Versions 2 and 3 attempt restoration on application failure and report
rollback failure if restoration fails. Arbitrary effects from native callbacks or registry hooks
can escape this restoration. Then, per value:

- A field missing from the file keeps its default; a value of the wrong type, an unknown enum name,
  or a reference to an ID that is not in the file adds a warning and keeps the default.
- A component saved at a newer `v` than the descriptor's is read field by field, with a warning.
- A component saved at an older `v` is read field by field and then passed to the descriptor's
  upgrade, when it has one (`.Upgrade<&Convert>()`): it receives the saved fields this version
  no longer knows that are numbers or arrays of up to four numbers, and removes those it converts,
  so they are not also written back. Unconverted fields stay kept as below. CharacterMotor2D
  version 1 converts its `gravity` acceleration this way.
- Nothing the build does not know is lost: unknown components, unknown fields of known
  components, unknown keys of an entity (such as `parent`), and unknown keys of the document are
  kept, and written back unchanged by the next `WriteScene` of that World. A component that cannot
  be added (not default-constructible, or not an object in the file) is kept the same way.

Particle pools' contents, affectors, systems, and anything else without a descriptor are not
saved; project code builds them.

### Scene families

| Version | Authored contract | Save behavior |
|---|---|---|
| 1 | Flat entity inventory and legacy descriptor callbacks. | Default for a new World with no authored links. |
| 2 | Flat inventory with logical `ScopeId` membership, scope gravity and optional canonical presentation. Known components must be engine-audited or admitted by `AddData`; opaque unknown data round-trips. | Explicit backed-up v1-to-v2 conversion before overwriting a v1 file. Ordinary saves of a loaded v2 World write v2. |
| 3 | Flat inventory with authored parent links and child-local transforms. Uses legacy descriptor admission in an unscoped World. | Written when authored links exist, and retained once loaded as v3. Use a new destination to cross the v3 boundary. |

A runtime-only child can use parenting within a single scope without persisting its link or
changing the file version. A v2 authored entity cannot carry a parent link. Existing v1 and v2
scenes can continue without conversion when their authored data stays in the current family.
`SceneFormatVersion(world)` reports the loaded metadata (v1 when absent). `WriteScene` can select
v3 output while the live World still reports v1.

### Version 3 parenting scenes

A version 3 scene uses the version 1 component admission rules and the same
flat entity inventory. An attached entity has `parent2D` with its parent's
stable scene ID. Its `Transform2D` position, rotation and scale are its local
pose. Roots store their world pose. The loader resolves links after all
entities are constructed, independent of document order. Missing parents,
cycles and incomplete poses fail admission. World and Scene scope catalogs
and canonical presentation stay in the version 2 family.

The writer selects version 3 for authored parenting and retains it after a
version 3 scene is loaded. Saving across this version boundary requires a new
destination. Existing files keep their version on a normal save. An older
reader rejects version 3 before interpreting child transforms. A version 3
fragment remaps a parent copied in the same set. An external parent must be
present in the destination by stable ID. The fragment reader refuses a
missing parent.

### Entity snapshots

`WriteEntities(world, types, entities)` writes some scene entities apart from their scene, for a
tool that brings them back or copies them: a document of the scene's form, with format
`pixie-entities` (`kEntitiesFormat`), the scene's version, and only the list of entities, in the
order given, each written as a scene writes it. An `Entity` field holds its target's scene ID,
whether the target is in the set or not. An entity that is gone or has no `SceneId` is left out,
with a warning.

`ReadEntities(world, types, text, ids)` adds such a set to a World and returns an `EntitiesReport`:
a `SceneReport` with the entities added, in the document's order. `SceneIds::Keep` gives them the
IDs written, none of which may be in the World (bringing back entities that were destroyed);
`SceneIds::New` gives them new IDs (a copy), and then an `Entity` field that named an entity of the
set names its copy, while one that named another entity keeps naming it, if it is in the World.
An invalid envelope or a colliding ID in Keep mode fails structural admission before insertion.
The fragment follows its scene family's application and rollback rules. Unknown data is kept.
The fragment leaves the World's seed alone. Call between steps.

A read costs what its document holds, not the World's size, so a game can read many small sets,
such as one per chip, into a large World. The World keeps its scene entities by scene ID in its
registry's context, built by the first `ReadScene` or `ReadEntities` and kept current from then on
as `SceneId`s are added, replaced (through `Entity::Add`), and removed, with their entities or alone.
A replaced ID, or one removed while another entity holds the same ID, makes the next read find them
all again, once. A `SceneId` is never changed in place.

A set can carry metadata: `WriteEntities(world, types, entities, meta)` takes a JSON object as text
and writes it as `meta`, after the format and the version and before the entities, for what a game
keeps about a saved set, such as a template's name. Meta that is not a JSON object is left out, with
a warning. `ReadEntities` returns it in `EntitiesReport::meta`, as compact JSON text (empty when
there is none), and `ReadFragmentMeta(text)` reads it alone, with the number of entities
(`FragmentMeta::entityCount`), building nothing, so a list of saved sets shows their names and sizes
quickly. A `meta` that is not an object is ignored with a warning; a document that is not a set of
entities fails as `ReadEntities` fails.

`ValidateEntities(world, types, text, ids, replacing)` performs the same structural
preparation without installing an index, generating IDs or invoking component callbacks.
Replacement Scene IDs are excluded logically from collisions and settings authorities
in Keep mode. A copy uses New mode with no exclusions. When no replacement is requested,
a current index may be read without changing it; otherwise validation scans const storage.
This preserves legacy field warning/default semantics. Success does not guarantee that
destruction, construction, field writers or external hooks will succeed during application.

### A game's own files

`UserDataFolder(projectName)` is the folder for a game's own files, such as its player's saves
(`SaveSceneFile`, `WriteEntities`), made on first use: `%APPDATA%/<project>/` on Windows (the
Roaming AppData known folder), `$XDG_DATA_HOME/<project>/` elsewhere, or `~/.local/share/<project>/`
without it. The environment variable `PIXIE_USER_DATA`, when it names a folder, replaces those
roots; tests set it so they never touch the real one. The name is made a folder name by
`UserDataFolderName`: characters Windows refuses in a file name (`<>:"/\|?*` and control characters)
become `_`, and trailing dots and spaces are dropped. An empty path, after logging why, means the
name leaves no folder name or the folder cannot be made.

## Projects and sessions

A `Project` is a game as the engine sees it: `Name`, `Background` (the clear color), `Describe`
(its own component types), `Build` (fills a new World; the camera's viewport is set), `Capture`
(before the World is rebuilt: read back what the next `Build` starts from, such as an edited
scenario component),
`BeforeStep` (outside the step: copy the host's view and input into the World, react to keys, move
the camera; structural changes are allowed), `SpawnAt` (a tool asks for something at a point, such
as an editor's "Ask the game to create one here" on empty space: a boid in boids and flocks, a particle at rest in
particles; false when the game creates nothing), `DrawOverlay` (shapes drawn over the World), and
`DrawScreen` (the game's interface, in pixels of the view; see [the screen layer](#the-screen-layer)). Every
game library defines `pixie::CreateProject()`, which returns the project with its defaults; one
binary links one game.

A `ProjectSession` owns one project’s live World (seeded from `SessionSettings::seed`, default 1,
then reseeded from a valid authored seed), a
`Camera2D`, the sprite, path, particle, shape, and text renderers, the sprites' images (`Images()`, resolved
against the project folder once one is open, and against the working directory before), the text's
fonts (`GetFonts()`, resolved the same way), an
`Input`, and a `FixedStepper`. `Start(size)`
creates the GL objects and builds the World. `Stop` releases them. Keep the GL context current
for resource operations and call `Stop` before destroying it. The default fixed rate for `Advance`
is 60 Hz (`SessionSettings::updateRate`). `GetWorld()` requires live storage. The returned World,
entity handles, component references and transient movement views expire on replacement or Stop.
Factory-backed publication can replace the Project and descriptor storage as well.

- `Update(delta, input)`: the project's `BeforeStep`, then `World::Step`; it records the step's
  wall time (`LastStepMilliseconds`).
- `Advance(frameDelta)`: for a host that drives the session; runs the fixed steps the frame makes
  due with the session's own `Input`, forgetting presses after each, unless paused.
  `StepOnce` runs one step regardless; `SetPaused` pauses or resumes; `SetTimeScale` makes
  simulated time run faster or slower than wall time (0.01 to 8; the fixed step stays the same, so a
  faster scale runs more steps per frame); ordinary `Reset` lets the project `Capture`, then builds
  the World again with the same seed. A session with a candidate factory skips live `Capture`.
- `Render(alpha)` clears to the project's background and draws sprites of negative layers, then
  paths, then the other sprites, then particles, then shapes, then the overlay, then the project's
  screen layer, into the bound
  framebuffer, after reading again the images whose files
  changed (checked at most every `SpriteImages::kCheckInterval`, half a second); `RenderToTarget()` does it into the session's own
  `RenderTarget`, sized to the viewport, and returns its texture.

### Project folders

A project is a folder that holds one `<Name>.pixie` file, the project file, and its scenes. The
project file is JSON:

```json
{
  "format": "pixie-project",
  "version": 1,
  "name": "My Game",
  "startScene": "scenes/main.scene"
}
```

The project file uses folder-relative paths with forward slashes. `IsProjectRelativePath`
checks path spelling, rejecting absolute paths, colons, backslashes, empty segments and
`.` or `..` segments. This keeps the file independent of the engine location and machine
([`ROADMAP.md`](../../../ROADMAP.md#active-guardrails)). `OpenProjectFolder(folder)`
reads it and fails when the folder holds no `.pixie` file or more than one, when the format or a
newer version does not match, or when the start scene is not such a path; a missing `name` is the
file's own name, and a missing `startScene` is `scenes/main.scene`. Keys it does not know are kept
in `ProjectFile::extras` and written back by `WriteProjectFile`. `CreateProjectFolder(folder)`
makes a new project in a folder that is empty or does not exist yet: the project takes the
folder's name, and gets its project file and a start scene whose one entity, `shape`, is a circle
at the origin.

### Independent destinations

A version 2 project catalog opts into independent destinations. Its ordered
`independentScenes` array contains objects with exactly `id`, `name`, and `path`.
IDs are unique nonzero unsigned 64-bit values, written as 16 lowercase hexadecimal
digits. Names are UTF-8 display labels and can repeat. World has ID 0 and still uses
`startScene`. Each registered path addresses its own project-relative `.scene`
file. IDs, names and paths are catalog data. Renaming a destination keeps its ID
and file. Existing scene payloads retain their v1, v2 or v3 semantics. A legacy
v2 scope and an authored entity Scene ID each belong to their own domains.

Creation and renaming reserve the project's `.pixie.saving` file before rereading the
catalog. Concurrent writers must retry after the reservation is released. This also
keeps an unsuccessful creator from staging a scene under another writer's reservation.
Explicit destination creation publishes the catalog and a new empty v2 scene
payload. Legacy project creation and legacy scope editing keep their existing
formats. In Edit, selecting another destination loads its saved payload after
the host handles pending edits. A failed load keeps the live storage and revision.
Save, snapshots and explicit scene-format conversion address the selected Edit
payload.

Play enters the saved World. Stop restores the retained Edit storage, its unsaved
data and native camera context. Each successful replacement changes the World
revision. Hosts rebind views, gestures and selection using both the destination
and the authored entity ID. Save during independent Play is refused.

Game code includes [ProjectDestination.hpp](../../../runtime/include/pixie/runtime/ProjectDestination.hpp).
`ActiveDestination(world)` identifies the World in a callback or candidate Build.
`RequestDestination(world, id)` queues one request during a live simulation step
or its `BeforeStep`. A second request while it is pending returns Busy. A request
for the current destination returns AlreadyActive when the slot is free. Other
Worlds, candidate Build and calls outside the step return Unavailable. Once
the entire step returns, the session loads and builds the destination and commits
it on success. A refusal leaves the old World and its completed step intact.
`LatestDestinationTransition(world)` exposes the result and a borrowed diagnostic.
The three-argument `RequestDestination(world, id, arrival)` supplies a
project-owned arrival marker to the successful destination Build. This lets
stairs and an elevator enter the same World at different authored positions.
Use `SetDestinationPreloadTargets(world, targets)` in Build to tell the session
which outgoing destinations to read ahead. An empty list disables preloading
for that World. Projects that omit the declaration use adjacent catalog entries.
Reentering a destination reloads its saved data with fresh physics, clock and
triggers. The host clears held game controls after successful publication.

Independent destinations use a fresh Project factory with the cooperative
candidate lifecycle described below. A game can use
`SetDestinationHandoff(world, payload)` during a live step to supply progress for
a pending ordinary request. Each update replaces the previous value, and
`DestinationHandoff(world)` in the candidate Build borrows the latest value.
The handoff is limited to 4 MiB and remains in memory for that request.
Keep registry pointers, entity handles and simulation resources bound to their
World. Build and teardown avoid side effects on the live destination or shared
progress.

### Save slots and checkpoints

Game code includes [Checkpoint.hpp](../../../runtime/include/pixie/runtime/Checkpoint.hpp).
A `Checkpoint` pairs the stable destination ID with up to 4 MiB of game-owned
UTF-8 data. The project chooses which values to record and owns its payload
schema and version. For example, a game can save the player's position, inventory
and puzzle flags.

`WriteCheckpoint(path, checkpoint)` atomically replaces an absolute slot path
in an existing directory, such as one created by `UserDataFolder`, and returns
an empty string on success. `ReadCheckpoint(path)` returns the checkpoint, a
diagnostic for unreadable or invalid data, or an empty result for a missing slot.
Each path identifies a slot. These file functions can also be used in legacy
projects, with restoration handled by the game.

In an independent project, `RequestCheckpoint(world, checkpoint)` queues a
restore from `BeforeStep` or a live step, including a rebuild of the current
destination. During the candidate's `Project::Build`, `CheckpointPayload(world)`
borrows the saved data. Copy or decode the data during that call and report
invalid game data by throwing. The replacement is published only after the
build and movement validation succeed. On failure, the current World remains
active and `LatestDestinationTransition` carries the refusal diagnostic.

### Edit and play

`OpenProject(folder)`, before or after `Start`, opens a project folder in a session; it fails, with
`Error()`, when the project or its start scene cannot be read. From then on the World is built
from a scene: `ReadScene` adds the scene's entities and reseeds the World's `Random` with the
scene's seed, then the project's `Build` adds what is not saved (systems, pools, generated
entities) and may read the scene's entities, such as a scenario. Warnings are logged.

A session with a project has two modes (`SessionMode`):

- `Edit`, where it starts: `Advance`, `StepOnce`, and `Update` run no step and the project's
  `BeforeStep` is not called; `Advance` pans and zooms the camera (`PanAndZoom`: middle button and
  wheel). Edits change the World, which stays the only copy of the state.
- Legacy `Play`: `Play()` writes the scene's entities to memory and builds the World again from them,
  unpaused; `StopPlaying()` builds it again from that copy and returns to `Edit`, so nothing done in
  play stays. The camera is kept across both.

For a legacy project, `Reset` builds the World from the scene's current entities. `Save()` writes the
scene's entities to the start scene's file through the shared private save guard; in `Play`, it writes the ones
`Play` kept. `MarkChanged()` notes an edit, and is ignored outside `Edit`; `HasUnsavedChanges()`
reports it until the next save. `ProjectName()` is the project file's name, or the `Project`'s
without a project. A session without a project always plays, as before.

`RestoreAuthoredScene` prepares an Edit-mode candidate and publishes it only on success.
Failure does not replace session-owned World storage or advance its revision. This does not
roll back arbitrary project code: a Build callback can mutate the published World through
a retained reference, or change external state. Successful publication also destroys the old
World, with its ordinary lifetime effects. The editor's legacy project-restore binding uses
this operation only before live binding subscribers attach. The separate factory-qualified
C API candidate path supports the serial live-edit coordinator and the editor's scope-authoring
controls under factory-qualified admission.

An optional `ProjectSession::ProjectFactory` stages a fresh Project, its descriptors and World
for each Build, including Play/Stop/Reset. Required state must be reconstructed from authored
data; mutable instance state is not copied and Reset does not call live `Capture`. Before a
reconstruction factory is invoked, pure input admission refuses unsupported registered v2 component types.
The new descriptor catalog must exactly match the live catalog's order, identities, field
adapters and metadata, preserving existing numeric history indices. The schema is checked
again after Build; format drift, conflicting settings authorities and unsupported registered
authored components introduced by Build also refuse publication and retain the prior bundle.
Success publishes the
matching bundle using nonthrowing swaps. Both failed-candidate and retired-state teardown
destroy World before descriptors, Project and the factory's retained module lease.

This is a cooperative lifecycle contract, not isolation of arbitrary C++ effects. Factory,
Describe, Build, destruction, registry hooks and captured deleters must stay within candidate
or retired instance state and passed arguments, never mutate published/external state, and
destruction must not throw. Without a factory the prior Project callback semantics remain.
Describe completes schema construction; Build and later callbacks must not retain builders
or alter that catalog afterward.
During candidate authoring the supplied authored document remains authoritative: Build
recreates derived state/runtime entities and must not rewrite authored fields, scopes or
membership. The output guards do not sandbox arbitrary native code or track every raw write.
The development host pins the selected module/factory per session. Explicit
`pixie_game(name CANDIDATE_AUTHORING SOURCES ...)` selects module contract1; absent or
unknown contracts do not admit Scene authoring. C factory exceptions become null results.
The flag does not admit custom components: use the restricted `AddData` contract where
applicable, while unsupported authored components continue to refuse the whole operation.
Low-level snapshot, import and already-v2 save APIs are available; this UI/acceptance gate
is not a blanket prohibition of all v2 writes. A recovered v2 snapshot over a v1 project file
stays unsaved when Save is refused; file bytes and dirty state are retained in Edit and Play.
The current converter requires both the live authored World and source file to be v1. It
does not directly convert an already-v2 recovered World over a v1 file. Preserve that private
handoff, convert the original v1 project before restoring it, then reopen the handoff against
the converted destination. The normal Scene GUI converts before its first new Scene edit.

`World::ValidatePhysicsSettings` checks prospective World physics values and retained scope
gravity without writing them. `ScenePhysicsSettingsEditError2D` also checks the existing
movement service's units restriction after stepping, without installing or synchronizing a
backend. These are authoring admission helpers; they do not activate local body gravity.

The measured `RestoreAuthoredScene` overload reports candidate preparation and publication
milliseconds; publication includes destruction of the replaced World. Its optional movement
validation rejects candidate movement-service errors before publication. Existing Open, Play,
Reset and the original restore overload retain their legacy diagnostic behavior. All warning
formatting/log preparation now precedes the storage swap. Timing alone grants no lifecycle
qualification: the C API's separate factory-provenance gate owns admission to bounded live
candidate editing. Direct ProjectSession callers still control arbitrary project callbacks.

`ProjectSession::Identity()` distinguishes session instances; `WorldRevision()` distinguishes
storage replacements, while `AuthoredRevision()` expires serial prepared edits after supported
authored mutation attempts without replacing storage. `BeginAuthoredMutation()` advances the
latter in an open Edit session and is separate from the legacy dirty flag. C API writers call
it after pure admission and before their mutating callbacks, so a failed callback can expire a
token even without a subsequent `MarkChanged()`. These counters do not track arbitrary native
registry access or provide locks, worker safety, or authority to edit code-project sessions.

`SceneFormatVersion` reads authored metadata without serialization (a World without metadata
uses legacy version1). The `ConvertSceneFileV1ToV2` overload with a string output leaves it
untouched on failure and swaps the validated committed text into it on success, without an
allocation after file replacement. `ProjectSession::ConvertStartSceneToV2` uses that handoff
to update its cached scene text, clear dirty and expire authored tokens while keeping World
storage and handles. It saves current authorship, not only the old file's contents. The exact
original remains in `.v1-backup`; conversion is an explicit file action, not undoable history.

`SceneProject` is a `Project` whose `Build` adds nothing and whose `BeforeStep` pans and zooms: a
project folder without code runs as one, and a game with code can start from it.

`ProjectApp` is the player side: an `App` whose fixed updates call `Update` with `pixie::Run`'s
time and input and whose frames call `Render`. It logs the step cost once per second. With a
project folder open in its session (`OpenProject`, before `Run`), it plays the start scene.

### Projects with code

A project folder gets code of its own from the engine's templates (`templates/project-code/`),
written by `cmake -DPIXIE_PROJECT_DIR=<folder> -P cmake/PixieAddCode.cmake`, which the editor's
Add code runs:

- `CMakeLists.txt`, which includes `${PIXIE_ENGINE_DIR}/cmake/PixieProject.cmake` and calls
  `pixie_game`;
- `src/<Id>Project.hpp` and `.cpp`, where `<Id>` is the project's name as a C++ identifier (its
  letters and digits, each word capitalized: "my game" is `MyGame`): a `SceneProject` that adds
  nothing yet, and `Spinner`, an example Behaviour that turns its entity, declared with its `speed`
  field so the editor can add and edit it.

The script reads the name from the folder's `.pixie` file, and refuses a folder that is not a
project or that already has a `CMakeLists.txt`.

`cmake/PixieProject.cmake`, included after `project()`, adds the engine found at
`PIXIE_ENGINE_DIR` with `add_subdirectory`, and puts every binary of the project in
`<project>/bin/<config>/`. A project never records where the engine is: whoever builds it passes
`PIXIE_ENGINE_DIR`, and the editor passes the engine it runs from. The engine, when it is not the
top-level project, builds neither its samples nor its tests, does not write to its own `bin/`, and
uses its own binary output directory for the shared engine and game targets.

`pixie_game(<name> SOURCES <file>... [INCLUDE_DIRS <dir>...] [PROJECT_DIR <dir>])` (in
`cmake/PixieGame.cmake`) makes three targets: `<name>-game`, a static library with the game's code, which defines
`pixie::CreateProject()` (its public include directories are `INCLUDE_DIRS`, `src/` by default);
`<name>`, its directly linked player; and, with `PIXIE_DEVELOPMENT`,
`<name>-module`, its development-only factory/game module loaded through the shared engine.
The player is the Visual Studio startup project of the calling directory.
Native targets use /MDd in Debug and /MD in Release, matching the shared engine.
`PROJECT_DIR` is for a game built in another tree than its project, such as the engine's samples,
whose players land in the engine's `bin/`: the player opens that folder, and, when the engine's
tests are built, a CTest test `<name>-project` opens the project through the shared engine
with `capi-test --open` and the selected `--module`.

The player's `main` is the engine's (`runtime/player/PlayerMain.cpp`, compiled into each player,
not into the runtime library). It opens the project folder given with `--project`, or else the
folder of `PROJECT_DIR`, or else the first folder above the executable that holds a `.pixie` file, and plays its start scene with
`ProjectApp`, titled with the project's name. It takes the options every player takes
(`pixie/app/RunOptions.hpp` in the App boundary: `--ups`, `--fps`, `--vsync`, `--quit-after`,
`--screenshot`).

### Session audio

`SceneAudio(World&)` borrows the session's `AudioPlayer` during the game update.
The first preload opens the playback device and decodes a project-relative WAV.
A load or device failure returns `false`, so the game can continue. Preload clips
before playback to keep decoding out of interaction and transition paths.

`Play` restarts the specified clip and mixes it with other clips. `Loop` starts
or adjusts a loop while retaining its playback cursor. `SetVolume` controls all
voices in the session. Independent destinations share the same cache and device.
Leaving Play, opening another project or stopping the session releases playback.

## Drawing

`SubmitShapes(world, renderer, alpha)` submits each entity with `Transform2D` and `Shape` to a
`ShapeRenderer`, using `InterpolatedTransform2D` for the requested `alpha`.
For flat entities, position and scale interpolate linearly and rotation takes
the short way around from `PreviousTransform2D`. For attached entities, the
same interpolation is applied in the pose space of each node before composition.
The caller flushes the renderer with its camera. It needs the GL context current, as the renderer
does.

**Only what is on screen.** `SubmitShapes`, `SubmitPaths`, and `SubmitSprites` (with its texts) take
an optional `view`, an area of the World: with one, they submit only what may show in it, in the same
order and the same way as without it; without one, everything, as other callers expect. Each item is
tested by a conservative bound (`Culling.hpp`): a circle around its position that holds a shape, a
sprite (by its image's size), or a text (by `TextBlock`), however it is turned and pivoted; and the
box of a path's points, widened by half its width. So what shows is never skipped, and something just
outside may still be drawn. A session passes `PaddedView(camera, 32)`, its camera's
`VisibleWorld` widened by 32 view pixels on every side. Hidden ones (`visible` false) are skipped
first. Picking does not cull. Particles, and what a project draws itself (its overlay and screen
layer), are not culled by the engine. `ShapeRenderer`, `PathRenderer`, and `SpriteRenderer` count
what waits for their next flush (`PendingCount`).

### Sprites

A `Sprite` draws a PNG, or a region of one, at its entity's transform. One image pixel is one world
unit, times the transform's scale: a sprite has no size of its own, and at zoom 1 it appears at its
file's size. `SpritePixelSize(sprite, images)` is the drawn size before the scale: the region's
when it has one, else the image's, else `SpriteImages::kMissingSize` (64) on both axes. The pivot
places the rectangle around the position, from (0, 0) at its top-left to (1, 1) at its
bottom-right, and the entity turns around it; a negative scale mirrors the sprite.
`SpritePoint(sprite, transform, pixelSize, uv)` turns a point given in the sprite's own units (0
to 1 across the drawn rectangle, Y down, as the logic gates' `gates.json` gives its anchors) into
world units, following rotation and mirroring, and `SpriteLocal` turns a world point back (nothing
for a sprite with no area). `SpriteCorners` gives the rectangle's corners in world units, and
`SpriteContains` tests a point against it. For an atlas-backed sprite, use
`ResolveSpriteGeometry(sprite, images)` with the geometry overloads of these helpers. The overloads
that take an authored `Sprite` and an explicit pixel size use its authored pivot.

`Sprite::material` optionally refers to an entity with `RenderMaterial2D` in the same World.
Its tint multiplies the sprite's RGB and its alpha scales opacity in the color and lighting passes.
`glassHighlight` adds a stylized reflection across the sprite quad, clipped by the texture's alpha.
The default material has a neutral tint and zero highlight. An empty or missing reference uses the
sprite's own appearance. The material leaves sprite dimensions, picking and collision geometry independent.

`SubmitSprites(world, renderer, images, alpha, texts)` submits each entity with a `Transform2D` and
a `Sprite` to a `SpriteRenderer` (in the engine library), interpolated like shapes, and, with
`texts` (a `TextSources`: the fonts, the text renderer, and the camera's zoom), each `Text` too, in
one order (`ForEachDrawnInOrder`: by layer, then the World's order, oldest first, sprites and texts
mixed; an entity with both draws its sprite first). The renderer draws instanced quads by layer,
lower first, and in submission order within a layer, batching consecutive sprites that share a texture and a filter
into one draw call. `Smooth` samples linearly between mipmaps, so a large image drawn small does not
alias; `Pixel` samples the nearest texel. Sprites are drawn under particles and shapes, so a
background never hides them; a layer shared with shapes is not there yet. The renderer can flush the
layers below a value first (`Flush(camera, belowLayer)`), which is how paths come between the
sprites of negative layers and the rest.

`SpriteImages` holds the images by the path a sprite names, resolved against its folder
(`SetFolder`; the working directory when none is set). An image is read when first used, with
`stb_image` (PNG only), into RGBA8 with premultiplied alpha (`DecodePng` in the engine's
`Image.hpp`), and uploaded as a `Texture` with mipmaps when first drawn. `CheckForChanges` reads
again every image whose file changed, appeared, or disappeared, so an image saved by a painting
program shows at once in the editor and the player. An image that cannot be read (no path, a
missing file, not a PNG) is drawn as a magenta checkerboard, and its problem is logged once each
time it is read; `Size` is then empty and `Problem` says why. Reading needs no GL context; textures
do.

#### Sprite atlas contract

`SpriteAtlas::Parse` validates a UTF-8 version 1 descriptor without opening files or using a
graphics context. For example, `assets/actors.atlas.json` can contain this descriptor.

```json
{
  "format": "pixie-sprite-atlas",
  "version": 1,
  "image": "assets/actors.png",
  "imageSize": [256, 128],
  "frames": [
    {
      "id": "1b681986317d465c9f01b3f303ff89fa",
      "name": "Walk 1",
      "rect": [16, 32, 32, 48],
      "pivot": [0.5, 1.0]
    }
  ]
}
```

- Both paths are relative to the project root. Use forward slashes and avoid empty segments,
  `.`, `..` and Windows device names. Keep the path spelling used by the project. The descriptor
  ends in `.atlas.json` and its image ends in `.png`.
- `imageSize` contains positive signed 32-bit pixel dimensions. `rect` contains integer pixel
  coordinates `[x, y, width, height]` from the image's top-left, with Y down and positive dimensions.
  The whole rectangle must fit inside `imageSize`. `pivot` contains two normalized coordinates
  in `[0, 1]` within that rectangle. The resource loader checks the decoded PNG dimensions
  when it opens the image.
- A frame reference is the pair `SpriteAtlasFrameRef{atlas, frameId}`. Generate a nonzero ID
  once per new frame and encode it as 32 lowercase hexadecimal digits. IDs are unique within
  their descriptor. Keep them through renaming, reordering, and repacking. A removed ID must
  never be reused for a different frame. Names are nonempty display text and may repeat. Frame
  order carries no identity. Renaming or moving a descriptor requires updating its path in
  references.
- An empty frame list is valid. `FindFrame` returns a pointer owned by the parsed descriptor,
  or `nullptr` for a missing ID. Keep the original pair when reporting a missing frame so it can
  be repaired. The parser rejects duplicate JSON members and nesting deeper than eight levels.

A scene's `Sprite` component version 2 adds `atlas` and `frameId`, and version 3 adds the optional
`animation` name and `animationFps` override. A missing or zero override uses the clip's rate.
Valid overrides are integers from 1 to 120. Empty atlas fields select the direct `image`, `region`,
and `pivot` fields.
An atlas reference selects a still frame or a named animation from the descriptor. The optional
`animations` array in the v1 descriptor contains entries with a unique `name`, integer `fps`
from 1 to 120, `loop: true`, and a nonempty list of ordered `frameIds` belonging to that atlas.
Frame IDs can repeat to hold the same drawing for multiple steps.

Play and the standalone player advance authored animations from the World's simulation time.
Games can opt individual sprites into [per-entity playback](#per-entity-sprite-playback).
Pausing holds the current frame and a fixed step advances simulation time. Edit mode shows the first
frame. A missing animation name logs a diagnostic and uses the authored `frameId` as a fallback.
Saves and entity snapshots retain the authored reference for repair. Reassign a sprite after
renaming its animation. Scene document versions and older Sprite components remain supported.

`SpriteImages` parses and caches descriptors per project session. Atlas and direct sprites share
the PNG entry and GPU texture when they use the same path. Descriptor and PNG changes are picked up
by the session's existing file polling. If the reference, descriptor, frame or PNG cannot be
resolved, or the decoded dimensions differ from the declaration, the sprite draws a centered
64-pixel checkerboard and logs the problem. Picking and viewport bounds use the same geometry.
Project changes and graphics teardown release the descriptor cache along with the existing
texture lifecycle. Normal maps for atlas-backed sprites use the same normalized UV rectangle and
should use the same layout as the color atlas.

The reflected fields use the existing C API text field contract. Use the matching Engine SDK
when loading atlas-backed scenes in an Editor or player. Rebuild native C++ modules against that
SDK because the `Sprite` and session resource cache layouts changed.

#### Per-entity sprite playback

`PlaySpriteAnimation(entity, clip, mode)` starts the named clip on the
entity's current atlas at its first frame. Pass an empty name to use the
Sprite's authored clip. `RestartSpriteAnimation` starts the active clip again
with the same mode. `StopSpriteAnimation` returns the sprite to its authored
frame or World-clock animation. The Sprite's FPS override applies to both
paths.

Each controlled sprite advances on its own clock during the World's fixed
step. `Loop` repeats. `Once` holds the last frame and sets
`FinishedThisStep()` for one update. Later World systems and Behaviours can
read that pulse with `GetSpriteAnimation(entity)`. `Finished()` remains true
until the sprite starts, restarts, or stops playback.

A play request requires a live Sprite with a valid atlas reference and a
clip name. The session resolves the asset on use, so a request can be made
in `Build` before the new World is published. An unavailable clip or atlas
image pauses advancement and produces no completion. Drawing, picking,
viewport bounds and sprite-alpha shadows use the same frame. The playback
state lives in the World. Saving or copying the authored sprite preserves
its original atlas reference and leaves the runtime clock out of the scene.

#### Resource ownership and explicit refresh

Each `ProjectSession` owns its project resource caches. `Images()` borrows the `SpriteImages` cache,
which owns parsed descriptors, decoded PNGs pending upload, PNG textures and the checkerboard.
`GetFonts()` borrows the `Fonts` cache, which owns the TTF bytes and rasterized glyphs. The
session's `TextRenderer` owns the uploaded glyph textures. Its World and screen text share these
font caches. Each cache uses the path spelling supplied by the caller as its key. Project changes
and session stop clear both caches. World rebuilds within the open project reuse them.

| Operation | Effect |
| --- | --- |
| `Images().Reload(png)` | Read the PNG immediately, regardless of its modification time. A subsequent draw uploads the replacement texture. Direct sprites and atlas frames using the same path see the replacement. |
| `Images().ReloadAtlas(descriptor)` | Read the descriptor and its current PNG immediately and check their dimensions. Frame IDs are checked when requested by sprites. |
| `Images().Release(png)` | Drop the PNG entry and its texture. The next use reads it again. |
| `Images().ReleaseAtlas(descriptor)` | Drop the descriptor and its cached diagnostics. The PNG remains available to other atlas frames and direct sprites. |
| `GetFonts().Reload(ttf)` | Read the TTF immediately and discard the previous font's glyphs and GPU textures at every size. Subsequent use rebuilds them on demand. |
| `GetFonts().Release(ttf)` | Drop the font entry and its glyph textures. The next use reads it again. |
| `ReleaseAll()` on either cache | Drop the cache's entries, diagnostics and associated textures while retaining its project folder. |

A reload returns `false` if the current file cannot be used. It records the failed read, so the
usual checkerboard or missing-font behavior applies. An individual release returns `true` if it
evicted a cached entry, including a cached failure. Image changes also invalidate the session's
cached sprite alpha outlines. Automatic timestamp polling still covers PNGs and descriptors.
Font changes take effect after an explicit reload, eviction, or project reopen.

Call these operations on the session thread between frames, with the owning GL context current
and all submissions using the old textures flushed. Reacquire borrowed texture names, font
pointers, glyphs and resolved atlas views after invalidation. A standalone `Fonts` cache can work
with CPU data alone. If using it with a `TextRenderer`, bind it to that renderer and release
its entries before the renderer or context is torn down. A standalone `SpriteImages` cache owns
its textures and must release them before its context is torn down.

### Paths

A `Path` draws a line through its points at the entity's transform: the points are moved, turned,
and scaled with it, but the width stays in world units. Each inner corner is replaced by an arc of
`cornerRadius` (less where the segments beside it are too short: each lends at most half of itself),
by the engine's `RoundCorners`. The line is drawn in `fillColor` from its first point up to `fill` of
its length, and in `color` after it, so a game moves a front along it by changing `fill`, a signal
running down a wire. `PathLine(path, transform)` is the drawn line in world units, and
`PathContains` tests a point against it.

`SubmitPaths(world, renderer, alpha)` submits each entity with a `Transform2D` and a `Path` to a
`PathRenderer` (in the engine library), interpolated like shapes. The renderer draws every segment
as an instanced quad cut in the shader into a capsule (the segment widened by half the width, with
round ends), antialiased, so consecutive segments join smoothly; a line is never drawn thinner than
one pixel, so it stays visible when zoomed out. Paths are drawn after the sprites of negative layers
and before the rest, so wires pass over a background and under what they connect. A path with
translucent colors shows its joins a little stronger, where two capsules overlap.

### The screen layer

`Project::DrawScreen(world, screen)` draws a game's interface (a hotbar, tooltips, a menu) over
everything else, through a `ScreenCanvas`, in pixels of the view: the origin at the top-left, Y down,
and no camera, so it stays put however the World's camera moves. It runs in the player and in an
editor's viewport alike, in play and in edit, after the overlay. The cursor's position (`Input`) is in
the same pixels, so deciding what it is over stays with the game.

The canvas draws rectangles (`Rect`, from the top-left), discs and rings, any `ShapeInstance`, images
(`Sprite`, by the path a `Sprite` names, through the session's images, at a size or the image's
own), polylines (`Path`, as a `Path` component draws them), and text (`Text`, from the top-left of
its first line; `MeasureText` gives the size it takes). `WorldToScreen` and `ScreenToWorld` go
through the World's camera, to pin a label to something in the World. Whatever is drawn comes out in
a fixed order: shapes, then paths, then sprites and text together in the order they were drawn, so
panels lie under the icons and labels on them. The session draws it through
`ScreenCanvas::PixelCamera`, a `Camera2D` of one unit per pixel centered on the view.

A `TextStyle` names the font by path (relative to the project folder, as an image's), its size in
pixels (the em size, as CSS's `font-size`, rounded to whole pixels), and its color. Fonts are assets:
one with an open license, from the shared resources (`vdr cp inter-regular`, which copies its license
with it), in the project's folder. `Fonts` reads each on first use; one that cannot be read (no path,
a missing file, not a TrueType font) draws nothing, measures zero, and is logged once.

Text is drawn by the engine's `TextRenderer` from a `Font` (`Font.hpp`, `TextRenderer.hpp`): the
font, read whole, is rasterized by `stb_truetype` into an atlas per pixel size, holding U+0020 to
U+00FF (Latin-1) and the font's replacement glyph for every other code point, white with
premultiplied alpha, and drawn as one sprite per glyph. Strings are UTF-8; a line break
starts a new line, other control characters draw nothing, and bytes that are not UTF-8 draw the
replacement glyph. There is no kerning. `SubmitPixels` places every glyph on whole pixels at exactly
its size, which is what the screen layer uses; `SubmitWorld` draws text a size in world units for a
camera's zoom, from the atlas at the next step of a fixed ladder (8, 12, 16, 24, 32, 48, 64, 96, 128,
192, and 256 pixels), scaled to fit, so zooming makes few atlases. `Font::Layout` aligns the lines of
a text within the widest (`TextAlign`), and `Measure` gives the widest line and the lines' height, so
measuring and drawing agree. Text that belongs to the World is the `Text` component, below; a
label that follows an entity at a fixed size on screen (a nameplate) stays code on the screen layer,
through `WorldToScreen`, since when it shows and what it says are the game's rules.

### HUD layers and action bindings

Register layers with `GetHud(world).Add(HudLayer{...})` in `Project::Build`. Each
World owns its registered layers. The session draws `Project::DrawScreen` first,
then the visible HUD layers in their registration order. Each layer flushes all
its shapes, paths, sprites and text before the next one draws. A single
`Display` layer works as a static, screen-fixed HUD and passes input through.

`HudLayout` resolves its top-left and bottom-right corners using fractions of
the viewport and offsets in pixels. Set both anchors to `{1, 1}` and the offsets
to `{-208, -60}` and `{-16, -16}` for a fixed 192 by 44 pixel panel, 16 pixels
from the bottom and right edges. Use different anchors to stretch with the
viewport. Drawing and pointer hit testing share the resolved rectangle.

Visible interactive layers receive pointer events from top to bottom. A handler
returns true to consume the event. A consumed button press gives that layer
keyboard focus and owns its pointer gesture through release. Focus can also be
set explicitly with `SetFocus`. The topmost visible modal blocks gameplay input
and layers underneath it, including clicks outside its rectangle. Showing a
modal releases controls held by gameplay. Those controls require a new press
after the modal closes. Window focus, resize and device connection notifications
still reach gameplay.

`ActionInput<Action>` queries gameplay input with a span of
`ActionBinding<Action>` entries. Keep the binding storage alive for the map.
An action may have several keys or mouse buttons. Press and release queries
match any configured control. Use the `Input` received by `BeforeStep` or a World
system so HUD input capture applies to those actions.

### Text in the scene

A `Text` draws its lines at the entity's transform, as part of the World: saved with the scene,
picked, undone, and drawn among the sprites in their layer order (a label made after its gate lies
over it; one on a negative layer lies under paths, with the backgrounds). Its size is in world units
and multiplies by the transform's scale, so it zooms with the World; it turns and mirrors with the
transform, each glyph a quad laid out in the entity's space and transformed. The atlas is the
ladder's for its size on screen, so it stays sharp zoomed in and costs little zoomed out. The pivot
places its block of lines around the position, as a sprite's rectangle.

`TextBlock(text, fonts)` is the block, in world units before the transform's scale: the widest line
and the lines' height at its size, measured at one atlas size and scaled, so it is the same at any
zoom. A text without a readable font draws nothing, and its block is one em square, so it can still
be seen selected and picked; so is the block of a text with no characters. `TextCorners` and
`TextContains` work on the block as `SpriteCorners` and `SpriteContains` work on a sprite's
rectangle, and `SubmitText` draws one text. The font field's asset kind is `ttf`, so a tool offers
`.ttf` files for it. There is no wrapping at a width, rich text, kerning, outline, or shadow.

### Lighting

Lighting is opt-in (`Lighting2D.hpp`, `Presentation2D.hpp`). `ProjectSession::Render`
uses the resolved presentation lighting state: absent or disabled draws unlit, and
`Light2D` components do nothing. Unmigrated legacy documents obtain that state from
the singleton `LightingSettings2D` adapter; without it they remain unlit. Explicit
canonical migration removes that component and separates Environment, view and
Renderer authority. Legacy white ambient at 1, exposure 1 and no tone mapping leave
the unlit image unchanged byte for byte. `None` tone mapping clamps; `Aces` uses a filmic curve.

A `Light2D` at its entity's interpolated transform is a point light, a spot (its cone around the
rotation) or a directional light over the whole view. Its color is authored in sRGB and decoded,
its intensity is a linear multiplier, and point and spot lights fall off as
`saturate(1 - (d / range)^2)^falloff`, reaching 0 at their range. `lightLayers` (bits 0 to 7) are
the receivers it reaches; a `LightReceiver2D` gives an entity's sprite, text or shape its layers and
can mark it unlit, shown at its own color. Without one, a receiver is in every layer and lit;
ambient reaches every receiver.

In a lit scene, `Render` draws the world as usual into the `LightRenderer`'s albedo target; flushes
the world shapes before the gizmos and overlays; when some entity has a `LightReceiver2D`, draws the
sprites, texts and shapes again as receivers (`SubmitSpriteReceivers`, `SubmitShapeReceivers`, with
the renderers' receiver pass); gathers the lights (`GatherLights`, culled to the padded view); and
combines into the session's output. Gizmos, physics debug, the project's overlay and the screen
layer are drawn after, never lit. Paths and particles are not receivers: they take the layers of
what lies under them.

An `Occluder2D` makes its entity block light. With the `Collider` source it casts from the
entity's `Collider2D` or `CompoundCollider2D` shapes (enabled, not sensors), or from a
`CharacterMotor2D`'s upright capsule, so shadows and physics agree; with `Polygon`, from its own
convex polygon in local units; with `SpriteAlpha`, from the outline of its sprite where the image's
alpha reaches `alphaThreshold`. `SpriteAlphaOutlines` traces that outline once per image, region
and threshold on a grid of at most 64 cells a side, as the edges between solid and empty cells
merged into runs, and keeps it (a changed image file is traced again only after `Clear`); a session
reads the images from its project folder. `OccluderPolygons` gives the convex pieces at a transform, circles and
capsule caps as polygons within 0.5 world units of the curve; `GatherOccluders` collects their
edges at the interpolated pose, as drawing does. A light with `castsShadows` is shadowed by the
occluders whose `layers` meet its `shadowLayers`; its `sourceRadius` (or `sourceAngle` for a
directional light) sets the penumbra. An occluder does not shadow its own interior, so its sprite is
lit as if it were absent, unless `selfShadow` is set; the rule applies per convex piece, so pieces
of one compound shadow each other; a sprite outline has no inner edges, so its interior is
shadowed only where another part of the same outline stands between it and the light.

An `Emission2D` makes an entity's sprite, text or shape glow: its image (a shape's flat area, not
its color) times the emission `color` times `intensity` (0 to 16, kept in steps of 1/16 of the
0-255 range) is added unlit after the light, so it shows in darkness; game code fades `intensity`
to show a state change. In a lit frame with emission, the sprites, texts and shapes are drawn once
more in the emission pass (`SubmitSpriteEmission`, `SubmitShapeEmission`, `EmissionColor`), where
those without `Emission2D` still cover what glows below them. A `ParticleLight2D` on a pool makes
it `emissive`, drawn only in the emission pass at its own color (`DrawParticlePools`), and/or
`illuminates`: `GatherParticleLights` adds an unshadowed point light of `lightRadius` per live
particle, of its color times its alpha (faded with age when the pool fades) and `lightIntensity`,
the first `lightCap` of the pool and at most the resolved Renderer `maxParticleLights` in all,
returning how many the caps left out.

Light layers are 8 slots; `LightLayers2D`, a singleton like `CollisionLayers2D`, names them by
stable slot, and `LightLayerNames` gives the display names ("Default" and "Light layer N"
without one). The mask fields of `Light2D`, `Occluder2D` and `LightReceiver2D` reference it, so the
Inspector shows them as named checkboxes.

The resolved Renderer `quality` caps the shadow-casting lights a frame draws at 8, 32 or 64
(`ShadowedLightCap`), and `Low` computes the occlusion masks at half resolution; over the cap, `CapShadowedLights` removes those that contribute least (summed
color times the area they cover in view), never drawing them unshadowed. A lit frame records, in
the World's telemetry when it is enabled, `lighting.cpu` (the lighting passes, gathering and issuing
on the CPU), `lighting.gpu.lights`, `lighting.gpu.shadows` and `lighting.gpu.combine` (GPU timestamps
read a few frames late, recorded as each arrives), and the gauges `lighting.lights`,
`lighting.shadowed_lights`, `lighting.shadowed_lights_dropped`, `lighting.occluder_edges`,
`lighting.particle_lights` and `lighting.particle_lights_dropped`. `SetLightingDebug` draws light
bounds (`kLightingDebugLights2D`: a ring at each range, a spot's cone edges, a directional light's
direction) and occluder edges (`kLightingDebugOccluders2D`) over the frame, unlit, in lit scenes,
and two views in place of the lit frame: `kLightingDebugLightBuffer2D`, the light alone as a white
surface would receive it (exposure and tone mapping applied; no emission, fog, bloom or unlit
receivers), and `kLightingDebugOverdraw2D`, the number of lights shading each pixel (black none,
blue 1, green 4, red 8 or more), which wins when both are set; until it is called, light bounds
show in Edit and nothing in Play.

Optional effects are legacy `LightingSettings2D` fields, all off by default (LIT-013).
Canonical presentation resolves fog from Environment and bloom from the view;
AO and normal-map values remain in the retained compatibility block. `ambientOcclusion`
darkens the ambient light within `occlusionRadius` of the outer side of occluder edges, by up to
`occlusionStrength`; `fog` blends toward `fogColor`, none at world y `fogTop` and `fogDensity` from
`fogBottom` down; `bloom` spreads light above `bloomThreshold` at `bloomIntensity`; `normalMaps`
shades sprites that have a `NormalMap2D` (a PNG in tangent space, green toward the image's top) by
their relief, with lights `normalHeight` world units above the plane, turning with the sprite.
Shapes and texts do not take part in normal mapping.

The editor's light handles, its light layer names and the development channel's
`world.lighting_debug` are described in the [editor's README](../../../editor/README.md). The work was
delivered by [PIXIE-TODO-052](../../archive/todo-052-2d-lighting-2026-10-31.md); the
[L0 design record](../../lighting-l0-design.md) gives the order and units.

## Randomness

`World(seed)` seeds the World's `Random`. `Random` is xoshiro256** seeded through splitmix64; its
sequences depend only on the seed, on every compiler and platform. The first value for seed 0 is
pinned by a test, so a change to the generator does not go unnoticed.

## Threading

None. A World and its Behaviours are used from one thread at a time.

## Non-goals

No prefabs, nested scene documents, binary scene format, native undo, or multithreaded
systems, no long-range all-pairs forces between particles.

## Validation

`tests/runtime/` (CTest `runtime-tests`) covers the phase order, the Behaviour lifecycle,
deferred destruction and actions, the World's time, velocity integration with the previous
transform, the Entity handle, the generator's determinism, the spatial grid against a brute-force
search, a step's independence from the Behaviours' update order (with a negative control that
breaks the rule and is caught), particle emission, aging, expiry, and capacity, a circular orbit
that keeps its radius, the interaction's independence from particle order, and the field
descriptors (kinds, round trips, color clamping, finding, adding, and removing components on
entities, metadata, and a tooltip on every runtime field), and scenes (a round trip over every
built-in component, a Behaviour, and an entity reference that writes back the same text; a loaded
Behaviour that runs; generated entities left out; the values as written; unknown components,
fields, and keys written back unchanged; files that cannot be read adding nothing; wrong values
warned about and left at their defaults; a reference outside the scene saved as none; and saving
and loading a file), entity snapshots (destroyed entities brought back with their IDs and values,
copies with new IDs whose references follow the copies inside the set and keep their targets
outside it, a copied Behaviour that runs, IDs already in the World refused, entities outside the
scene left out, and unknown data carried along), sprites (PNG decoding with premultiplied alpha
and its errors; the `Sprite` descriptor's text field; text through a scene and a snapshot, and text
of the wrong type left at its default; image sizes and problems without GL; reading a changed,
removed, and appearing file again; sizes from the region, the image, and the missing size; the
rectangle around the pivot, turned and mirrored; the drawing order; and picking the sprite on top,
with shapes first), texts (the `Text` descriptor's `ttf` font; a text through a scene and a
snapshot; its block measured, doubled with its size and its lines, around its pivot, turned,
mirrored, and scaled; one em square without a font or characters; and the drawing and picking order
among sprites by layer), paths (rounded corners and their length; straight lines and short segments; the
point list through a scene, a snapshot, and a wrong value; the line at a turned and scaled transform,
and picking along it; the picking order of shapes, sprites, and paths; and `SpritePoint` and
`SpriteLocal` turned and mirrored, each the other's inverse), fragment metadata (written at the top,
read back with the entities and alone with their count, and meta that is not an object left out or
ignored), the user data folder (names made folder names, and the folder made under
`PIXIE_USER_DATA`), and project folders (a new project named after its folder, with its one
shape and no path outside it; a folder that is not empty refused; only a folder with one valid
project file opening; unknown keys written back; and which paths count as inside the folder).
Sessions, with their modes, are exercised by the samples and, through the C API, by `capi-test`,
which drives a whole project through the shared engine (CTest `pixie-scene-capi`), including a sprite drawn in its image's
color, a path drawn in its two colors, over a background sprite and under one of layer 0, and a text
drawn inside its outline and nowhere else, over a sprite of a lower layer and under one of a higher. `SubmitShapes` is exercised by the samples that draw a World.
`tests/engine/TextTests.cpp` (CTest `engine-tests`) covers UTF-8 decoding, refusing what is not a
font, measuring by advances and lines, the atlases (clamped sizes, premultiplied white glyphs, the
replacement glyph beyond Latin-1, and the layout's pens), the ladder, and text drawn into a render
target, in a hidden window, lit only inside its glyph's rectangle. The particles sample draws its
counts and its spawners' rates on its screen layer.

## Static collision and character movement

The caller-owned collision/controller APIs are
[CollisionWorld2D.hpp](../../../runtime/include/pixie/runtime/CollisionWorld2D.hpp) and
[CharacterController2D.hpp](../../../runtime/include/pixie/runtime/CharacterController2D.hpp).
They provide static geometry queries and explicit capsule motion through a private
Box2D adapter. [Usage and limits](../../collision-movement.md) describe integration.
They do not attach components, replace World velocity integration, or install
physics automatically in scene projects. Explicit rigid-body dynamics now extend
the same collision world, as described below.

## Authored scene movement

[SceneMovement2D.hpp](../../../runtime/include/pixie/runtime/SceneMovement2D.hpp)
owns Collider2D, CharacterMotor2D, the explicit legacy KeyboardControl2D adapter and the optional runtime-only
CharacterCommand2D. ProjectSession installs the native scene service after Build;
Edit synchronizes without advancing time and displays reusable gizmos. Play
steps motors, and Stop/reload reconstructs their transient state from authored
components. Motor positions are excluded from legacy Velocity2D/Acceleration2D
integration. RigidBody2D entities are also excluded; other entities keep their existing integration.
Use `Transform2D` with one of the following compositions:

| Goal | Components and owner |
|---|---|
| Solid floor or trigger | `Collider2D` for one shape or `CompoundCollider2D` for several. The service supplies static geometry without `RigidBody2D`. Set `sensor` on a shape for a nonblocking overlap participant. |
| Explicit rigid body | `RigidBody2D` plus exactly one collider family. `RigidBody2D` defaults to Dynamic. Initial velocities use world units/s and radians/s. The backend owns live motion and publishes `Transform2D`. |
| Upright character | `CharacterMotor2D` owns its capsule with `Transform2D`, no competing body or collider. Default radius and half-segment are 12 world units each. Use the legacy `KeyboardControl2D` adapter for its built-in platformer bindings or supply a transient `CharacterCommand2D` from code. |
| Legacy integration | `Velocity2D` with optional `Acceleration2D`. World integrates when there is no motor or explicit body. |

The default authored category is bit 1 and the mask admits all 31 scene bits. Each side’s
mask must include a bit in the other side’s category. `CollisionLayers2D` supplies names for
stable slots 1 through 31. Renaming or removing a label leaves stored filter bits in place.
Each collider, including each enabled shape in a compound, can reference an entity with
`PhysicsMaterial2D` in the same World. Its friction and restitution take precedence over the
shape's local coefficients. Local values apply when the reference is empty or its target no
longer supplies that component. Edits to a shared material reach its colliders on the next
scene movement sync. Density remains a property of the shape. Sprite appearance uses its own
material reference.

Without a `PhysicsSettings2D` authority, gravity is `(0, 1100)` world units/s², the scale is
32 world units per meter, and the solver uses four substeps. Scoped gravity policies resolve
per entity for supported consumers such as motors and dynamic particles. The shared rigid-body
backend uses World gravity. Treat movement errors as diagnostics for unsupported authored data.

ResetSceneMovement2D rebuilds transient bodies, contacts and motor state from current
authored poses outside a step; borrowed handles/views must be reacquired. This
is the native reset used by the sparks room. Host elapsed/telemetry counters stay
independent. The low-level collision API remains independent. [The authoring guide](../../editor-movement.md)
documents shapes/transforms, queries, diagnostics, persistence and lab UI limits.

## Rigid body dynamics foundation

[PhysicsDebug2D.hpp](../../../runtime/include/pixie/runtime/PhysicsDebug2D.hpp)
defines copied typed line geometry and rendering for collider/sensor outlines,
backend body origins, dynamic centers of mass, linear velocity segments,
awake/asleep markers and current rigid-body manifold normals.
CollisionWorld2D::DebugGeometry reads actual backend shapes and poses. The scene
wrapper adds character geometry/velocity from synchronized controller settings
and motion, including before pending authored changes are synchronized.
It does not sync, step, change sleep state or consume events. Call after the
normal scene sync when current authored data should be reflected. Disabled or
invalid backend geometry is omitted. Contact normals may be speculative and are
not character contact/coupling evidence. The copied data is usable without C#.
ProjectSession controls presentation independently of saved scene data;
the Debug and DevOps project players accept `--physics-debug <0..127>`.
In these profiles, `ProjectDebug` borrows a running Play session for
[local World commands](../../player-debug.md#local-world-commands). It shares the
native command handlers with DevOps, without opening a transport or saving a scene.

[ColliderEditing2D.hpp](../../../runtime/include/pixie/runtime/ColliderEditing2D.hpp)
provides native authored handle positions and absolute-pointer resize/rotation,
independent of C# and drawable geometry. Shape -1 selects a root collider; a
zero-based index selects a compound item. Full reflected/rotated/nonuniform
entity transforms and collider-local pose are used in both directions. Resize
keeps shape offsets and entity transforms fixed; polygon scaling is uniform
about the local origin. Nonuniformly scaled circles are excluded. Upright,
unit-scale CharacterMotor2D has radius and full-height handles at shape -1.
Radius edits preserve halfSegment; height edits preserve radius and clamp the
straight segment at zero. The motor center, transform and tuning stay fixed.
The static ValidateMoverCapsule overload shares the backend's strict float
radius guard with authoring tools, without allocating a collision World.
Rejected edits leave data unchanged; normal physics admission remains applicable.

[RigidBody2D.hpp](../../../runtime/include/pixie/runtime/RigidBody2D.hpp) defines
body configuration, shape descriptions, settings and results. CollisionWorld2D
owns opt-in bodies and their individual query shapes in the same backend scene.
StepBodies advances explicitly; AddBox/Circle/Polygon remain static conveniences.
BodyMass reports kg, local center in world units, center-of-mass inertia in
kg*worldUnits², and solid area in m². Area sums nonsensor shapes, including
zero-density shapes and overlaps, and is cached when body geometry is created.
Static/kinematic mass, center and inertia are zero; area remains available.
Forces/impulses scale once in length; torque/angular impulse and
inertia scale twice. Body/shape IDs are runtime-only and remain stale after reset.

The scene service synchronizes RigidBody2D plus Collider2D/Transform2D, steps once
in Physics, after legacy velocity integration and before PostUpdate effects. It prepares motor intent/body impulses before that step, finishes
query-based support carry and motor motion afterward, then publishes completed poses. One optional PhysicsSettings2D entity supplies gravity/scale/substeps;
duplicates are invalid. CharacterMotor2D falls at that gravity times its gravityScale. Physics settings and initial body conditions serialize
through ordinary descriptors. CompoundCollider2D stores native descriptor records for shared-body geometry.
CharacterMotor2D version 3 appends bounded coupling limits; version 2 receives
defaults, and version 1 retains its gravity upgrade. Native CharacterCoupling2D
exposes borrowed support, carried displacement, actual world velocity, impulse/load
and blocked/unsafe state; SceneMovementErrors2D and the existing C API movement
status report blocked placement. See the [D4 algorithm](../../character-body-coupling.md).
See [ownership, compatibility and limits](../../body-dynamics.md).

CollisionWorld2D now also owns copied contact/sensor begin/end events, pair
identities and reset generations. BodyShape2D/Collider2D.sensor excludes geometry
from mass and blocking. RayCast/OverlapBox ignore sensors unless explicitly
included; capsule queries always ignore them. Native Events spans survive queued
mutation until StepBodies/Reset, and ScenePhysicsEvents2D adds copied entity
identities, including removed entities. Contacts canonicalize shape order;
sensor pairs are directional. [Lifetimes, reasons and qualification](../../body-events.md)
define the usage limits; motor sensor registration remains pending. The motor
uses capsule queries for its own motion. Its kinematic proxy participates in body contacts
and particle queries while remaining outside published contact/sensor begin/end events.
Motor queries skip proxies. `impactVelocityHalfLife` enables a decaying external
velocity from received contact impulses. The configured push speed caps that
velocity, and capsule sweeps clip it against colliders. At zero, received
impulses displace the character during the impact tick only.
See [character proxies](../../character-body-coupling.md#character-proxies).


### Revolute joints

`CollisionWorld2D::AddRevoluteJoint` joins two live bodies at local anchors in
world units. At least one body is dynamic. The constraint holds the anchors
together and allows relative rotation. The handle belongs to that physics service.
Removing either body retires the joint. Game code can recreate the joint after a
scene rebuild by resolving the new body handles through `SceneBody2D`.

### Physics phase, contact snapshots and pool diagnostics

Physics precedes every PostUpdate system regardless of cross-phase registration
order. A standalone collision-enabled World installs InstallSceneMovement2D
explicitly; AddParticleStep installs only its particle system. ProjectSession
continues to install the scene service for scene components. The built-in legacy
Velocity2D integrator runs first in Physics, before the scene service refreshes native geometry for
its solve. The service also synchronizes in PreUpdate for queries during Behaviour dispatch.

CollisionWorld2D::BodyContacts copies actual native manifold points on demand,
without stepping or waking bodies. Each PhysicsContactPoint2D has sorted collider
endpoints, a representative world point, a unit normal from a to b, separation,
point identity and total normal impulse in kg*worldUnits/s. Speculative points
can exist; positive impulse identifies a solver interaction. These copies are
caller-owned and handles still follow normal generation/lifetime rules. The
query does not enable contact-hit events or allocate any particle bodies.

ParticlePhysicsErrors2D returns per-pool errors from the last particle tick.
Invalid settings are validated before moving any particle in that pool; the
scene step falls back to ballistic motion and continues other pools. The direct
MoveDynamicParticles2D API retains throwing validation. A corrected next tick
clears the diagnostic. World::Step always restores IsStepping on an exception;
it does not roll back earlier work or advance the clock for a failed tick. A phase exception
leaves queued work pending for a later finish. During finish, destruction runs before deferred
actions. If an action throws, subsequent actions in that detached batch are discarded.
General systems may still throw.

## Generic entity input and C++ authoring

The [entity input and code guide](../../entity-input-and-code-components.md) owns
the generic device/callback contract, legacy KeyboardControl2D compatibility, generated
registry and preserving editor workflow. It records the ABI 20 introduction. Use the current
[SDK and C API identity](../capi/REFERENCE.md) for module compatibility. Game code supplies
action mapping and movement rules.

### Canonical presentation and viewport camera contexts

Presentation2D.hpp defines separate EnvironmentLighting2D, ViewLighting2D and
RendererLighting2D values. World owns an optional canonical authored representation;
when absent, ReadPresentation2D uses the existing v1 component adapter. The v2
root presentation block has schemaVersion1, lightingState (absent/disabled/configured),
environment, view, renderer, read-only legacyEffects and optional camera entity ID.
Unknown fields at every level round-trip. Mixed canonical/legacy authorities reject
before mutation. Canonical migration is an explicit candidate operation; no second
editable component is materialized. AO/normal compatibility ownership remains open.

Scene scopes can store environment with explicit inherit/override mode and retained
value, and an optional default camera entity ID. This affects only a viewport that
explicitly selects that Scene Environment; entity selection and membership do not
select a view. Lighting installation/enabled state remains a separate World choice.

ViewportCamera2D.hpp resolves stable CameraComponent2D references with Scene/World
default fallback to the existing free camera. The camera center uses the resolved follow
position when configured and otherwise comes from `Transform2D`. Zoom must be finite
within Camera2D limits. A resolution owns its camera value and
keeps no raw ECS pointers. Deleted/disabled targets diagnose and fall through while
caller-owned stable selection intent can survive undo, Play/Stop and reconstruction.
ProjectSession rendering and C API drawing/picking use the same resolved camera.
RenderViewportToTarget accepts an explicit serial camera/Environment context, a
caller-owned render target and an optional view override. PickViewport resolves the
same camera and framebuffer dimensions. Neither changes the primary context after
return, and no worker/thread-safety guarantee is introduced.

`PrepareSceneFragment` prepares a complete v2 edit using an unbuilt scratch World and the
existing descriptor-aware entity decoder. It never applies module Build or attaches published
registry hooks there. It serializes only the changed entity set and merges it into the original
document, preserving outside references, stable ordering, empty scopes and opaque data.
The caller must publish through qualified project reconstruction. This is distinct from direct
`ReadEntities(World&, ...)`, whose raw registry-hook rollback limitations remain documented.
Factory-qualified Edit publication preserves live RNG progression when the authored seed is unchanged; an explicit new seed keeps its newly initialized generator. Loading and Play lifecycle
operations retain their explicit seed/reconstruction semantics.

### Gameplay camera

`GameplayCamera.hpp` stores the game camera choice in the live World. Use
`SetGameplayCamera` during build or gameplay to select a camera by stable entity
`SceneId`, use the authored defaults for an optional Scene scope, or use the host's
free camera. An unavailable explicit choice falls through to the Scene default,
then the World default, then the free camera. The choice lasts for that World
instance. An independent destination starts with its own World default unless
its game code selects another camera. Saving does not persist gameplay choices.

The standalone player follows gameplay by default. An embedded host may select
`CameraSelectionKind2D::Gameplay` for a viewport to show the same game camera.
Other viewports retain their own camera choices. `Project::BeforeStep` receives
the free camera. To convert a gameplay pointer using the active view, resolve
`CameraSelectionKind2D::Gameplay` with `ResolveViewportCamera2D` and use the
returned camera's `ScreenToWorld`. To move an entity camera, update its
`Transform2D` position directly or through the parenting API when it is attached.

Gameplay selection holds stable IDs and leaves projection to the resolver. The
2D resolver builds a `Camera2D`, which produces the render module's matrix and
viewport snapshot, `View`.

### Smooth camera follow

Include `pixie/runtime/CameraFollow2D.hpp` and bind a camera entity to a live
target with `Transform2D` in the same World. The target can be generated at
runtime. The camera still uses the ordinary viewport selection rules.

```cpp
pixie::SetCameraFollow2D(camera, player, {{0.0, -24.0}, {0.15}});
```

The offset is in world units. The smoothing half-life is in seconds. A value
of `0.15` halves the remaining distance to a stationary target every 0.15
simulated seconds. A zero half-life follows at full speed. The first binding
centers on the target plus offset immediately. Binding again with a positive
half-life keeps the current center for a smooth handoff.

Follow samples the evaluated target position at the end of each completed fixed
step. All viewport queries use that same center until the next step. Losing the
target or its usable transform holds the last center. `ClearCameraFollow2D`
returns the camera to its own transform. Follow state is local to the live
camera and leaves the saved scene unchanged.

`CameraFollowSmoothing` computes a scalar blend weight in simulated time. The
2D controller applies it to the center before normal `Camera2D` projection.

### Camera bounds

Add `CameraBounds2D` to a camera entity and set `minimum` and `maximum` to
the two corners of its allowed area in world units. A room can save its
bounds on its default camera. Both coordinates of `maximum` must exceed
`minimum`. Empty, reversed or nonfinite bounds are ignored.

The viewport resolver constrains the center after follow and zoom. Each axis
keeps the whole view inside the limit when it fits. When an axis is wider than
the room, the view centers on that axis and retains the configured zoom.
The simulation keeps its unbounded follow position, so each viewport can resolve
the same camera at its own size. The free camera has independent navigation.

### Top-down perspective

Add `CameraTilt2D` to an authored camera entity with `Camera2D` and
`Transform2D`. Its `degrees` field ranges from 0 to 60. The default camera
projection is orthographic. Invalid angles use the next viewport fallback.
Code can also set the projection of a free camera with
`Camera2D::SetTiltDegrees(50)`.

The resolver applies tilt alongside zoom and constrains the resulting ground
footprint after following the target. Culling, rendering and pointer picking
use that same view. Sprites and shapes lie on the projected plane. HUD elements
continue in pixel space. See the [render contract](../render/REFERENCE.md#view-and-coordinates).

## Native 3D runtime

### World dimension

A loadable scene can declare `"worldDimension": "2d"` or
`"worldDimension": "3d"`. The start World and each independent destination
declare their own dimension. Logical scopes inside a World inherit it.
Scenes without the field keep legacy authoring and rendering behavior.

A typed scene admits built-in world components for its dimension and
dimension-neutral components such as input triggers. Loading, importing a
fragment, and changing a dimension reject incompatible authored content.
No components are discarded during classification. A 3D World keeps the
project's screen layer and HUD. World-space 2D sprites, shape components,
camera and environmental settings remain part of the 2D World pipeline.

### Static models

`DecodeModelGlb` and `LoadModelGlb` read the default scene of a glTF 2.0
binary model. They keep parent-first nodes, local matrices, names and node
`extras`, including meshless nodes. Several nodes can reference the same
mesh in mesh space. Materials use `TEXCOORD_0`, sampler settings and embedded
PNG, JPEG or WebP images. Base color uses sRGB, and normal and ORM maps use
linear channels. Authored tangents orient the normal map. The glTF
`emissiveFactor` supplies the material's linear self-emission color.

The compatibility functions `DecodeStaticGlb` and `LoadStaticGlb` return
transformed triangle parts and material factors. They bake node
transforms into positions and normals and correct mirrored winding. Use the
model API when a consumer needs to manipulate nodes or bind to metadata.

A scene's `StaticModel3D` component stores a project-relative `model` path, a
visibility flag, and its position, Euler rotation in degrees, and scale.
The session draws visible instances in a right-handed, Y-up perspective view.
It frames their combined bounds on the first 3D draw. Moving or scaling a
placement keeps the camera pose fixed. In Edit, a typed World selects its
matching camera. Legacy scenes can switch between independently tracked
2D and 3D views. The 3D view supports
middle-button pan, pointer-centered wheel zoom and right-button free flight.
`RenderToTarget` and `RenderViewportToTarget` use up to 4× MSAA by default
when drawing static 3D models. The viewport falls back to single-sample
rendering if the driver cannot provide a multisampled color and depth
target. The existing analytic polygon antialiasing option applies to 2D.
`ProjectSession::FrameStaticModels` fits the current bounds again. The session uses
shared uploaded meshes and materials
for every reference to the same file. In a typed 3D World the models draw
before the screen layer and HUD. In a legacy World the models can also
draw over the 2D world pass. Scene export collects the model and the optional
`buttonRound`, `buttonSquare` and `buttonRect` GLB references. Set those
references in the Inspector to supply the project's button assets for the
placement. When placing a bench, the Editor fills matching sibling
`button_round.glb`, `button_square.glb` and `button_rect.glb` paths already
present in the project.

The static GLB placement uses the session's preview light. To light imported
meshes with game-owned directional, point, or spot lights, submit placements
and `Lighting3D` through `MeshRenderer3D`. Export with punctual lights and
Draco compression disabled. The importer rejects GLBs that require
`KHR_lights_punctual` or `KHR_draco_mesh_compression`. Optional punctual-light
data has no effect on the preview. Use `CollisionWorld3D::AddStaticMesh` to
register imported triangles for raycasts and capsule movement. Blender rigid
bodies remain in the authored Blender scene.

A game using `StaticModel3D` can install `WorldView3D` in its World's
registry context. Its frame callback supplies the gameplay view and lighting
to the static model pass in Play. The Editor uses the free camera and preview
light in Edit. The callback receives the current framebuffer size on each
draw, and the light span must remain valid through that draw.
The optional `ExteriorSky3D` lighting term adds hemispheric fill and
polished-material sky reflections outside the provided interior bounds.

Set `WorldView3D::indirect` to a persistent `GIRequest3D` to enable the
bounded experimental GI solver in Play. Set the world-space grid bounds
and advance `revision` when participating geometry or lights change.
Optional `indirectGeometry` and `indirectLight` predicates select snapshot
inputs. Settings and returned statistics are accessed on the main thread.
A CPU worker receives immutable snapshots and processes a bounded work
slice per render tick. Completed volumes are uploaded on the render
thread. The warehouse sample exposes the three algorithms, settings,
and clocks in its Play HUD.

Set `WorldView3D::capturesPointer` to request relative pointer input in a
typed 3D World. The player applies the request to its window. The Editor
honors it while its focused viewport forwards game input. Hosts can query
the optional `pixie_viewport_captures_pointer` C API export. A stopped or
paused session releases the request. The warehouse sample uses these hooks
for its first-person camera, authored props, sun, pendants, and moving beam.

### Assembly sockets

In the GLB, a socket is a node with `extras.pixie_role = "socket"`, a unique
`extras.pixie_id` within the model and `extras.button_shape` of `round`,
`square` or `rect`. Place its origin at the center of the mounting surface,
with local +Y pointing out of the panel and +X pointing right. Its direct
`Outline` child marks the mounting location. A direct child with
`pixie_role = "button_preview"` and the matching shape supplies default
occupancy. Identical child names may occur under different sockets.

A reusable button has a `Base` root with `button_shape` and a direct `Cap`
child with a positive `press_travel_m`. The button mounts in the socket
frame. Use `Button_CapSide` and `Button_CapTop` for the cap materials.
Author the top UVs over the whole face. The rectangular label canvas uses a
3:1 aspect ratio. Labels accept up to 48 printable ASCII characters. An
action ID is a saved binding for game code. The press preview moves the
cap along its local −Y and returns it to rest.

Each placement saves independent occupancy, outline visibility, tint, label
and action settings by socket ID. Occupancy can inherit the asset, be
explicitly empty or be explicitly installed. Outlines start visible in every
occupancy. The Inspector exposes these controls and the node hierarchy.
`ProjectSession::InspectStaticModel` and the private MCP `world.assembly`
command report the same assembly. Use the placement's scene ID and optionally
a socket ID with MCP. The returned matrices use column-major order.

`ProjectSession::ReimportStaticModel` takes a staged file beside the existing
model. It decodes and uploads the replacement before committing the file and
swapping its shared resources. Reimport preserves slot bindings through
node name and order changes. It checks the open world and saved project scenes
for settings that refer to removed or changed sockets and for incompatible
replacement button assets. Clear the affected slot settings or repair the
export before retrying a rejected reimport.

Use `CameraFollow3D` with a resolved entity position and the existing
`CameraFollowSmoothing` half-life. The default eye offset looks straight down.
An inclined offset creates an oblique perspective with the same follow timing.
Call `Reset` when switching to a destination that should snap to a new focus.

Register the same indexed geometry used for rendering with
`CollisionWorld3D::AddStaticMesh`. The world captures transformed, double-sided
triangles and gives each collider a stable ID until removal. A
`PhysicsMaterial3D` controls friction and restitution independently of the
visual material. Physics materials combine using the geometric mean of
friction and the larger restitution. Ray queries return the first surface and
its material, with distance in world units. Raycasts and sweeps can ignore one
collider, so a moving prop can query against the rest of the room.
`UpdateStaticMesh` replaces transformed triangles while retaining the existing
collider ID and physics material. This supports kinematic platforms and props.

`CollisionWorld3D::SetSharedMaterial` assigns a reusable contact material to
an existing collider. `Capsule3D::sharedMaterial` does the same for a capsule.
The next query or sweep reads the shared values. Updates to a collider's
geometry preserve the reference. Clearing the reference or invalidating its
value restores the inline coefficients. Edit shared values between queries.
`PhysicsMaterial3D::Glass()` supplies contact coefficients for a glass surface.

`MoveCapsule` continuously sweeps a vertical capsule through static geometry.
It reports position, velocity, first contact and whether the movement contacted
an upward-facing surface. The caller applies gravity and desired movement at a
fixed step and owns any dynamic state. Set the capsule half segment to zero for
a sphere. Start from an unoccupied position. The collision world supports static
room geometry and kinematic actors. `MoveCharacter3D` adds gravity, grounded
state and bounded stair ascent and descent. `AngularJoint3D` advances one
kinematic angular degree of freedom toward a target with a speed limit and
hard stops. Use independent instances for shoulders, elbows or a platform hinge.
See [native 3D rendering](../render/REFERENCE.md#native-3d).
