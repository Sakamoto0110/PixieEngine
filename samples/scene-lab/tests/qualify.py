import argparse
import json
import math
import os
import re
from pathlib import Path
import subprocess
import sys
import time
import uuid


class Player:
    def __init__(self, executable, project, output, user_data=None):
        self.output = output
        self.channel = "lumen-lab-" + uuid.uuid4().hex[:12]
        self.pipe = None
        self.sequence = 0
        self.requests = []
        self.log = (output / "player.log").open("wb")
        # Route assertions use world coordinates. Captures can use the runner's framebuffer size.
        self.process = subprocess.Popen(
            [str(executable), "--project", str(project), "--dev-channel", self.channel,
             "--dev-capture-dir", str(output), "--dev-hidden", "on",
             "--fps", "60", "--vsync", "off",
             "--telemetry", "on", "--quit-after", "180"],
            cwd=output, stdout=self.log, stderr=subprocess.STDOUT,
            env={**os.environ, "PIXIE_USER_DATA": str(user_data or output / "user-data")},
        )
        deadline = time.monotonic() + 12
        try:
            while self.pipe is None:
                if self.process.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError(f"Player did not open its pipe. See {output / 'player.log'}")
                try:
                    self.pipe = open(r"\\.\pipe\pixie-" + self.channel, "r+b", buffering=0)
                except OSError:
                    time.sleep(.035)
            self.call("hello")
            self.call("pause")
        except BaseException:
            self.close()
            raise

    def close(self):
        if self.pipe:
            self.pipe.close()
            self.pipe = None
        if self.process.poll() is None:
            self.process.terminate()
        self.process.wait(timeout=10)
        self.log.close()
        (self.output / "requests.json").write_text(json.dumps(self.requests, indent=2), encoding="utf-8")

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def call(self, method, **params):
        self.sequence += 1
        data = {"jsonrpc": "2.0", "id": self.sequence, "method": "world." + method, "params": params}
        start = time.perf_counter()
        self.pipe.write((json.dumps(data, separators=(",", ":")) + "\n").encode())
        reply = self.pipe.readline()
        if not reply:
            raise RuntimeError(f"Player channel closed during {data['method']} "
                               f"(player exit status: {self.process.poll()}).")
        response = json.loads(reply)
        if response.get("id") != self.sequence or "error" in response:
            raise RuntimeError(response)
        result = response["result"]
        self.requests.append({"method": method, "params": params, "frame": result.get("frame"),
                              "millis": round((time.perf_counter() - start) * 1000, 3)})
        return result["value"]

    def key(self, key, down):
        self.call("key", key=ord(key) if isinstance(key, str) else key, down=down)

    def step(self, count=1):
        return self.call("step", count=count)

    def tap(self, key):
        self.key(key, True)
        self.step()
        self.key(key, False)

    def entities(self):
        return {entity["name"]: entity["id"] for entity in self.call("entities")["entities"]}

    def entity(self, name):
        entities = self.entities()
        return self.call("entity", id=entities[name])["components"]

    def pose(self, name="Lab operator"):
        return self.entity(name)["Transform2D"]["position"]

    def room(self):
        return int(self.entities()["Lab operator"][0], 16)

    def hold(self, key, ticks):
        self.key(key, True)
        self.step(ticks)
        self.key(key, False)

    def move_to(self, x, tolerance=13, ticks=400):
        attempts = 0
        while attempts < ticks:
            at = self.pose()[0]
            error = x - at
            if abs(error) <= tolerance:
                return
            batch = min(24, max(5, int(abs(error) / 4) - 3))
            self.hold("D" if error > 0 else "A", batch)
            attempts += batch
        raise AssertionError(f"Could not reach {x}; stopped at {self.pose()}")

    def capture(self, name):
        self.call("capture", name=name)


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def travel(player, key, room, max_ticks=450):
    player.key(key, True)
    try:
        for _ in range(0, max_ticks, 6):
            player.step(6)
            if player.room() == room:
                return
        raise AssertionError(f"Could not reach room {room}; at {player.pose()} in room {player.room()}.")
    finally:
        player.key(key, False)


