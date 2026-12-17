#include "FacilityDrawing.hpp"
#include "FacilityInput.hpp"

#include "pixie/core/FrameTime.hpp"
#include "pixie/runtime/AudioPlayer.hpp"
#include "pixie/runtime/Lighting2D.hpp"
#include "pixie/runtime/Name.hpp"
#include "pixie/runtime/Project.hpp"
#include "pixie/runtime/Scene.hpp"
#include "pixie/runtime/SceneMovement2D.hpp"
#include "pixie/runtime/Shape.hpp"
#include "pixie/runtime/Sprite.hpp"
#include "pixie/runtime/Transform2D.hpp"
#include "pixie/runtime/World.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace pixie {
namespace facility {
namespace {

constexpr std::uint64_t liftArrival = links.size() + 1;
constexpr std::uint64_t upperStairArrival = liftArrival + 1;
constexpr double upperStairPlayerY = 94;
constexpr double lowerStairExitX = 53;
constexpr double upperStairExitX = 907;
constexpr auto gearId = 0xe100000000000000ULL;
constexpr std::array<std::string_view, 2> relayNames{"Relay A switch", "Relay B switch"};
constexpr std::array<double, 4> lightPositions{139, 365, 594, 818};

Run run;

struct Portal {
    std::size_t index;
    Direction side;
    Entity indicator;
    const StairInfo* stairs;
};

struct Travel {
    Room room;
    std::uint64_t arrival;
    double countdown;
    bool requested = false;
};

enum class Interaction {
    None, Door, Elevator, Bank, Generator, Tank, Flashlight, Cargo, Key, Relay, Control,
};

enum class Overlay { Gameplay, Map, Lift };

struct Target {
    Interaction kind = Interaction::None;
    std::size_t index = 0;
};

Entity Find(World& world, std::string_view name) {
    for (auto [id, label] : world.Registry().view<const pixie::Name>().each())
        if (label.value == name) return world.Wrap(id);
    return {};
}

pxPoint Position(Entity entity) { return entity.Get<Transform2D>().position; }

bool Near(pxPoint at, double x) {
    return std::abs(at.x - x) <= interactionReach && std::abs(at.y - playerY) <= 42;
}

bool Near(pxPoint at, Entity entity) {
    if (!entity) return false;
    const auto target = Position(entity);
    return std::abs(at.x - target.x) <= interactionReach && std::abs(at.y - target.y) <= 60;
}

void Style(Entity entity, pxVec2 halfSize, pxColorRgba color, double glow = 0) {
    entity.Add<Shape>(Shape{ShapeKind::Quad, halfSize, color});
    if (glow > 0) entity.Add<Emission2D>() = {color, glow};
}

Entity Box(World& world, std::string_view name, pxPoint at, pxVec2 size, pxColorRgba color, double glow = 0) {
    auto entity = world.Create(name);
    entity.Add<Transform2D>().position = at;
    Style(entity, size, color, glow);
    return entity;
}

void Backdrop(World& world, pxPoint at, pxVec2 scale, pxColorRgba color, int layer) {
    auto entity = world.Create("Inset");
    auto& transform = entity.Add<Transform2D>();
    transform.position = at;
    transform.scale = scale;
    auto& sprite = entity.Add<Sprite>();
    sprite.image = "images/white-pixel.png";
    sprite.color = color;
    sprite.layer = layer;
}

void SetIndicator(Entity entity, pxColorRgba color) {
    entity.Get<Shape>().color = color;
    entity.Get<Emission2D>().color = color;
}

void Play(World& world, std::string_view sound, float gain = .62f) {
    if (auto* audio = SceneAudio(world)) audio->Play(sound, gain);
}

class Facility final : public Project {
public:
    std::string_view Name() const override { return "Lumen Lab Facility"; }
    pxColorRgba Background() const override { return {9, 17, 26}; }
    bool PolygonAntialiasing() const override { return true; }

