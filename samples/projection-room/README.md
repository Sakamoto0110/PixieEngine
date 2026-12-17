# Projection Room 3D

A playable fixture for the native 3D renderer and collision world. The room keeps
the checker floor, central doorway, crates, lamps, and two spark emitters. The
north staircase leads to a mezzanine. Two lifts and two hinged decks use moving
triangle colliders. The operator can drag the large orange crate or lift either
of the smaller teal crates.

Two panes above the central partition share a translucent glass appearance
and a separate physical glass material.

| Input | Action |
| --- | --- |
| W / A / S / D or arrow keys | Walk. First-person movement is relative to the camera. |
| P or 1 / 2 / 3 | Cycle or select overhead, angled, and first-person views. |
| Scroll | Zoom in the overhead and angled orthographic views. |
| E | Activate the nearest unobstructed console in reach. |
| Left mouse | Activate a visible console. Aim at a nearby console in first person. |
| G | Grab the nearest reachable movable crate, or release it. |
| Mouse | Aim the right arm. First person uses mouse look and the crosshair. |
| Hold Q and move the mouse | Aim the left arm and flashlight independently. |
| Z / X | Rotate the flashlight left or right within the shoulder stops. |
| L | Toggle the flashlight. |
| T | Toggle whether existing particles light the room. |
| Right mouse | Fire one rifle shot in the angled or first-person view, with the right hand free. Ammunition is unlimited. |
| Esc | Release the first-person pointer. Click to capture it again. |
| R | Reset the fixture. |

The overhead view uses perspective and follows the player with a 0.16-second
half-life. The angled view uses the same follow with a 45-degree orthographic
camera. Each of these views keeps an independent zoom. The first-person view
sits at the player's eyes and shows the articulated arms. Each shoulder has
70 degrees of total yaw travel, with separate limits for elbows and pitch.
When aiming while standing still in either overview, the torso turns to reach
targets outside the shoulder arc.
The first control beside the entrance switches particle spawning, while the
other switches particle lights without stopping the sparks. The lamps and
flashlight cast shadows. The polygon rifle emits a small, non-luminous puff
of smoke from the muzzle. Shots resolve instantly against the room's triangle
colliders. The red box deflects a shot, and every contact produces emissive streaks,
including the contact after a ricochet. The target shows a hit immediately.

Build the `projection-room` target and run `projection-room.exe`.
`--pov overhead|angled|first-person` selects the starting view, and
`--particle-lights off` starts with particle lighting disabled. In a development
build, use `--hidden on`, `--quit-after`, and `--screenshot` to capture a view.

`projection-room-simulation` verifies traversal, moving colliders, cargo,
articulated aiming, single shots, ricochets, and the consoles without a window. The
three `projection-room-lighting-*` tests compare pixels with shadows and particle
lighting enabled and disabled in each view.
