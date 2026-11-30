# Projection Room

A playable top-down room with a perspective camera directly above the
operator's smoothed position. Elevated faces appear larger as they approach
the camera. Both views use the same follow smoothing with a 0.16 second
half-life. Wall and crate footprints define the collision world and shadow casters.

| Input | Action |
| --- | --- |
| W / A / S / D or arrow keys | Walk |
| P | Switch between overhead and tilted perspective |
| E | Toggle the sparks' glow and their light on the floor |
| L | Toggle the operator's headlamp |
| R | Return the operator and camera to the entrance |

The player can walk through the opening in the central wall and around the
crates. The renderer uses depth for opaque faces and particles, so objects in
front cover the operator or particles behind them. Each opaque face receives
direct light at its own position and orientation. The 2D lighting pass casts
footprint shadows on the ground. Dust receives light, and
sparks can illuminate the floor through short-range unshadowed particle lights.

Build and run the `projection-room` sample in a native source build.
The `--particle-lights off` option starts with the sparks' lighting disabled.
Use `--overhead off` to start with the tilted view.
In a development build, use `--hidden on` with `--quit-after` and
`--screenshot` to capture a frame.

The `projection-room-simulation` CTest runs movement, collision, camera follow
and the particle-light switch without opening a window.