    void Build(World& world, Camera2D& camera) override {
        const auto destination = ActiveDestination(world);
        for (std::size_t i = 0; i < rooms.size(); ++i)
            if (Destination(static_cast<Room>(i)) == destination) room_ = static_cast<Room>(i);
        const auto transition = LatestDestinationTransition(world);
        if (transition.status == DestinationTransitionStatus::None && room_ == Room::Infirmary) run = {};
        run.visited[Index(room_)] = true;
        run.foundGenerator = run.foundGenerator || room_ == Room::Generator;
        floor_ = Info(room_).floor;
        hasLift_ = floor_ >= 0 && liftStops[static_cast<std::size_t>(floor_)] == room_;
        const auto stairwell = std::ranges::find(stairwells, room_, &StairInfo::room);
        if (stairwell != stairwells.end()) stairwell_ = &*stairwell;
        player_ = Find(world, "Facility operator");
        if (!player_) return;
        player_.Add<CharacterCommand2D>();
        if (stairwell_) {
            const bool fromUpper = transition.arrival == upperStairArrival;
            player_.Get<Transform2D>().position = fromUpper ? pxPoint{865, upperStairPlayerY} : pxPoint{95, playerY};
            facing_ = fromUpper ? -1 : 1;
        } else if (transition.arrival == liftArrival) {
            player_.Get<Transform2D>().position = {liftX - 32, playerY};
            facing_ = -1;
        } else if (transition.arrival > 0 && transition.arrival <= links.size()) {
            const auto& link = links[transition.arrival - 1];
            const auto face = link.from == room_ ? link.direction : Opposite(link.direction);
            facing_ = face == Direction::East || face == Direction::South ? -1.0 : 1.0;
            player_.Get<Transform2D>().position = {PortalX(face) + 48 * facing_, playerY};
        }
        arrivalFade_ = transition.status == DestinationTransitionStatus::Completed ? .18 : 0;
        BuildPortals(world);
        BuildEquipment(world);
        BuildLighting(world);
        SetCamera(camera, true);
        UpdateEquipment(world);
        UpdateFixtures(0);
        world.AddSystem(SystemPhase::PostUpdate, "Facility state and transitions",
            [this](World& current, const FrameTime& time, const Input&) { Update(current, time.delta); });
    }

    void BeforeStep(World& world, Camera2D& camera, const Input& input) override {
        if (!player_) return;
        controls_.BeginUpdate(input);
        SetCamera(camera, false);
        auto& command = player_.Get<CharacterCommand2D>();
        command = {};
        if (!audioStarted_) {
            audioStarted_ = true;
            if (auto* audio = SceneAudio(world)) {
                audio->SetVolume(run.muted ? 0.0f : .19f);
                audio->Loop(ambience, .36f);
            }
        }
        if (controls_.Pressed(input, Control::Mute)) {
            run.muted = !run.muted;
            if (auto* audio = SceneAudio(world)) audio->SetVolume(run.muted ? 0.0f : .19f);
        }
        if (travel_) return;
        if (controls_.Pressed(input, Control::Map)) {
            SetOverlay(overlay_ == Overlay::Map ? Overlay::Gameplay : Overlay::Map, input);
            mapFloor_ = Info(MapLocation()).floor;
            return;
        }
        if (overlay_ == Overlay::Map) {
            if (controls_.Pressed(input, Control::Close)) SetOverlay(Overlay::Gameplay, input);
            else if (controls_.Pressed(input, Control::MapUp)) mapFloor_ = std::min(highestFloor, mapFloor_ + 1);
            else if (controls_.Pressed(input, Control::MapDown)) mapFloor_ = std::max(lowestFloor, mapFloor_ - 1);
            return;
        }
        if (overlay_ == Overlay::Lift) {
            HandleLift(input, world, camera);
            return;
        }
        const bool left = controls_.Down(input, Control::Left);
        const bool right = controls_.Down(input, Control::Right);
        command.horizontal = static_cast<double>(right) - static_cast<double>(left);
        command.jumpPressed = controls_.Pressed(input, Control::Jump);
        if (command.horizontal != 0) facing_ = command.horizontal;
        if (controls_.Pressed(input, Control::Flashlight) && run.flashlight && !run.hand) run.beam = !run.beam;
        for (std::size_t i = 0; i < hotbarControls.size(); ++i)
            if (controls_.Pressed(input, hotbarControls[i])) run.selected = i;
        if (controls_.Pressed(input, Control::Drop) && run.hand) Drop(world);
        else if (controls_.Pressed(input, Control::Interact)) Interact(world, TargetAt(Position(player_)), input);
    }

