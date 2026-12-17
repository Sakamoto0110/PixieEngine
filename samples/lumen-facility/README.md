# Lumen Lab Facility

A twenty-room laboratory campaign on floors −1 through 4, with five walkable
stairwells. The campaign begins
in a dark infirmary. Take the flashlight from the table and use the Reception
stairs to investigate the basement.

| Input | Action |
| --- | --- |
| A / D or left / right | Move |
| Space or W | Jump |
| E | Use a nearby door, pick up an item or interact with equipment |
| Q | Put down the item in hand |
| F | Toggle the flashlight |
| 3–6 | Select a hotbar slot |
| Tab | Open or close the map |
| W / S in the map | Browse floors |
| 0–4 or click in the elevator panel | Select an available stop |
| M | Mute or unmute |

The minimap shows the current room and the compass stays fixed. North/south
connections run across depth, east/west connections run along the floor, and
stairs connect floors. Paired entrances have the same passage number and separate
arrival positions. Press E near a stair marker and walk the flight to reach the
next landing. The map pauses the fuel clock while open.

Bring the canister from the Fuel Depot to the tank, fill it and pour the fuel
into the generator. A full tank lasts 12 minutes of play. At 75% fuel and below,
the partial lighting begins to fluctuate and the elevator stops accepting new
rides. A ride already underway finishes. At zero fuel, partial lights and powered
entrances shut down. Gate exits remain available for evacuation and the stairs
let the operator return to the basement. Upper stairs open for ascent after a
visit to that landing or a higher one. During a blackout the depot tank can
recover the canister if it was left elsewhere.

The generator gives the elevator access to floors 0 and 1. Each two cells
installed permanently in the cabin bank extend its range by one floor. A loose
or carried cell does not extend the range. Keys go into the hotbar and are used
automatically at matching locks. A carried canister or cell occupies the hand,
and putting it down or installing it restores the flashlight's previous setting.

Exploration includes powered and keyed routes, side rooms and a vertical test rig.
Prime relay A in Bypass and latch relay B in Service Crossing within 27 seconds
to release the control key. The completed control route
connects the six installed cells to the generator and stabilizes facility power.

The development build provides the `lumen-facility-route` CTest. It exercises the
campaign through the development channel and captures the map and key stages.

The game-owned helpers in `src/ui/` share screen layout, buttons, status bars,
and hotbar slots across HUD views. Their style is supplied by the game. They use
the public `ScreenCanvas` and viewport-local pointer input, so themes can add
project assets with the same coordinates. Hit testing uses the position recorded
at the press. `FacilityInput.hpp` defines semantic keyboard actions and their
display labels. The map and elevator capture gameplay input, and returning to
gameplay waits for held keys to be released before accepting them again.
