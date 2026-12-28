# Native Player Debug Controls

**Document ID:** GLOBAL-PLAYER-DEBUG-GUIDE

**Schema version:** 1

**Kind:** guide

**Lifecycle:** current

**Subject:** native player profiles, telemetry, display commands and live debugging

**Surface:** guide

**Boundary:** global

**Authority role:** non-normative

**Mutation:** authored

**Indexing:** include

## Player profiles

| Player profile | Native SDK tuple | Available features |
|---|---|---|
| Shipping | `shipping/Release` | Rates, optional host CPU metrics and temporary presentation controls |
| Debug | `authoring/Debug` or `authoring/Release` | Shipping plus app metrics, local World inspection, edits, simulation controls and physics diagnostics |
| DevOps | `local-development/Debug` or `local-development/Release` | Debug plus the private opt-in development channel used by MCP |

The profile selects features independently of compiler optimization and debug symbols.
Public game export
selects Shipping. A Debug player can load development modules and modify the running World.
Its distribution requires a separate decision. The private bridge belongs only to DevOps.

## Player builds

Choose a preset with the configured compiler toolchain and Ninja Multi-Config. For example,
`cmake --preset player-debug` followed by `cmake --build --preset player-debug --target pixie-player`
produces a player under `out/player-debug/bin/Debug`. Each profile has its own build directory.

| Configure preset | Build presets | SDK profile |
|---|---|---|
| `player-shipping` | `player-shipping` (Release) | `shipping` |
| `player-debug` | `player-debug`, `player-debug-release` | `authoring` |
| `player-devops` | `player-devops`, `player-devops-release` | `local-development` |

For explicit producer builds, set `PIXIE_PLAYER_PROFILE` to `Shipping`, `Debug` or `DevOps`.
A fresh legacy configuration still selects the profile from `PIXIE_DEVELOPMENT` and
`PIXIE_DEV_CHANNEL`. Inconsistent SDK/profile flags and switches between profiles in one
build tree fail configuration. Compiler flags remain independent of this choice.
Use `ctest --preset player-debug` or `ctest --preset player-devops` after a full build to
include regression coverage. Shipping uses the separate SDK and export checks.

## Shared controls

Games driven by `pixie::Run` inherit the basic controls after rebuilding against the engine.
The C# editor and C API hosts own their loops and do not receive these shortcuts.
The host implementation lives under `engine/app/src/`. The project player binds the advanced
commands through `RunWithDebug` and `ProjectDebug` in development profiles.

| Shortcut | Action |
|---|---|
| F3 | Toggle read-only FPS/UPS and registered CPU telemetry |
| Hold F3, press C | Toggle the command bar across the top of the window |
| Enter | Execute the current command and append its result to the output |
| Escape | Close the command bar |
| Left/Right, Home/End | Move the text caret |
| Backspace/Delete | Edit the command |
| Up/Down | Recall the previous command / clear the line |
| Ctrl+V | Paste text into the line |
| Page Up / Page Down | Scroll the command output |

The F3+C chord preserves the rates panel's previous visibility. The command bar draws after
the game's rendering, on the window framebuffer. It captures keyboard, mouse buttons, movement,
and scroll while open. Opening it cancels held game controls; closing it requires a fresh press
before a control becomes active again. Game updates continue while typing. The line accepts up
to 200 printable ASCII characters. The advanced console rejects an invalid paste as a whole.
The basic console filters nonprintable characters.
The output clears each time the command bar opens.

| Command | Effect |
|---|---|
| `help` | List the commands supported by the current app |
| `cls` | Clear the command output |
| `-aa` | Show the effective polygon antialiasing mode when the app exposes it |
| `-aa analytic` / `-aa off` | Override polygon antialiasing for the current run |
| `-aa default` | Restore the project default |
| `-vsync true` | Request synchronization with the display |
| `-vsync false` | Disable that request |
| `-fps-cap true 60` | Limit rendering to 60 FPS |
| `-fps-cap true 15` | Set the minimum accepted command rate, 15 FPS |
| `-fps-cap false` | Remove the software frame limit |
| `-telemetry true` / `-telemetry false` | Control host collection and, in Debug and DevOps, exposed app metrics |

The rate must be a whole number of at least 15 that fits a signed 32-bit integer.
Invalid commands show usage and preserve the existing settings. VSync and the software cap
apply together: disabling the software cap does not disable VSync. Display drivers can override
the requested swap interval; a cap is a ceiling, not a promise that the game can reach that rate.

Changes apply on the render thread at the next input poll. They last for the current run and
do not rewrite the game's configuration. The display and telemetry commands preserve the configured fixed update
rate. UPS counts actual `App::Update` calls; FPS counts rendered frames. Both use the existing
one-second rate meter, so the initial display is zero until the first sample. There is no entity
count unless the app registers one: the native host does not own a game's World. Collection,
CPU timing semantics, CSV and `--telemetry on|off` are described in the [telemetry guide](telemetry.md).

Projects can override `Project::PolygonAntialiasing()` to enable analytic polygon
antialiasing by default. Lumen Lab uses that setting.
Use `--position 2560,0` to choose an initial window position in desktop coordinates.

## Local World commands

In an interactive Debug or DevOps project player, press F3+C and enter `help`. Try
`pause`, `spawn Test cube`, `inspect <id>`, `step 1` and `resume`. Use the actual 16-digit
hexadecimal scene ID returned by `spawn` or `entities`. A spawned entity starts empty.
These operations affect the running scene. They do not save the project.

| Command | Effect |
|---|---|
| `stats`, `types`, `type <name>` | Inspect the simulation and component schemas |
| `entities [offset] [limit]` | Read 20 handles by default. Follow `next_offset` to continue. The limit range is 1–256. |
| `inspect <id>` | List the entity's current name and components |
| `spawn [name]`, `rename <id> <name>`, `destroy <id>` | Change live entities |
| `add <id> <type>`, `remove <id> <type>` | Change the component set |
| `get <id> Type.field`, `set <id> Type.field <JSON>` | Read or write a reflected value, for example `set 0000000000000001 Transform2D.position [12,34]` |
| `pause`, `resume`, `step [count]` | Freeze or resume automatic updates, or advance fixed steps (default 1, maximum 10000) |
| `time-scale <value>` | Change simulation speed from 0.01 to 8 while preserving the fixed step size |
| `lighting [flags]` | Read or change lighting diagnostics, from 0 to 15 |

Use `world.<method> [JSON object]` to invoke any shared World handler directly, for example
`world.entities {"offset":0,"limit":5}`. The alias and the private channel delegate to the same
implementation in `capi/src/WorldCommands.cpp`. Put new inspection or editing operations there.
Register them in the MCP catalog and cover the shared behavior in `project-debug-tests`.
The `player-command-parity` test checks the catalog against both routes. Explicit exceptions
cover channel negotiation, capture, synthetic input, host-driven frame advance and project lifecycle.

Launching DevOps without a channel gives the same local controls as Debug. A channel-driven
run or a fixed-step capture has its own update schedule and disables the local World command
provider. The existing deterministic capture and seed options remain available to development
builds. Only DevOps accepts `--dev-channel`. The Editor has its own independent MCP integration.

## Input handling

Hosts that implement other modal UI can use `Input::ReleaseAll()` to release held keys/buttons
once, discard pending presses, scroll, and movement, and retain the cursor position. The native
host also uses it on focus loss.