    void DrawScreen(World&, ScreenCanvas& screen) override {
        if (!player_) return;
        if (overlay_ == Overlay::Map) {
            DrawMap(screen, run, MapLocation(), mapFloor_);
            return;
        }
        if (overlay_ == Overlay::Lift) {
            DrawLift(screen, run, floor_);
            return;
        }
        if (travel_ || arrivalFade_ > 0) {
            const double alpha = travel_ ? (travel_->requested ? .98 : std::clamp((.15 - travel_->countdown) / .15, 0.0, .98))
                : std::clamp(arrivalFade_ / .18, 0.0, .98);
            screen.Rect({0, 0}, screen.Size(), {8, 15, 24, static_cast<std::uint8_t>(alpha * 255)});
            return;
        }
        for (const auto& portal : portals_) {
            const auto direction = std::string(directionLabels[static_cast<std::size_t>(portal.side)]);
            const auto name = portal.stairs ? direction + " TO " + std::to_string(Info(Other(portal)).floor)
                                           : direction + "  P-" + std::to_string(portal.index + 1);
            DrawSign(screen, {PortalX(portal.side), 169}, name, DoorOpen(portal) ? teal : amber);
        }
        if (stairwell_) {
            DrawSign(screen, {78, 193}, std::to_string(Info(stairwell_->lower).floor) + "  /  "
                + std::string(Info(stairwell_->lower).name), teal);
            DrawSign(screen, {883, 11}, std::to_string(Info(stairwell_->upper).floor) + "  /  "
                + std::string(Info(stairwell_->upper).name), teal);
        }
        if (hasLift_) {
            DrawSign(screen, {liftX, 148}, "ELEVATOR", run.LiftOnline() ? teal : amber);
            DrawSign(screen, {bankX, 227}, "CELL BANK", teal);
        }
        DrawHud(screen, run, room_, Hint(TargetAt(Position(player_))));
        DrawMinimap(screen, run, MapLocation());
    }

private:
    void SetOverlay(Overlay overlay, const Input& input) {
        overlay_ = overlay;
        controls_.BlockHeld(input);
        player_.Get<CharacterCommand2D>() = {};
    }

    Room MapLocation() const {
        if (!stairwell_) return room_;
        return Position(player_).y < (playerY + upperStairPlayerY) * .5
            ? stairwell_->upper : stairwell_->lower;
    }

    Room Other(const Portal& portal) const {
        const auto& link = links[portal.index];
        return room_ == link.from ? link.to : link.from;
    }

    bool DoorOpen(const Portal& portal) const {
        const auto& link = links[portal.index];
        if (room_ == link.to) return true;
        switch (link.lock) {
        case Lock::Free: return true;
        case Lock::Power: return run.HasPower();
        case Lock::PumpKey: return run.HasPower() && run.keys[0];
        case Lock::LabPass: return run.HasPower() && run.keys[1];
        case Lock::ControlKey: return run.HasPower() && run.keys[2];
        case Lock::ReachedFloor: return run.ReachedFloor(Info(link.to).floor);
        }
        return false;
    }