def flashlight_enabled(player):
    return player.entity("Player flashlight")["Light2D"]["enabled"]


def check_carried_cell(player):
    original = player.entities()["Power cell"]
    require(player.entity("Power cell")["RigidBody2D"]["type"] == 2, "The loose cell was not dynamic.")
    player.tap("E")
    require("Carried power cell" not in player.entities(), "The player picked up a distant cell.")

    require(not flashlight_enabled(player), "The flashlight must start off.")
    player.tap("F")
    require(flashlight_enabled(player), "F did not switch on the flashlight.")
    player.move_to(player.pose("Access card")[0])
    player.tap("E")
    require("Access card" not in player.entities() and "Carried power cell" not in player.entities()
            and flashlight_enabled(player), "Pocketing the card did not keep the operator's hand free.")
    player.capture("01-flashlight-hotbar")

    player.move_to(395)
    player.tap("E")
    require(player.entities().get("Carried power cell") == original, "E did not pick up the cell.")
    require("RigidBody2D" not in player.entity("Carried power cell"), "The carried cell was still simulated.")
    require(not flashlight_enabled(player) and not player.entity("Player flashlight")["Shape"]["visible"],
            "The flashlight stayed out after the operator picked up a cell.")
    player.tap("F")
    require(not flashlight_enabled(player), "The operator switched on the flashlight with a full hand.")
    for direction, hand_offset in (("D", 17), ("A", -17)):
        player.hold(direction, 12)
        hand = player.pose("Carried power cell")
        operator = player.pose()
        require(abs(hand[0] - operator[0] - hand_offset) < .1 and abs(hand[1] - operator[1] - 4) < .1,
                f"The cell did not follow the moving operator's hand: {operator}, {hand}.")
    player.capture("01-cell-in-hand")

    player.hold("D", 225)
    require(player.room() == 2 and player.entities().get("Carried power cell") == original,
            "The carried cell was lost at the doorway.")
    require(not flashlight_enabled(player), "Crossing a doorway lit the flashlight with a full hand.")
    spare = player.entities()["Power cell"]
    player.move_to(510)
    player.tap("E")
    names = player.entities()
    require(names.get("Carried power cell") == original and names["Power cell"] == spare,
            "The operator took a second cell while their hand was full.")

    player.move_to(player.pose("Spare fuse")[0])
    player.tap("E")
    require("Spare fuse" not in player.entities() and player.entities().get("Carried power cell") == original
            and not flashlight_enabled(player), "Pocketing a fuse interfered with the carried cell.")
    player.capture("02-hotbar-fuse-selected")
    player.tap("3")
    player.capture("02-hotbar-card-selected")

    player.move_to(185)
    player.step(12)
    player.hold("D", 1)
    player.step(3)
    player.tap("Q")
    require("Carried power cell" not in player.entities(), "Q did not release the held cell.")
    require(flashlight_enabled(player), "Putting down the cell did not restore the flashlight.")
    require(math.cos(player.entity("Player flashlight")["Transform2D"]["rotation"]) > .9,
            "The flashlight did not face right with the operator.")
    released = player.call("entity", id=original)["components"]
    require(released["RigidBody2D"]["type"] == 2 and released["Collider2D"]["enabled"],
            "The released cell did not regain its collider and dynamic body.")
    player.step(36)
    dropped = player.call("entity", id=original)["components"]["Transform2D"]["position"]
    require(dropped[1] - released["Transform2D"]["position"][1] > 8 and 300 < dropped[1] < 305,
            f"The released cell did not fall to the deck: {released}, {dropped}.")
    player.capture("02-cell-placed")

    travel(player, "A", 1)
    require(original not in player.entities().values(), "The dropped cell was duplicated in its original room.")
    require("Access card" not in player.entities() and flashlight_enabled(player),
            "Returning to Entry Corridor restored the collected card or lost the flashlight state.")
    require(math.cos(player.entity("Player flashlight")["Transform2D"]["rotation"]) < -.9,
            "The flashlight did not face left with the operator.")
    travel(player, "D", 2)
    require("Spare fuse" not in player.entities(), "The collected fuse reappeared on returning to Access Control.")
    restored = player.call("entity", id=original)["components"]["Transform2D"]["position"]
    require(math.dist(restored, dropped) < 1, f"The cell moved after leaving the room: {dropped}, {restored}.")
    player.move_to(restored[0] - 20)
    player.tap("E")
    require(player.entities().get("Carried power cell") == original, "The placed cell could not be picked up again.")
    require(not flashlight_enabled(player), "Picking the cell back up did not block the flashlight.")
    print("One visible cell carried, put down and recovered across room transitions.", flush=True)
    print("Flashlight direction, blocked hand, resume and hotbar pickups survived room changes.", flush=True)


