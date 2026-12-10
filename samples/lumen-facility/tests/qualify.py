import argparse
import math
import re
import sys
import uuid
from pathlib import Path

project = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(project.parent / "scene-lab/tests"))
from qualify import Player, require


operator = "Facility operator"
ports = {"W": 76, "E": 884, "N": 339, "S": 501, "UP": 209, "DN": 143}
lift_x, bank_x = 754, 619


def at(player, x, y=302):
    player.call("set", id=player.entities()[operator], field="Transform2D.position", value=[x, y])
    player.step(2)


def touch(player, x, y=302):
    at(player, x, y)
    player.tap("E")


def room(player, expected):
    require(expected in player.entities(), f"Expected {expected}, found {list(player.entities())[:12]}.")


def through(player, side, expected):
    touch(player, ports[side])
    if side in ("UP", "DN"):
        player.step(30)
        flight = next((name for name in player.entities() if name.startswith("Stairwell ")), None)
        require(flight is not None, "Taking stairs skipped the walkable flight.")
        start = player.pose(operator)
        player.step(24)
        require(math.dist(player.pose(operator), start) < 1, "A stairwell moved the operator without input.")
        key = "D" if side == "UP" else "A"
        player.hold(key, 104)
        room(player, flight)
        mid = player.pose(operator)
        require((start[1] - mid[1]) * (1 if side == "UP" else -1) > 70,
                f"The operator did not traverse the slope: {start} to {mid}.")
        if expected == "Utility Hall" and not (player.output / "stair-flight.png").exists():
            player.capture("stair-flight")
        player.hold(key, 146)
        player.step(24)
    else:
        player.step(56)
    room(player, expected)


def lamps(player):
    return [player.entity(f"Ceiling fixture {i}")["Light2D"] for i in range(1, 5)]


def beam(player):
    return player.entity("Player flashlight")["Light2D"]["enabled"]


def ride(player, floor, expected, allowed=True, mouse=False):
    touch(player, lift_x)
    if mouse:
        player.call("cursor", x=640 + (floor - 2) * 62, y=380)
        player.call("mouse_button", button=0, down=True)
        player.call("cursor", x=970, y=180)
        player.step()
        player.call("mouse_button", button=0, down=False)
    else:
        player.tap(str(floor))
    player.step(64)
    room(player, expected)
    if not allowed:
        player.tap("E")


def pick(player, cell, height=302):
    x, _ = player.pose(cell)
    touch(player, x, height)
    require("Carried " + cell in player.entities(), f"Could not pick up {cell}.")
    require(not beam(player), "A large item did not block the flashlight.")


def mount(player, cell):
    touch(player, bank_x)
    require("Carried " + cell not in player.entities(), f"The bank did not install {cell}.")
    require(beam(player), "Installing a cell did not release the flashlight hand.")

def climb_test_rig(player):
    at(player, 484)
    for x, height in [(550, 246), (665, 190), (775, 134), (870, 80)]:
        ticks = math.ceil((x - player.pose(operator)[0]) / 4) + 2
        player.key("D", True)
        player.tap(32)
        player.step(ticks)
        player.key("D", False)
        player.step(49 - ticks)
        position = player.pose(operator)
        on_cell = height == 80 and abs(position[1] - 64) < 5
        require(abs(position[0] - x) < 34 and (abs(position[1] - height) < 5 or on_cell),
                f"The operator could not reach the catwalk landing {x}, {height}: {position}.")
    player.tap("E")
    require("Carried Power Cell F" in player.entities(), "The operator could not collect the catwalk cell.")


def refuel_from_reception(player, first=False):
    through(player, "DN", "Utility Hall")
    if first:
        through(player, "N", "Generator")
        touch(player, 586)
        require(not any(light["enabled"] for light in lamps(player)), "The empty generator started.")
        through(player, "S", "Utility Hall")
    through(player, "E", "Fuel Depot")
    if first:
        require(player.entity("Fuel canister")["RigidBody2D"]["type"] == 2, "The canister is not dynamic.")
        touch(player, 420)
    elif "Carried Fuel canister" not in player.entities():
        touch(player, 597)
    require("Carried Fuel canister" in player.entities() and not beam(player), "The canister did not occupy the hand.")
    touch(player, 597)
    through(player, "W", "Utility Hall")
    through(player, "N", "Generator")
    require(abs(player.pose(operator)[0] - 453) < 4, "The north door did not arrive at its south face.")
    touch(player, 586)
    require(all(light["enabled"] for light in lamps(player)), "The fueled generator left the room dark.")
    through(player, "S", "Utility Hall")
    require(abs(player.pose(operator)[0] - 387) < 4, "Returning did not arrive at the opposite face.")
    through(player, "UP", "Reception")