    void BuildPortals(World& world) {
        if (stairwell_) {
            const std::array neighbors{Destination(stairwell_->lower), Destination(stairwell_->upper)};
            SetDestinationPreloadTargets(world, neighbors);
            return;
        }
        std::vector<DestinationId> neighbors;
        const auto addNeighbor = [&](Room target) {
            const auto id = Destination(target);
            if (std::ranges::find(neighbors, id) == neighbors.end()) neighbors.push_back(id);
        };
        for (std::size_t i = 0; i < links.size(); ++i) {
            const auto& link = links[i];
            if (room_ != link.from && room_ != link.to) continue;
            const auto side = room_ == link.from ? link.direction : Opposite(link.direction);
            const auto x = PortalX(side);
            const auto stairs = std::ranges::find(stairwells, i, &StairInfo::link);
            const StairInfo* flight = stairs == stairwells.end() ? nullptr : &*stairs;
            if (flight) {
                const double ramp = side == Direction::Up ? -1 : 1;
                for (int step = -1; step <= 1; ++step)
                    Box(world, "Stair entry tread", {x + step * 13, 306 + step * 8 * ramp},
                        {6.5, 3}, {103, 148, 167}, .2);
                Box(world, "Stair entry rail", {x, 270}, {22, 2}, {103, 148, 167}, .25);
            } else {
                Backdrop(world, {x, 258}, {67, 136}, {65, 96, 109}, -26);
                Backdrop(world, {x, 261}, {59, 130}, {15, 27, 41}, -25);
            }
            const auto lamp = Box(world, flight ? "Stair access indicator" : "Door indicator", {x, 200}, {7, 2}, teal, .8);
            lamp.Add<SceneId>(SceneId{gearId + 0x60 + i});
            portals_.push_back({i, side, lamp, flight});
            addNeighbor(flight ? flight->room : Other(portals_.back()));
        }
        if (hasLift_) {
            for (auto target : liftStops) if (target != room_) addNeighbor(target);
            Backdrop(world, {liftX, 234}, {114, 183}, {91, 128, 139}, -26);
            Backdrop(world, {liftX, 239}, {104, 175}, {19, 32, 47}, -25);
            liftLamp_ = Box(world, "Elevator status light", {liftX, 166}, {13, 3}, red, .75);
            liftLamp_.Add<SceneId>(SceneId{gearId + 0x40});
            Backdrop(world, {bankX, 275}, {104, 72}, {22, 37, 47}, -25);
            for (std::size_t i = 0; i < bank_.size(); ++i) {
                bank_[i] = Box(world, "Bank status cell", {bankX - 33 + 13.2 * i, 268}, {4.5, 10}, amber, .48);
            }
        }
        SetDestinationPreloadTargets(world, neighbors);
    }

    void BuildEquipment(World& world) {
        generator_ = Find(world, "Generator console");
        tank_ = Find(world, "Fuel tank");
        control_ = Find(world, "Control panel");
        if (generator_) Style(generator_, {55, 45}, {114, 121, 120});
        if (tank_) Style(tank_, {55, 46}, {154, 110, 72});
        if (control_) Style(control_, {62, 32}, {95, 129, 150});
        if (const auto table = Find(world, "Flashlight table")) {
            Style(table, {36, 5}, {95, 126, 142});
            const auto at = Position(table);
            Box(world, "Table leg", {at.x - 25, 305}, {3, 21}, {81, 109, 127});
            Box(world, "Table leg", {at.x + 25, 305}, {3, 21}, {81, 109, 127});
        }
        pickup_ = Find(world, "Flashlight pickup");
        if (pickup_ && run.flashlight) {
            world.Destroy(pickup_);
            pickup_ = {};
        }
        if (pickup_) Style(pickup_, {10, 4}, amber, .8);
        for (std::size_t i = 0; i < keys_.size(); ++i) {
            keys_[i] = Find(world, keyNames[i]);
            if (!keys_[i]) continue;
            if (run.keys[i]) {
                world.Destroy(keys_[i]);
                keys_[i] = {};
            } else {
                Style(keys_[i], {9, 5}, keyColors[i], .86);
            }
        }
        for (std::size_t i = 0; i < relays_.size(); ++i) {
            relays_[i] = Find(world, relayNames[i]);
            if (relays_[i]) Style(relays_[i], {18, 12}, amber, .46);
        }
        for (std::size_t i = 0; i < cargo_.size(); ++i) BuildCargo(world, i);
        beam_ = Box(world, "Player flashlight", Position(player_), {6, 3}, {155, 188, 204}, .35);
        beam_.Add<SceneId>(SceneId{gearId + 0x20});
        auto& beam = beam_.Add<Light2D>();
        beam.type = LightType2D::Spot;
        beam.range = 344;
        beam.intensity = 1.62;
        beam.coneAngle = .88;
        beam.coneSoftness = .54;
        beam.color = {218, 235, 255};
        beam.castsShadows = false;
        visor_ = Box(world, "Operator visor", Position(player_), {8, 3}, teal, .26);
    }