def start_route(player):
    assert player.room() == 1
    player.capture("01-entry")
    check_carried_cell(player)
    player.capture("02-access-closed")
    player.move_to(380)
    jump_right(player, 70)
    player.move_to(930)
    player.tap("E")
    player.step(30)
    player.capture("03-access-open")
    require(player.entity("Access indicator")["Shape"]["color"][1] > 200, "The access indicator did not turn green.")
    player.hold("D", 65)
    require(player.room() == 3, "The switch door did not lead from room 2 to room 3.")
    require(player.entity("Previous access indicator")["Shape"]["color"][1] > 200,
            "Room 3 did not show the persisted access state.")
    player.capture("04-load-test")


def jump_right(player, ticks):
    player.key("D", True)
    player.tap(32)
    player.step(ticks)
    player.key("D", False)


def reach_upper_platforms(player):
    player.hold("D", 39)
    jump_right(player, 45)
    jump_right(player, 33)
    player.step(28)


def lamps(player):
    return [player.entity(name)["Light2D"] for name in player.entities() if name.startswith("Ceiling lamp ")]


def barrier_closed(player):
    return player.entity("Exit barrier")["Collider2D"]["enabled"]


def push_crate_to(player, key, target):
    direction = 1 if key == "D" else -1
    try:
        player.key(key, True)
        for _ in range(60):
            player.step(4)
            x, y = player.pose("Dynamic crate")
            require(abs(y - 290) < 1, f"The crate sank or jumped while crossing the plate at {(x, y)}.")
            if direction * (x - target) >= 0:
                return
        raise AssertionError(f"The crate jammed on its way to {target} at {(x, y)}.")
    finally:
        player.key(key, False)
        player.step(15)


def jump_past_crate(player, direction):
    player.key(direction, True)
    player.tap(32)
    player.step(47)
    player.key(direction, False)
    player.step(15)


def check_plate_recovery(player):
    push_crate_to(player, "D", 983)
    player.step(35)
    require(barrier_closed(player), "The shutter stayed open after the crate left the right edge.")
    jump_past_crate(player, "D")
    push_crate_to(player, "A", 875)
    player.step(33)
    require(not barrier_closed(player), "Returning the crate from the right did not reopen the shutter.")

    push_crate_to(player, "A", 773)
    player.step(35)
    require(barrier_closed(player), "The shutter stayed open after the crate left the left edge.")
    jump_past_crate(player, "A")
    push_crate_to(player, "D", 875)
    player.step(33)
    require(not barrier_closed(player), "Returning the crate from the left did not reopen the shutter.")


def pendulum_pose(player):
    return player.entity("Test pendulum")["Transform2D"]


