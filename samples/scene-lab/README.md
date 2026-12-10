# Lumen Lab

An eight-room 2D player fixture for independent destinations, pressure puzzles,
lighting, sound feedback and returning to a room with its gameplay state intact.

| Input | Action |
| --- | --- |
| A / D or left / right | Move |
| Space, W or up | Jump |
| E | Pick up an item or use a wall control |
| F | Toggle the flashlight with a free hand |
| Q | Drop the cell as a dynamic box |
| 0 / 1 / 2 | Ride to the selected floor while inside the powered elevator |
| 3 / 4 / 5 / 6 or click a slot | Select a hotbar slot |
| R | Restore the active room to its initial configuration |
| M | Mute or unmute the run |
| F5 | Save or replace the local checkpoint |
| F9 | Load the local checkpoint |

The live run begins in Entry Corridor. Follow the corridor into Access Control.
Use the wall button and check the indicator beneath it before crossing. The
Load Test room displays the previous access state at the entry. Follow the
three platforms and push the crate down onto the floor plate. Jump over the crate
and cross the open shutter. Pull the Power Restoration lever to light the room
and open Pendulum Bay. Push the hanging weight to set it swinging. A returning
swing knocks the operator back and the weight rebounds on contact.

From Pendulum Bay, continue right to reach the Ground Floor. The east stairs
descend and the west stairs ascend. The elevator arrives at the central cabin
on each floor. Fill both sockets on Level -1 with carried cells to power the
elevator. The stairs reach the Core independently of the elevator. Activate
the core switch to restore lighting to the three floors.

The first two rooms, the Ground Floor, and Level -2 have handheld power cells. The operator carries one cell at
a time, visible in their hand. Cells travel through doors with the operator and
keep their latest position and motion when their room unloads.

The flashlight follows the operator's facing direction. Carrying a power cell
puts it away and releasing or installing the cell restores the previous setting.
The access card in Entry Corridor and the spare fuse in Access Control go straight
into the four-slot hotbar. The hotbar and flashlight setting persist across rooms.
The objective and control strip are display layers. The hotbar uses an interactive
layer anchored to the bottom-right of the viewport.

The entry portals are also return routes. The access latch, the crate's pose and
velocity, the completed power objective, and the pendulum's pose and velocity
are retained in memory for the run.
The active room opens from its authored scene and applies those values before
its first render. The Lab's authored entity data is stored under `scenes/`.

Press F5 during play to save the room, operator position and facing, inventory,
selected hotbar slot, flashlight and mute settings, and puzzle progress. F5
replaces the previous checkpoint. Press F9 to return to it during play or after
closing and reopening the player. Use F5 and F9 while the operator is in a room.
Wait for a doorway transition or elevator ride to finish before using them.
On Windows the slot is `%APPDATA%/Lumen Lab/checkpoint.json` by default.

The player camera uses the active room's horizontal limits and vertical framing
with the current viewport size and zoom. The Asset Manager lists a solid door
and a sensor pressure plate under `prefabs/`. Drop them into a scene from the
**Prefabs** filter. Their gameplay connection is defined by project code.

The engine preloads the destinations declared by the room's outgoing routes.
The session waits for a pending adjacent document while its current World keeps
rendering, then validates and publishes the replacement between updates. The
rooms share their drawing and font assets. The loading cache does not own live
physics or gameplay state. The project rebuilds the pendulum's revolute joint
when its two rigid bodies are present. Ceiling fixtures sway by less than one
degree around their hangers. Their lights follow the positions of the fixtures.

The session keeps a decoded WAV cache and one playback device across destination
changes so the ambient loop continues. The button, shutter, pressure plate,
power lever and pendulum contact have separate original sound cues.

For a local-development source build with DevChannel, run the registered
`scene-lab-route` CTest or invoke `tests/qualify.py` with the game's executable
and a fresh output directory. It records captures and transitions while using
the same movement, interaction and physics controls as ordinary play.
The `scene-lab-checkpoints` test, or `tests/qualify.py --checkpoints`, exercises
saving, restoring in the same room and resuming from a second player process.

Open the native player console with F3+C. Use `help` to list commands and `cls` to
clear the output. Page Up and Page Down move through the output. The project
starts with analytic polygon antialiasing. `-aa off`, `-aa analytic`, and
`-aa default` control the current run. Opening the console clears its log.