    void BuildLighting(World& world) {
        ambient_ = Find(world, "Facility ambient");
        for (std::size_t i = 0; i < lamps_.size(); ++i) {
            auto lamp = Box(world, "Ceiling fixture " + std::to_string(i + 1),
                {lightPositions[i], 44}, {34, 4}, pale, .34);
            lamp.Add<SceneId>(SceneId{gearId + 0x30 + i});
            lamp.Get<Transform2D>().rotation = std::numbers::pi * .5;
            lamp.Get<Shape>().size = {4, 34};
            auto& light = lamp.Add<Light2D>();
            light.color = {218, 239, 255};
            light.range = 430;
            light.falloff = .88;
            light.castsShadows = false;
            lamps_[i] = lamp;
        }
    }

    void BuildCargo(World& world, std::size_t index) {
        auto cargo = Find(world, cargoNames[index]);
        const auto& saved = run.placed[index];
        const bool held = run.hand == index;
        const bool spawn = !run.installed[index] && (held || (saved ? saved->room == room_ : static_cast<bool>(cargo)));
        if (!spawn) {
            if (cargo) world.Destroy(cargo);
            return;
        }
        if (!cargo) {
            cargo = world.Create(cargoNames[index]);
            cargo.Add<SceneId>(SceneId{gearId + index});
            cargo.Add<Transform2D>();
        }
        Style(cargo, CargoSize(index), index == 0 ? amber : teal, .72);
        if (held) cargo.Get<pixie::Name>().value = "Carried " + std::string(cargoNames[index]);
        else MakeDynamic(cargo, index, saved ? &saved->motion : nullptr);
        cargo_[index] = cargo;
    }

    static pxVec2 CargoSize(std::size_t index) { return index == 0 ? pxVec2{9, 12} : pxVec2{12, 8}; }

    static void MakeDynamic(Entity cargo, std::size_t index, const BodyMotion2D* motion = nullptr) {
        auto& collider = cargo.Add<Collider2D>();
        collider.halfSize = CargoSize(index);
        collider.friction = .32;
        auto& body = cargo.Add<RigidBody2D>();
        body.massOverride = index == 0 ? .68 : .52;
        body.continuous = true;
        if (motion) {
            cargo.Get<Transform2D>().position = motion->position;
            cargo.Get<Transform2D>().rotation = motion->rotation;
            body.initialVelocity = motion->velocity;
            body.initialAngularVelocity = motion->angularVelocity;
        }
    }

    Target TargetAt(pxPoint at) const {
        if (!run.hand) {
            for (std::size_t i = 0; i < cargo_.size(); ++i)
                if (Near(at, cargo_[i])) return {Interaction::Cargo, i};
        }
        for (std::size_t i = 0; i < portals_.size(); ++i)
            if (Near(at, PortalX(portals_[i].side))) return {Interaction::Door, i};
        if (hasLift_ && Near(at, liftX)) return {Interaction::Elevator};
        if (hasLift_ && Near(at, bankX)) return {Interaction::Bank};
        if (Near(at, generator_)) return {Interaction::Generator};
        if (Near(at, tank_)) return {Interaction::Tank};
        if (Near(at, control_)) return {Interaction::Control};
        if (Near(at, pickup_)) return {Interaction::Flashlight};
        for (std::size_t i = 0; i < keys_.size(); ++i)
            if (Near(at, keys_[i])) return {Interaction::Key, i};
        for (std::size_t i = 0; i < relays_.size(); ++i)
            if (Near(at, relays_[i])) return {Interaction::Relay, i};
        return {};
    }

    bool CanRecoverCanister() const {
        return !run.hand && !run.HasPower() && run.placed[0] && run.placed[0]->room != room_;
    }