def check_pendulum_impact(player):
    ids = player.entities()
    player.call("set", id=ids["Lab operator"], field="Transform2D.position", value=[465, 285])
    pivot_x, pivot_y = player.pose("Pendulum mount")
    angle = -.65
    player.call("set", id=ids["Test pendulum"], field="Transform2D.position",
                value=[pivot_x - 340 * math.sin(angle), pivot_y + 340 * math.cos(angle)])
    player.call("set", id=ids["Test pendulum"], field="Transform2D.rotation", value=angle)
    player.step(100)
    moved = 465 - player.pose()[0]
    rebound = pendulum_pose(player)["rotation"]
    require(moved > 15 and rebound < -.11,
            f"The swinging pendulum braked against the player: displacement={moved:.3f}, rebound={rebound:.3f}.")
    player.capture("13-pendulum-impact")
    print(f"Pendulum impact moved the player {moved:.1f} units. Rebound angle {math.degrees(rebound):.1f} degrees.",
          flush=True)


def check_pendulum_room(player):
    player.hold("D", 125)
    require(player.room() == 5, "The powered door did not lead to Pendulum Bay.")
    require(all(lamp["enabled"] for lamp in lamps(player)), "The occupied bay was unlit.")
    player.capture("10-pendulum-ready")

    pivot = player.pose("Pendulum mount")
    player.key("D", True)
    try:
        for _ in range(60):
            player.step(4)
            bob = pendulum_pose(player)
            if abs(bob["rotation"]) > .15:
                break
        else:
            raise AssertionError("The player could not make the pendulum swing.")
    finally:
        player.key("D", False)

    x, y = bob["position"]
    angle = bob["rotation"]
    joint_at = (x + 340 * math.sin(angle), y - 340 * math.cos(angle))
    require(math.dist(pivot, joint_at) < 1.5, f"The pendulum lost its pivot: {joint_at}.")
    player.capture("11-pendulum-swing")

    player.move_to(80, tolerance=7)
    player.step(10)
    before = pendulum_pose(player)
    for _ in range(70):
        player.step(4)
        following = pendulum_pose(player)
        angle_change = following["rotation"] - before["rotation"]
        before = following
        if abs(angle_change) > .009:
            break
    else:
        raise AssertionError(f"The pendulum stopped before the return test: {before}.")
    player.key("A", True)
    try:
        for _ in range(35):
            player.step()
            if player.room() == 4:
                break
            before = pendulum_pose(player)
        else:
            raise AssertionError("The pendulum room did not return to the power room.")
    finally:
        player.key("A", False)

    player.key("D", True)
    try:
        for _ in range(24):
            player.step()
            if player.room() == 5:
                break
        else:
            raise AssertionError("The pendulum room did not reopen.")
    finally:
        player.key("D", False)
    after = pendulum_pose(player)
    require(abs(after["rotation"] - before["rotation"]) < .06
            and math.dist(after["position"], before["position"]) < 10,
            f"The pendulum pose was not retained: {before}, {after}.")
    restored_speed = player.entity("Test pendulum")["RigidBody2D"]["initialAngularVelocity"]
    require(abs(restored_speed) > .01,
            f"The round trip did not capture a moving pendulum: {before}, {after}, {restored_speed}.")
    player.step(6)
    advanced = pendulum_pose(player)
    predicted = after["rotation"] + restored_speed * .1
    require(abs(advanced["rotation"] - predicted) < .04,
            f"The restored angular velocity was not applied: {restored_speed}, {advanced}.")
    player.capture("12-pendulum-restored")
    player.tap("R")
    player.step(4)
    require(abs(pendulum_pose(player)["rotation"]) < .01, "Reset did not restore the pendulum.")
    check_pendulum_impact(player)


def ride_elevator(player, key, room):
    player.move_to(620)
    player.tap(key)
    for _ in range(20):
        player.step(4)
        if player.room() == room:
            require(abs(player.pose()[0] - 620) < 16 and 218 < player.pose()[1] < 235,
                    f"The elevator did not arrive in the cabin: {player.pose()}.")
            player.step(24)
            return
    raise AssertionError(f"The elevator did not reach room {room}.")


