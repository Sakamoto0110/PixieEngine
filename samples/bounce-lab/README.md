# Bounce Lab

**Document ID:** SAMPLE-BOUNCE-LAB-README

**Schema version:** 1

**Kind:** reference

**Lifecycle:** current

**Subject:** no-code walled box with elastic bodies for contacts, restitution and world gravity

**Surface:** introduction

**Boundary:** global

**Authority role:** non-normative

**Mutation:** authored

**Indexing:** include

Open this folder in the editor, or run from the engine repository:

```text
C:/tools/PixieEditor/PixieEditor.exe --sdk C:/sdk/public --project samples/bounce-lab
```

Press Play to drop eight balls into a box made of a floor and two walls. Each
ball is a dynamic RigidBody2D with a circular Collider2D (restitution 0.85,
friction 0.3, radius 12 to 22); the floor and walls are static boxes. Gravity is
600 units per second squared at 32 units per meter with four substeps. Stop
restores the authored layout. Select world physics to change gravity, or a ball
for its RigidBody2D and Collider2D properties. Copy the folder before
experimenting. There is no project C++ code.

The generic native player uses the same service:

```text
bin/Release/pixie-player.exe --project samples/bounce-lab
```

The room has no ceiling, so a ball can leave the top of the box. It is a small
fixture for Editor and SDK compatibility checks, not a physics acceptance room;
see [physics lab](../physics-lab/README.md) for the body dynamics demonstration
and the [body dynamics guide](../../docs/body-dynamics.md) for ownership, units
and limits. `tests/editor-fixtures/Test-EditorFixtures.ps1` opens this folder in
the editor, presses Play and checks that the balls move.