    std::string Hint(Target target) const {
        const auto interact = [](std::string_view action) { return Prompt(Control::Interact, action); };
        switch (target.kind) {
        case Interaction::Door: {
            const auto& portal = portals_[target.index];
            const auto& link = links[portal.index];
            if (DoorOpen(portal)) {
                const auto name = Info(Other(portal)).name;
                return portal.stairs ? interact("Take stairs to " + std::string(name)) : interact(name);
            }
            if (link.lock == Lock::ReachedFloor) return "Stairs up require elevator access to this level";
            if (!run.HasPower()) return "Door locked   Restore generator power";
            if (link.lock == Lock::PumpKey) return "Door locked   Pump Key required";
            if (link.lock == Lock::LabPass) return "Door locked   Lab Pass required";
            return "Door locked   Control Key required";
        }
        case Interaction::Elevator: return interact("Open elevator panel");
        case Interaction::Bank: return run.hand && *run.hand > 0 ? interact("Install power cell") : "Cell bank   Two cells per floor";
        case Interaction::Generator: return run.hand == 0 && run.canister > 0
            ? interact("Refuel and run generator") : "Generator   Bring a filled canister";
        case Interaction::Tank:
            if (run.hand == 0) return interact("Fill canister");
            if (CanRecoverCanister()) return interact("Recover stranded fuel canister");
            return "Fuel tank   Bring the canister";
        case Interaction::Flashlight: return interact("Take flashlight");
        case Interaction::Cargo: return interact("Carry " + std::string(cargoNames[target.index]));
        case Interaction::Key:
            if (target.index == 2 && !run.RelaysOnline()) return "Key locked   Enable relays A and B";
            if (target.index == 2 && !run.HasPower()) return "Key locker needs generator power";
            return interact("Pocket " + std::string(keyNames[target.index]));
        case Interaction::Relay:
            if (run.RelaysOnline()) return "Relay circuit online";
            if (!run.HasPower()) return "Relay requires power";
            if (target.index == 0) return interact("Prime relay A for 27 seconds");
            return run.relays[0] ? interact("Latch relay B") : "Prime relay A in Bypass first";
        case Interaction::Control:
            if (run.restored) return "Facility sustained by the cell bank";
            return run.HasPower() ? interact("Connect the cell bank to control") : "Control requires generator power";
        case Interaction::None: return run.hand ? Prompt(Control::Drop, "Put down " + std::string(cargoNames[*run.hand])) : "";
        }
        return {};
    }

    void Interact(World& world, Target target, const Input& input) {
        switch (target.kind) {
        case Interaction::Door: {
            const auto& portal = portals_[target.index];
            if (!DoorOpen(portal)) break;
            if (portal.stairs) {
                const auto arrival = room_ == portal.stairs->upper ? upperStairArrival : 0;
                BeginTravel(world, portal.stairs->room, arrival, .14);
            } else {
                BeginTravel(world, Other(portal), portal.index + 1, .14);
            }
            break;
        }
        case Interaction::Elevator: SetOverlay(Overlay::Lift, input); break;
        case Interaction::Bank:
            if (run.hand) {
                const auto index = *run.hand;
                if (run.MountCell()) {
                    world.Destroy(cargo_[index]);
                    cargo_[index] = {};
                    Play(world, powerSound);
                }
            }
            break;
        case Interaction::Generator: if (run.Refuel()) Play(world, powerSound); break;
        case Interaction::Tank:
            if (run.hand == 0) {
                run.canister = 1;
                Play(world, buttonSound);
            } else if (CanRecoverCanister()) {
                run.placed[0].reset();
                run.hand = 0;
                BuildCargo(world, 0);
                Play(world, pickupSound);
            }
            break;
        case Interaction::Flashlight:
            run.flashlight = true;
            run.beam = true;
            world.Destroy(pickup_);
            pickup_ = {};
            Play(world, pickupSound);
            break;
        case Interaction::Cargo: PickUp(world, target.index); break;
        case Interaction::Key: PocketKey(world, target.index); break;
        case Interaction::Relay:
            if (run.ActivateRelay(target.index)) Play(world, buttonSound);
            break;
        case Interaction::Control:
            if (run.HasPower() && run.keys[2] && run.Cells() == requiredCells && !run.restored) {
                run.restored = true;
                Play(world, powerSound, .82f);
            }
            break;
        case Interaction::None: break;
        }
    }

    void PocketKey(World& world, std::size_t index) {
        if (index == 2 && (!run.RelaysOnline() || !run.HasPower())) return;
        auto slot = std::ranges::find_if(run.items, [](const auto& item) { return !item; });
        if (slot == run.items.end()) return;
        *slot = index;
        run.selected = static_cast<std::size_t>(slot - run.items.begin());
        run.keys[index] = true;
        world.Destroy(keys_[index]);
        keys_[index] = {};
        Play(world, pickupSound);
    }