def check_floors(player):
    player.tap("R")
    player.move_to(444)
    jump_right(player, 64)
    travel(player, "D", 6)
    cell = player.entities()["Carried power cell"]
    player.move_to(315)
    jump_right(player, 62)
    player.move_to(620)
    player.tap("2")
    player.step(40)
    require(player.room() == 6, "The elevator operated with an empty socket.")

    travel(player, "D", 7)
    at = player.pose()
    require(at[0] < 135 and at[1] < 163, f"The stairs did not arrive at the upper landing: {at}.")
    require(player.entities()["Carried power cell"] == cell, "The cell was lost on the stairs.")
    player.capture("14-machinery-stairs")

    player.move_to(player.pose("Elevator socket A")[0])
    require(all(player.entity(f"Socket indicator {slot}")["Shape"]["color"][:3] == [255, 188, 78]
                for slot in ("A", "B")), "Empty sockets must show amber indicators.")
    player.capture("14-machinery-sockets")
    player.tap("E")
    require(player.entities().get("Installed power cell A") == cell and "Carried power cell" not in player.entities(),
            "The first socket did not accept the carried cell.")
    require(flashlight_enabled(player), "Installing the first cell did not free the flashlight hand.")
    require(player.entity("Socket indicator A")["Shape"]["color"][:3] == [85, 244, 160],
            "The occupied socket indicator did not turn green.")
    player.move_to(620)
    player.tap("2")
    player.step(40)
    require(player.room() == 7 and player.entity("Elevator indicator")["Shape"]["color"][0] > 200,
            "The elevator accepted an incomplete set of batteries.")

    travel(player, "D", 8)
    at = player.pose()
    require(at[0] < 135 and at[1] < 163, f"The core stair landing was wrong: {at}.")
    player.capture("15-core-stair-arrival")
    second_cell = player.entities()["Power cell"]
    player.move_to(808)
    player.tap("E")
    require(player.entities().get("Carried power cell") == second_cell, "The core battery could not be picked up.")
    travel(player, "A", 7)
    at = player.pose()
    require(at[0] > 1100 and at[1] > 295, f"The ascent did not return to the lower landing: {at}.")
    require(player.entities().get("Installed power cell A") == cell, "The first installed cell did not persist.")
    player.move_to(player.pose("Elevator socket B")[0])
    player.tap("E")
    require(player.entities().get("Installed power cell B") == second_cell and
            player.entity("Elevator indicator")["Shape"]["color"][1] > 200,
            "Filling both sockets did not power the elevator.")
    require(all(player.entity(f"Socket indicator {slot}")["Shape"]["color"][:3] == [85, 244, 160]
                for slot in ("A", "B")), "Both installed sockets must show green after revisiting Machinery.")
    player.capture("14-machinery-powered")

    ride_elevator(player, "2", 8)
    player.capture("16-core-elevator-arrival")
    player.move_to(1013)
    player.tap("E")
    player.step(37)
    require(all(lamp["enabled"] for lamp in lamps(player)), "The core did not restore the lights.")
    player.capture("17-core-online")
    ride_elevator(player, "0", 6)
    require(all(lamp["enabled"] for lamp in lamps(player)), "Core power did not reach the ground floor.")
    print("Three floors verified by stairs and elevator. Both socket cells and arrival positions persisted.",
          flush=True)