def check_fuel(player):
    room(player, "Infirmary")
    require(not beam(player) and not any(light["enabled"] for light in lamps(player)), "The run did not start dark.")
    player.capture("01-blackout")
    check_modal_input(player)
    player.key("D", True)
    player.step(41)
    player.key("D", False)
    player.tap("E")
    require(beam(player) and "Flashlight pickup" not in player.entities(), "The pickup on the table did not work.")
    player.capture("02-flashlight")
    through(player, "E", "Reception")
    player.tap(258)
    player.tap("S")
    player.capture("03-basement-map")
    player.tap(258)
    ride(player, 1, "Reception", allowed=False)
    touch(player, ports["UP"])
    player.step(56)
    room(player, "Reception")
    touch(player, ports["N"])
    player.step(56)
    room(player, "Reception")
    refuel_from_reception(player, first=True)
    player.capture("04-partial-power")

    player.step(10000)
    player.step(1150)
    require(player.entity("Elevator status light")["Shape"]["color"][:3] == [235, 100, 106],
            "The elevator stayed online after crossing 75% fuel.")
    intensities = []
    for _ in range(9):
        intensities.extend(light["intensity"] for light in lamps(player) if light["enabled"])
        player.step(12)
    require(min(intensities) < max(intensities) - .2, "Low fuel did not modulate the partial lights.")
    ride(player, 1, "Reception", allowed=False)
    through(player, "N", "Records")
    at(player, 585)
    player.tap("Q")
    player.step(34)
    require("Fuel canister" in player.entities(), "The canister could not be left behind the powered door.")
    through(player, "S", "Reception")
    player.capture("05-unstable-power")
    for _ in range(3):
        player.step(10000)
    player.step(2500)
    require(not any(light["enabled"] for light in lamps(player)), "Empty fuel left the lights on.")
    touch(player, ports["N"])
    player.step(56)
    room(player, "Reception")
    refuel_from_reception(player)
    at(player, 686)
    player.tap("Q")
    player.step(36)
    require("Fuel canister" in player.entities() and beam(player), "Dropping the canister did not restore the beam.")
    print("Verified blackout, flashlight, refill, 75% flicker and elevator cutoff, and zero-fuel door locks.", flush=True)


def check_modal_input(player):
    player.step(8)
    start = player.pose(operator)
    player.key("D", True)
    player.tap(258)
    player.step(12)
    require(math.dist(start, player.pose(operator)) < 1, "Movement leaked into the open map.")
    player.key("W", True)
    player.tap(258)
    player.step(22)
    require(math.dist(start, player.pose(operator)) < 1,
            "A held movement key or the map's browse key leaked after closing the map.")
    player.key("D", False)
    player.key("W", False)
    player.step(2)
    player.hold("D", 12)
    require(player.pose(operator)[0] > start[0] + 18, "A fresh press did not resume movement.")
    at(player, start[0])