    void PickUp(World& world, std::size_t index) {
        auto cargo = cargo_[index];
        cargo.Remove<RigidBody2D>();
        cargo.Remove<Collider2D>();
        cargo.Get<pixie::Name>().value = "Carried " + std::string(cargoNames[index]);
        run.placed[index].reset();
        run.hand = index;
        UpdateEquipment(world);
        world.ResetInterpolation(cargo);
        Play(world, pickupSound);
    }

    void Drop(World& world) {
        const auto* collision = SceneCollisionWorld2D(world);
        if (!collision) return;
        const auto index = *run.hand;
        auto cargo = cargo_[index];
        const auto at = Position(player_);
        const double clearance = player_.Get<CharacterMotor2D>().radius + CargoSize(index).x + 3;
        for (double side : {facing_, -facing_}) {
            const pxPoint position{at.x + clearance * side, at.y + 3};
            if (!collision->OverlapBox(position, CargoSize(index), {1, ~std::uint64_t{0}, false}).empty()) continue;
            run.hand.reset();
            run.placed[index] = CargoPlacement{room_, BodyMotion2D{position}};
            cargo.Get<pixie::Name>().value = cargoNames[index];
            MakeDynamic(cargo, index, &run.placed[index]->motion);
            world.ResetInterpolation(cargo);
            return;
        }
    }

    void HandleLift(const Input& input, World& world, const Camera2D& camera) {
        if (controls_.Pressed(input, Control::Interact) || controls_.Pressed(input, Control::Close)) {
            SetOverlay(Overlay::Gameplay, input);
            return;
        }
        const auto viewport = camera.Viewport();
        const pxVec2 size{static_cast<double>(viewport.width), static_cast<double>(viewport.height)};
        const auto buttons = LiftButtons(size, run, floor_);
        const auto clicked = gameui::PressedButton(input, buttons);
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            if (!buttons[i].enabled) continue;
            if (clicked ? *clicked != i : !controls_.Pressed(input, liftControls[i])) continue;
            SetOverlay(Overlay::Gameplay, input);
            BeginTravel(world, liftStops[i], liftArrival, .62);
            return;
        }
    }

    void BeginTravel(World& world, Room target, std::uint64_t arrival, double delay) {
        travel_ = Travel{target, arrival, delay};
        player_.Get<CharacterCommand2D>() = {};
        Play(world, doorSound);
    }

    void CaptureCargo(World& world) const {
        const auto* physics = SceneCollisionWorld2D(world);
        if (!physics) return;
        for (std::size_t i = 0; i < cargo_.size(); ++i) {
            if (!cargo_[i] || run.hand == i) continue;
            const auto body = SceneBody2D(world, cargo_[i].Id());
            if (body.value) run.placed[i] = CargoPlacement{room_, physics->BodyMotion(body)};
        }
    }

    void UpdateEquipment(World& world) const {
        const auto at = Position(player_);
        const pxPoint hand{at.x + facing_ * 17, at.y + 4};
        visor_.Get<Transform2D>().position = {at.x + facing_ * 6, at.y - 10};
        if (run.hand && cargo_[*run.hand]) {
            auto& cargo = cargo_[*run.hand].Get<Transform2D>();
            cargo.position = hand;
            cargo.rotation = facing_ * .09;
        }
        auto& lamp = beam_.Get<Transform2D>();
        const double aim = facing_ > 0 ? -.16 : std::numbers::pi + .16;
        const bool turned = lamp.rotation != aim;
        lamp.position = hand;
        lamp.rotation = aim;
        const bool visible = run.flashlight && !run.hand;
        const bool enabled = visible && run.beam;
        beam_.Get<Shape>().visible = visible;
        beam_.Get<Light2D>().enabled = enabled;
        beam_.Get<Emission2D>().intensity = enabled ? .45 : 0;
        if (turned) world.ResetInterpolation(beam_);
    }