def qualify(player):
    start_route(player)
    require(lamps(player) and all(not lamp["enabled"] for lamp in lamps(player)), "Load-test lamps must start off.")

    reach_upper_platforms(player)
    jump_right(player, 23)
    player.step(40)
    jump_right(player, 56)
    player.step(43)
    require(not barrier_closed(player), "Standing on the plate did not open the shutter.")
    require(abs(player.pose("Dynamic crate")[0] - 722) < 3, "The crate moved during the player-only test.")
    player.capture("05-player-load")
    player.hold("D", 165)
    require(player.room() == 3 and barrier_closed(player), "The operator reached room 4 without leaving the crate on the plate.")

    player.tap("R")
    player.step(5)
    reach_upper_platforms(player)
    jump_right(player, 43)
    player.hold("D", 70)
    player.step(45)
    loaded_crate = player.pose("Dynamic crate")
    require(850 < loaded_crate[0] < 910 and 287 < loaded_crate[1] < 293 and not barrier_closed(player),
            f"Physics did not settle the crate on the plate: {loaded_crate}")
    check_plate_recovery(player)
    loaded_crate = player.pose("Dynamic crate")
    player.capture("06-crate-load")
    jump_right(player, 65)
    player.hold("D", 105)
    require(player.room() == 4, "The loaded plate did not allow traversal to room 4.")
    require(lamps(player) and all(not lamp["enabled"] for lamp in lamps(player)), "Power room lights start on.")
    fixture_name = "Ceiling lamp 180"
    fixture = player.entity(fixture_name)
    require(fixture["Shape"]["size"][0] == 36 and -55 < fixture["Transform2D"]["position"][1] < -53,
            "The fixture was not shortened and lowered.")
    initial_angle = fixture["Transform2D"]["rotation"]
    player.step(90)
    angle = player.entity(fixture_name)["Transform2D"]["rotation"]
    require(abs(angle) <= .017 and abs(initial_angle - angle) > .006,
            f"The fixture did not sway subtly: {initial_angle}, {angle}.")
    player.move_to(435)
    player.capture("07-power-off")
    player.tap("E")
    player.step(33)
    powered = lamps(player)
    require(len(powered) >= 3 and all(lamp["enabled"] and lamp["intensity"] > 1.75 for lamp in powered),
            "The lever failed to bring every ceiling light to full intensity.")
    player.capture("08-power-on")

    player.hold("A", 125)
    require(player.room() == 3, "The power room entry did not lead back to room 3.")
    restored_crate = player.pose("Dynamic crate")
    require(all(abs(a - b) < 0.4 for a, b in zip(restored_crate, loaded_crate)) and not barrier_closed(player),
            f"Room 3 did not restore the loaded plate: {restored_crate}")
    require(all(not lamp["enabled"] for lamp in lamps(player)), "The power objective affected other rooms.")
    player.capture("09-room-restored")
    player.hold("D", 30)
    require(player.room() == 4 and all(lamp["enabled"] for lamp in lamps(player)),
            "The completed objective did not survive a round trip.")
    player.tap("R")
    player.step(4)
    require(all(not lamp["enabled"] for lamp in lamps(player)), "Reset did not restore the initial power state.")
    player.move_to(435)
    player.tap("E")
    player.step(33)
    check_pendulum_room(player)
    check_floors(player)
    print(f"Eight-room route passed. Crate restored at {restored_crate}. "
          f"All {len(powered)} ceiling lights and the pendulum return verified.", flush=True)