def check_bank_and_puzzles(player):
    through(player, "N", "Records")
    require("Fuel canister" not in player.entities(), "The recovered canister duplicated in its previous room.")
    touch(player, 451)
    require("Pump Key" not in player.entities(), "The pump key did not enter the hotbar.")
    pick(player, "Power Cell A")
    through(player, "S", "Reception")
    ride(player, 2, "Reception", allowed=False)
    mount(player, "Power Cell A")
    ride(player, 2, "Reception", allowed=False)
    through(player, "E", "Security")
    touch(player, 678)
    require("Lab Pass" not in player.entities(), "The lab pass did not enter the hotbar.")
    through(player, "W", "Reception")
    through(player, "DN", "Utility Hall")
    through(player, "W", "Pump Room")
    pick(player, "Power Cell B")
    through(player, "E", "Utility Hall")
    through(player, "UP", "Reception")
    ride(player, 2, "Reception", allowed=False)
    mount(player, "Power Cell B")
    ride(player, 2, "Robotics", mouse=True)
    ride(player, 0, "Reception")
    through(player, "UP", "Diagnostics")
    through(player, "N", "Observation")
    pick(player, "Power Cell C")
    through(player, "S", "Diagnostics")
    mount(player, "Power Cell C")
    through(player, "E", "Cold Storage")
    pick(player, "Power Cell D", height=229)
    through(player, "W", "Diagnostics")
    mount(player, "Power Cell D")
    ride(player, 3, "Relay Hub")
    through(player, "DN", "Robotics")
    through(player, "E", "Workshop")
    pick(player, "Power Cell E")
    through(player, "W", "Robotics")
    mount(player, "Power Cell E")
    ride(player, 4, "Robotics", allowed=False)
    through(player, "N", "Test Rig")
    touch(player, 870)
    require("Power Cell F" in player.entities(), "The upper cell could be reached from deck level.")
    climb_test_rig(player)
    player.capture("06-catwalk-cell")
    through(player, "S", "Robotics")
    mount(player, "Power Cell F")
    ride(player, 4, "Control Lobby")
    touch(player, ports["N"])
    player.step(56)
    room(player, "Control Lobby")
    through(player, "DN", "Relay Hub")
    through(player, "N", "Signal Room")
    touch(player, 609, 245)
    require("Control Key" in player.entities(), "The control key was reachable with both relays off.")
    through(player, "S", "Relay Hub")
    through(player, "E", "Bypass")
    touch(player, 714)
    player.step(1690)
    through(player, "N", "Service Crossing")
    touch(player, 742)
    require(player.entity("Relay B switch")["Shape"]["color"][:3] == [247, 183, 87],
            "An expired prime could still latch relay B.")
    through(player, "S", "Bypass")
    touch(player, 714)
    through(player, "N", "Service Crossing")
    touch(player, 742)
    through(player, "W", "Signal Room")
    touch(player, 609, 245)
    require("Control Key" not in player.entities(), "The two relay feeds did not release the control key.")
    through(player, "S", "Relay Hub")
    through(player, "UP", "Control Lobby")
    through(player, "N", "Control Center")
    for _ in range(5):
        player.step(10000)
    require(not any(light["enabled"] for light in lamps(player)), "The top floor retained power after depletion.")
    touch(player, 592)
    require(not any(light["enabled"] for light in lamps(player)), "Unpowered control could complete the loop.")
    through(player, "S", "Control Lobby")
    ride(player, 0, "Control Lobby", allowed=False)
    for expected in ("Relay Hub", "Robotics", "Diagnostics", "Reception"):
        through(player, "DN", expected)
    pick(player, "Fuel canister")
    refuel_from_reception(player)
    ride(player, 4, "Control Lobby")
    through(player, "N", "Control Center")
    touch(player, 592)
    require(all(light["enabled"] and light["intensity"] > 1.7 for light in lamps(player)),
            "The control panel did not stabilize all lights.")
    player.step(10000)
    require(all(light["enabled"] and light["intensity"] > 1.7 for light in lamps(player)),
            "The control loop failed to retain stable lighting.")
    player.capture("07-control-restored")
    print("Verified six mounted cells, held-cell lift refusal, vertical cargo, both relays, the control lock and final power.",
          flush=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--player", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    output = args.output.resolve() / ("run-" + uuid.uuid4().hex[:12])
    output.mkdir(parents=True)
    with Player(args.player.resolve(), project, output) as player:
        check_fuel(player)
        check_bank_and_puzzles(player)
    log = (output / "player.log").read_text(encoding="utf-8", errors="replace")
    transfers = re.findall(r"Destination [0-9a-f]+: (preloaded|on-demand) scene", log)
    require(len(transfers) > 30 and all(transfer == "preloaded" for transfer in transfers),
            f"Expected preloaded destinations, found {transfers}.")
    print(f"{len(transfers)} preloaded transfers. {output}")


if __name__ == "__main__":
    main()