    void UpdateFixtures(double delta) {
        fixtureTime_ += delta;
        const bool powered = run.HasPower();
        const double level = run.restored ? .54 : powered ? .25 : .10;
        if (ambient_) ambient_.Get<LightingSettings2D>().ambientIntensity = level;
        for (std::size_t i = 0; i < lamps_.size(); ++i) {
            const double pulse = std::pow(std::max(0.0, std::cos(fixtureTime_ * 1.78 + i * 1.9)), 24);
            const double flicker = run.Unstable() ? 1 - .44 * pulse : 1;
            auto& light = lamps_[i].Get<Light2D>();
            light.enabled = powered;
            light.intensity = (run.restored ? 1.75 : 1.08) * flicker;
            lamps_[i].Get<Emission2D>().intensity = powered ? .72 * flicker : 0;
        }
        for (const auto& portal : portals_) SetIndicator(portal.indicator, DoorOpen(portal) ? teal : red);
        if (liftLamp_) SetIndicator(liftLamp_, run.LiftOnline() ? teal : red);
        for (std::size_t i = 0; i < bank_.size(); ++i)
            if (bank_[i]) SetIndicator(bank_[i], i < run.Cells() ? green : amber);
        for (std::size_t i = 0; i < relays_.size(); ++i)
            if (relays_[i]) SetIndicator(relays_[i], run.relays[i] ? green : amber);
    }

    void Update(World& world, double delta) {
        if (overlay_ != Overlay::Map) run.Update(delta);
        arrivalFade_ = std::max(0.0, arrivalFade_ - delta);
        UpdateEquipment(world);
        UpdateFixtures(delta);
        if (stairwell_ && !travel_ && overlay_ == Overlay::Gameplay) {
            const auto at = Position(player_);
            if (at.x <= lowerStairExitX && std::abs(at.y - playerY) < 40)
                BeginTravel(world, stairwell_->lower, stairwell_->link + 1, .14);
            if (at.x >= upperStairExitX && std::abs(at.y - upperStairPlayerY) < 40)
                BeginTravel(world, stairwell_->upper, stairwell_->link + 1, .14);
        }
        if (!travel_) return;
        if (travel_->requested) {
            CaptureCargo(world);
            if (LatestDestinationTransition(world).status == DestinationTransitionStatus::Refused) travel_.reset();
            return;
        }
        travel_->countdown -= delta;
        if (travel_->countdown > 0) return;
        CaptureCargo(world);
        const auto request = RequestDestination(world, Destination(travel_->room), travel_->arrival);
        if (request == DestinationRequest::Queued) travel_->requested = true;
        else travel_.reset();
    }

    void SetCamera(Camera2D& camera, bool instant) const {
        const auto size = camera.Viewport();
        if (size.width <= 0 || size.height <= 0) return;
        camera.SetZoom(std::min(size.width / 1000.0, size.height / 486.0));
        const double targetY = std::clamp(Position(player_).y - 153, 14.0, 132.0);
        const double y = instant ? targetY : camera.Center().y + (targetY - camera.Center().y) * .12;
        camera.SetCenter({roomWidth * .5, y});
    }

    Room room_ = Room::Infirmary;
    const StairInfo* stairwell_ = nullptr;
    int floor_ = 0;
    int mapFloor_ = 0;
    Overlay overlay_ = Overlay::Gameplay;
    gameui::ActionInput<Control> controls_{bindings};
    bool hasLift_ = false;
    bool audioStarted_ = false;
    double facing_ = 1;
    double fixtureTime_ = 0;
    double arrivalFade_ = 0;
    Entity player_, beam_, visor_, pickup_, generator_, tank_, control_, ambient_, liftLamp_;
    std::array<Entity, cargoNames.size()> cargo_{};
    std::array<Entity, keyNames.size()> keys_{};
    std::array<Entity, relayNames.size()> relays_{};
    std::array<Entity, lightPositions.size()> lamps_{};
    std::array<Entity, requiredCells> bank_{};
    std::vector<Portal> portals_;
    std::optional<Travel> travel_;
};

} // namespace
} // namespace facility

std::unique_ptr<Project> CreateProject() { return std::make_unique<facility::Facility>(); }

} // namespace pixie