def qualify_checkpoints(executable, project, output):
    save_run = output / "save"
    reload_run = output / "reload"
    save_run.mkdir()
    reload_run.mkdir()
    user_data = output / "user-data"
    slot = user_data / "Lumen Lab" / "checkpoint.json"
    save_key, load_key = 294, 298  # F5 and F9

    def check_restore(player, position, cell):
        require(player.room() == 3, "The checkpoint opened the wrong room.")
        require(math.dist(player.pose(), position) < 1, "The checkpoint lost the operator's position.")
        require(player.entities().get("Carried power cell") == cell, "The checkpoint lost the carried cell.")
        require(not flashlight_enabled(player), "The flashlight must stay hidden while carrying the saved cell.")
        require(player.entity("Previous access indicator")["Shape"]["color"][1] > 200,
                "The checkpoint lost the completed access puzzle.")

    with Player(executable, project, save_run, user_data) as player:
        player.tap(load_key)
        require(player.room() == 1 and not slot.exists(), "Loading an empty slot changed the game.")
        start_route(player)
        player.move_to(260)
        player.step(20)
        cell = player.entities()["Carried power cell"]
        player.tap(save_key)
        require(slot.is_file(), "F5 did not create a checkpoint file.")
        position = player.pose()
        player.tap("R")
        player.tap("Q")
        require(math.dist(player.pose(), position) > 20 and "Carried power cell" not in player.entities(),
                "The setup failed to change the in-memory position and inventory.")
        player.tap(load_key)
        player.step(2)
        check_restore(player, position, cell)

    with Player(executable, project, reload_run, user_data) as player:
        require(player.room() == 1 and "Access card" in player.entities(), "The second process did not start fresh.")
        player.tap(load_key)
        for _ in range(30):
            if player.room() == 3:
                break
            player.step()
        check_restore(player, position, cell)
        player.capture("checkpoint-restored")
        travel(player, "A", 2)
        require(not barrier_closed(player) and "Spare fuse" not in player.entities(),
                "Restoring the checkpoint lost the latch or the collected fuse.")
        # Jump over the loose power cell while backtracking to Entry Corridor.
        for _ in range(5):
            player.key("A", True)
            player.tap(32)
            player.step(54)
            if player.room() == 1:
                break
        player.key("A", False)
        require(player.room() == 1, f"Could not return to Entry Corridor from {player.pose()}.")
        require("Access card" not in player.entities(), "Restoring the checkpoint lost the collected card.")
        player.tap("Q")
        require(flashlight_enabled(player), "The restored flashlight setting did not return after dropping the cell.")

        document = json.loads(slot.read_text(encoding="utf-8"))
        document["payload"] = "invalid Lumen Lab progress"
        slot.write_text(json.dumps(document), encoding="utf-8")
        player.tap(load_key)
        player.step(3)
        require(player.room() == 1 and "Access card" not in player.entities(),
                "An invalid checkpoint changed the live game.")

    save_log = (save_run / "player.log").read_text(encoding="utf-8", errors="replace")
    reload_log = (reload_run / "player.log").read_text(encoding="utf-8", errors="replace")
    require(all(message in save_log for message in ("No checkpoint saved", "Checkpoint saved", "Checkpoint loaded")),
            "The player did not report missing, saved and restored checkpoints.")
    require("Checkpoint loaded" in reload_log and "Invalid Lumen Lab checkpoint" in reload_log,
            "The restarted player did not report both a valid and an invalid load.")
    print(f"Same-room and process-restart checkpoint restores verified at {position}. {output}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--player", type=Path, required=True)
    parser.add_argument("--project", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--checkpoints", action="store_true")
    args = parser.parse_args()
    output = args.output.resolve()
    if output.exists():
        output = output / ("run-" + uuid.uuid4().hex[:12])
    output.mkdir(parents=True)
    if args.checkpoints:
        qualify_checkpoints(args.player.resolve(), args.project.resolve(), output)
        return
    log_path = output / "player.log"
    try:
        with Player(args.player.resolve(), args.project.resolve(), output) as player:
            qualify(player)
    except Exception:
        if log_path.is_file():
            print(log_path.read_text(encoding="utf-8", errors="replace"), file=sys.stderr, end="")
        raise
    log = log_path.read_text(encoding="utf-8", errors="replace")
    transitions = re.findall(r"Destination [0-9a-f]+: (preloaded|on-demand) scene, ([0-9.]+) ms ready", log)
    require(len(transitions) == 16 and all(source == "preloaded" for source, _ in transitions),
            f"Every transfer to an adjacent room must consume its preload: {transitions}")
    require(log.count("Audio playback device ready") == 1, "The session did not keep one audio device across rooms.")
    for name in ("button", "shutter", "plate", "power", "impact"):
        require(f"Lumen Lab audio cue: audio/{name}.wav" in log, f"The {name} cue did not start.")
    require(log.count("Lumen Lab audio cue: audio/pickup.wav") == 5,
            "The pickup sound did not play once per successful pickup.")
    milliseconds = [float(duration) for _, duration in transitions]
    print(f"{len(milliseconds)} preloaded transfers, {min(milliseconds):.3f} to {max(milliseconds):.3f} ms. {output}")


if __name__ == "__main__":
    main()

