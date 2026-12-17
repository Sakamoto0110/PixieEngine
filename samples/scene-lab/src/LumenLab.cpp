#include "LabCheckpoint.hpp"

#include "pixie/core/FrameTime.hpp"
#include "pixie/core/Log.hpp"
#include "pixie/runtime/ActionInput.hpp"
#include "pixie/runtime/AudioPlayer.hpp"
#include "pixie/runtime/Checkpoint.hpp"
#include "pixie/runtime/CollisionWorld2D.hpp"
#include "pixie/runtime/Hud.hpp"
#include "pixie/runtime/Lighting2D.hpp"
#include "pixie/runtime/Name.hpp"
#include "pixie/runtime/Project.hpp"
#include "pixie/runtime/ProjectDestination.hpp"
#include "pixie/runtime/Scene.hpp"
#include "pixie/runtime/SceneMovement2D.hpp"
#include "pixie/runtime/ScreenCanvas.hpp"
#include "pixie/runtime/Shape.hpp"
#include "pixie/runtime/Transform2D.hpp"
#include "pixie/runtime/UserData.hpp"
#include "pixie/runtime/World.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <memory>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pixie {
namespace {

using namespace lumen;

constexpr std::array destinations{kWorldDestination, DestinationId{0x1000000000000012},
    DestinationId{0x1000000000000013}, DestinationId{0x1000000000000014}, DestinationId{0x1000000000000015},
    DestinationId{0x1000000000000016}, DestinationId{0x1000000000000017}, DestinationId{0x1000000000000018}};
constexpr std::array widths{1160.0, 1160.0, 1450.0, 880.0, 880.0, 1240.0, 1240.0, 1240.0};
constexpr std::array<std::string_view, 8> names{
    "Entry Corridor", "Access Control", "Load Test", "Power Restoration", "Pendulum Bay",
    "Ground Floor / Control", "Level -1 / Machinery", "Level -2 / Core"};
constexpr std::size_t pendulumRoom = 4;
constexpr std::size_t groundFloor = 5;
constexpr std::size_t machineryFloor = 6;
constexpr std::size_t coreFloor = 7;
constexpr std::array floorKeys{Key::Num0, Key::Num1, Key::Num2};
constexpr std::array hotbarKeys{Key::Num3, Key::Num4, Key::Num5, Key::Num6};
enum class LabAction { Left, Right, Jump, Interact, Drop, Flashlight, Reset, Mute, Save, Load };
constexpr std::array<ActionBinding<LabAction>, 14> labBindings{{
    {LabAction::Left, Key::A}, {LabAction::Left, Key::Left},
    {LabAction::Right, Key::D}, {LabAction::Right, Key::Right},
    {LabAction::Jump, Key::Space}, {LabAction::Jump, Key::W}, {LabAction::Jump, Key::Up},
    {LabAction::Interact, Key::E}, {LabAction::Drop, Key::Q}, {LabAction::Flashlight, Key::F},
    {LabAction::Reset, Key::R}, {LabAction::Mute, Key::M},
    {LabAction::Save, Key::F5}, {LabAction::Load, Key::F9},
}};
const ActionInput<LabAction> actions(labBindings);
constexpr std::uint64_t flashlightSceneId = 0xf100000000000001;
constexpr std::array<std::string_view, 2> socketNames{"Elevator socket A", "Elevator socket B"};
constexpr std::array<std::string_view, 2> socketIndicatorNames{"Socket indicator A", "Socket indicator B"};
constexpr std::array<std::string_view, 2> socketLabels{"CELL A", "CELL B"};
constexpr std::array<std::string_view, 2> installedNames{"Installed power cell A", "Installed power cell B"};
enum class Arrival : std::uint64_t { Corridor, UpperLanding, LowerLanding, Elevator };
constexpr double elevatorX = 620;
constexpr double deckPlayerY = 225;
constexpr std::string_view font = "fonts/inter-regular.ttf";
constexpr double floorY = 310;
constexpr double closedShutterY = 243;
constexpr double plateRestY = floorY - 2;
constexpr double plateTravel = 4;
constexpr double pendulumLength = 340;
constexpr double lampPivotY = -107;
constexpr std::string_view ambience = "audio/ambience.wav";
constexpr std::string_view buttonSound = "audio/button.wav";
constexpr std::string_view shutterSound = "audio/shutter.wav";
constexpr std::string_view plateSound = "audio/plate.wav";
constexpr std::string_view powerSound = "audio/power.wav";
constexpr std::string_view impactSound = "audio/impact.wav";
constexpr std::string_view pickupSound = "audio/pickup.wav";
constexpr std::array sounds{buttonSound, shutterSound, plateSound, powerSound, impactSound, pickupSound, ambience};
constexpr float labVolume = .22f;
constexpr std::string_view cellName = "Power cell";
constexpr std::string_view carriedCellName = "Carried power cell";
constexpr double cellHalfHeight = 7;
constexpr double cellReach = 44;
constexpr pxColorRgba red{241, 61, 88};
constexpr pxColorRgba green{85, 244, 160};
constexpr pxColorRgba teal{191, 245, 249};

struct SmallItemStyle {
    std::string_view name;
    std::string_view pickupHint;
    pxVec2 halfSize;
    pxColorRgba color;
};

constexpr std::array smallItemStyles{
    SmallItemStyle{"Access card", "E   Pocket access card", {8, 5}, {230, 159, 245}},
    SmallItemStyle{"Spare fuse", "E   Pocket spare fuse", {4, 8}, {255, 194, 106}},
};

static_assert(destinations.size() == kRoomCount && hotbarKeys.size() == kHotbarSlots &&
              smallItemStyles.size() == kSmallItemStyles);

void RestoreBody(Entity entity, const BodyMotion2D& motion) {
    auto& transform = entity.Get<Transform2D>();
    transform.position = motion.position;
    transform.rotation = motion.rotation;
    auto& body = entity.Get<RigidBody2D>();
    body.initialVelocity = motion.velocity;
    body.initialAngularVelocity = motion.angularVelocity;
}

void ResetBody(World& world, Entity entity, const Transform2D& initial) {
    entity.Get<Transform2D>() = initial;
    auto& body = entity.Get<RigidBody2D>();
    body.initialVelocity = {0, 0};
    body.initialAngularVelocity = 0;
    world.ResetInterpolation(entity);
}

struct FixturePart {
    Entity entity;
    Transform2D rest;
};

Entity Find(World& world, std::string_view name) {
    for (auto [id, label] : world.Registry().view<const Name>().each()) {
        if (label.value == name) return world.Wrap(id);
    }
    return {};
}

pxPoint Position(Entity entity) {
    return entity.Get<Transform2D>().position;
}

bool Near(pxPoint at, Entity entity, double radius) {
    if (!entity) return false;
    const auto other = Position(entity);
    return std::abs(other.x - at.x) <= radius && std::abs(other.y - at.y) <= 68;
}

void SetIndicator(Entity entity, bool active) {
    if (!entity) return;
    const auto color = active ? green : red;
    entity.Get<Shape>().color = color;
    entity.Get<Emission2D>().color = color;
}

class LumenLab final : public Project {
public:
    std::string_view Name() const override { return "Lumen Lab"; }
    pxColorRgba Background() const override { return {12, 20, 31}; }
    // Older authoring SDKs can compile the game without this virtual render option.
    bool PolygonAntialiasing() const { return true; }

    void Build(World& world, Camera2D& camera) override {
        const auto destination = ActiveDestination(world);
        const auto entry = std::ranges::find(destinations, destination);
        room_ = entry == destinations.end() ? 0 : static_cast<std::size_t>(entry - destinations.begin());
        const auto transition = LatestDestinationTransition(world);
        const auto checkpoint = CheckpointPayload(world);
        const auto payload = checkpoint ? checkpoint : DestinationHandoff(world);
        std::optional<LabCheckpoint> restored;
        if (payload) {
            restored = DecodeCheckpoint(*payload);
            if (!restored) throw std::runtime_error("invalid Lumen Lab progress");
            progress_ = std::move(restored->progress);
        }
        const bool arriving = restored.has_value();
        DeclareNeighbors(world);
        accessOpen_ = arriving && progress_.accessOpen;
        powerOn_ = arriving && (room_ >= groundFloor ? progress_.coreOn : (room_ >= 3 && progress_.powerOn));
        lightLevel_ = powerOn_ ? 1 : 0;

        shutter_ = Find(world, "Exit shutter");
        barrier_ = Find(world, "Exit barrier");
        button_ = Find(world, "Wall button");
        indicator_ = Find(world, "Access indicator");
        previousIndicator_ = Find(world, "Previous access indicator");
        crate_ = Find(world, "Dynamic crate");
        plate_ = Find(world, "Pressure plate");
        floor_ = Find(world, "Floor");
        loadIndicator_ = Find(world, "Load indicator");
        lever_ = Find(world, "Power lever");
        powerIndicator_ = Find(world, "Power indicator");
        elevator_ = Find(world, "Elevator station");
        elevatorIndicator_ = Find(world, "Elevator indicator");
        elevatorLeft_ = Find(world, "Elevator left door");
        elevatorRight_ = Find(world, "Elevator right door");
        for (std::size_t i = 0; i < sockets_.size(); ++i) {
            sockets_[i] = Find(world, socketNames[i]);
            socketIndicators_[i] = Find(world, socketIndicatorNames[i]);
        }
        coreSwitch_ = Find(world, "Core switch");
        for (auto [id, name, rest] : world.Registry().view<const pixie::Name, const Transform2D>().each()) {
            const bool lamp = name.value.starts_with("Ceiling lamp ") && world.Registry().all_of<Light2D, Emission2D>(id);
            if (lamp) lamps_.push_back(world.Wrap(id));
            if (lamp || name.value == "Ceiling housing" || name.value == "Ceiling hanger") {
                fixtures_.push_back({world.Wrap(id), rest});
            }
        }
        UpdateFixtures(0);

        pendulumMount_ = Find(world, "Pendulum mount");
        pendulum_ = Find(world, "Test pendulum");
        if (pendulumMount_ && pendulum_) {
            initialPendulum_ = pendulum_.Get<Transform2D>();
            if (arriving && progress_.pendulum) RestoreBody(pendulum_, *progress_.pendulum);
            pendulumRod_ = world.Create("Pendulum arm");
            pendulumRod_.Add<Transform2D>();
            pendulumRod_.Add<Shape>(Shape{ShapeKind::Quad, {3.5, pendulumLength * .47}, {118, 145, 160}});
            UpdatePendulumRod();
            world.AddSystem(SystemPhase::Physics, "Pendulum pivot constraint",
                [this](World& current, const FrameTime&, const Input&) { EnsurePendulumJoint(current); });
        }
        if (crate_) {
            initialCrate_ = crate_.Get<Transform2D>();
            if (arriving && progress_.crate) {
                RestoreBody(crate_, *progress_.crate);
                crateOnPlate_ = progress_.crateOnPlate;
                loaded_ = crateOnPlate_;
                plateDepth_ = crateOnPlate_ ? 1 : 0;
                if (plate_) plate_.Get<Transform2D>().position.y = plateRestY + plateTravel * plateDepth_;
            }
        }
        const bool arrivingFromRight = arriving && progress_.departed > room_;
        const double spawn = arrivingFromRight ? widths[room_] - 72 : 115;
        facing_ = arrivingFromRight ? -1 : 1;
        if (arrivingFromRight && room_ == 0) entryOpened_ = true;

        player_ = Find(world, "Lab operator");
        if (!player_) {
            if (checkpoint) throw std::runtime_error("checkpoint destination has no Lab operator");
            return;
        }
        resetPosition_ = Position(player_);
        if (checkpoint) {
            player_.Get<Transform2D>().position = restored->playerPosition;
            facing_ = restored->facing;
            entryOpened_ = restored->entryOpened;
            checkpointRestored_ = true;
        } else if (arriving) {
            auto& position = player_.Get<Transform2D>().position;
            position = {spawn, resetPosition_.y};
            switch (static_cast<Arrival>(transition.arrival)) {
            case Arrival::UpperLanding: position = {76, 125}; break;
            case Arrival::LowerLanding: position = {1160, 325}; break;
            case Arrival::Elevator: position = {elevatorX, deckPlayerY}; elevatorClosed_ = 1; break;
            default: break;
            }
        }
        player_.Add<CharacterCommand2D>();
        BuildCells(world, arriving);
        BuildSmallItems(world);
        if (arriving) {
            for (std::size_t i = 0; i < sockets_.size(); ++i) {
                if (sockets_[i] && progress_.installedCells[i]) {
                    CreateCell(world, *progress_.installedCells[i], Position(sockets_[i]), installedNames[i]);
                    SetIndicator(socketIndicators_[i], true);
                }
            }
        }
        UpdateElevatorDoors();
        SetIndicator(elevatorIndicator_, arriving && ElevatorPowered());

        const auto at = Position(player_);
        visor_ = world.Create("Operator visor");
        visor_.Add<Transform2D>().position = {at.x + 4 * facing_, at.y - 10};
        visor_.Add<Shape>(Shape{ShapeKind::Quad, {10, 5}, {60, 156, 173}});
        visor_.Add<Emission2D>() = {{112, 234, 243}, .32};

        flashlight_ = world.Create("Player flashlight");
        flashlight_.Add<SceneId>(SceneId{flashlightSceneId});
        flashlight_.Add<Transform2D>();
        flashlight_.Add<Shape>(Shape{ShapeKind::Quad, {5, 3}, {103, 137, 151}});
        flashlight_.Add<Emission2D>() = {{204, 230, 255}, 0};
        auto& beam = flashlight_.Add<Light2D>();
        beam.type = LightType2D::Spot;
        beam.color = {219, 236, 255};
        beam.intensity = 1.35;
        beam.range = 310;
        beam.falloff = 1.7;
        beam.coneAngle = .85;
        beam.coneSoftness = .5;
        beam.castsShadows = false;
        UpdateFlashlight(world);

        shutterOpen_ = ExitUnlocked() ? 1 : 0;
        shutterTarget_ = shutterOpen_;
        ApplyShutter();
        SetIndicator(indicator_, accessOpen_);
        SetIndicator(previousIndicator_, accessOpen_);
        SetIndicator(loadIndicator_, loaded_);
        UpdateLights();
        UpdateCamera(camera, at.x, true);
        RegisterHud(world);
        world.AddSystem(SystemPhase::PostUpdate, "Laboratory puzzle and door motion",
            [this](World& current, const FrameTime& time, const Input&) { UpdateRoom(current, time.delta); });
    }

    void BeforeStep(World& world, Camera2D& camera, const Input& input) override {
        if (!player_) return;
        if (checkpointRestored_) {
            checkpointRestored_ = false;
            ReportCheckpoint("Checkpoint loaded");
        }
        if (loadingCheckpoint_ && LatestDestinationTransition(world).status == DestinationTransitionStatus::Refused) {
            loadingCheckpoint_ = false;
            ReportCheckpoint("Checkpoint could not be loaded");
        }
        if (actions.WasPressed(input, LabAction::Load) && !loadingCheckpoint_) LoadSavedCheckpoint(world);
        else if (actions.WasPressed(input, LabAction::Save) && !loadingCheckpoint_) saveRequested_ = true;
        auto& movement = player_.Get<CharacterCommand2D>();
        if (loadingCheckpoint_) {
            movement = {};
            return;
        }
        if (!startedAudio_) StartAudio(world);
        if (actions.WasPressed(input, LabAction::Mute)) {
            progress_.muted = !progress_.muted;
            if (auto* audio = SceneAudio(world)) audio->SetVolume(progress_.muted ? 0.0f : labVolume);
        }
        if (actions.WasPressed(input, LabAction::Reset)) ResetRoom(world);
        if (actions.WasPressed(input, LabAction::Flashlight) && !carriedCell_) {
            progress_.flashlightRequested = !progress_.flashlightRequested;
        }
        for (std::size_t slot = 0; slot < hotbarKeys.size(); ++slot) {
            if (input.WasPressed(hotbarKeys[slot])) progress_.selectedSlot = slot;
        }

        const auto at = Position(player_);
        SelectElevatorFloor(world, input, at);
        if (rideFloor_ || elevatorClosed_ > .15) {
            movement = {};
            UpdateCamera(camera, at.x, false);
            return;
        }
        const bool right = actions.IsDown(input, LabAction::Right);
        const bool left = actions.IsDown(input, LabAction::Left);
        movement.horizontal = static_cast<double>(right) - static_cast<double>(left);
        movement.jumpPressed = actions.WasPressed(input, LabAction::Jump);
        if (movement.horizontal != 0) facing_ = movement.horizontal;

        if (actions.WasPressed(input, LabAction::Drop) && carriedCell_) {
            PutDownCell(world);
        } else if (actions.WasPressed(input, LabAction::Interact)) {
            if (const auto slot = ReachableSocket(at); carriedCell_ && slot) {
                InstallCell(world, *slot);
            } else if (Near(at, coreSwitch_, 55) && !progress_.coreOn) {
                progress_.coreOn = powerOn_ = true;
                PlayCue(world, powerSound, .75f);
            } else if (const auto cell = carriedCell_ ? Entity{} : ReachableCell(at)) {
                PickUpCell(world, cell);
            } else if (Near(at, button_, 55)) {
                accessOpen_ = !accessOpen_;
                PlayCue(world, buttonSound, .72f);
            } else if (Near(at, lever_, 58) && !powerOn_) {
                powerOn_ = true;
                PlayCue(world, powerSound, .85f);
            } else if (const auto item = ReachableSmallItem(at)) {
                PickUpSmallItem(world, *item);
            }
        }
        UpdateCamera(camera, at.x, false);
    }

private:
    bool ElevatorPowered() const { return progress_.installedCells[0] && progress_.installedCells[1]; }

    bool CellInstalled(std::uint64_t id) const {
        return std::ranges::find(progress_.installedCells, std::optional{id}) != progress_.installedCells.end();
    }

    void RegisterHud(World& world) {
        auto& hud = GetHud(world);
        hud.Add({.draw = [this](ScreenCanvas& screen, const pxRect&) { DrawObjective(screen); }});
        hud.Add({
            .layout = {{0, 1}, {1, 1}, {20, -82}, {-20, -40}},
            .input = HudInputMode::Interactive,
            .draw = [this](ScreenCanvas& screen, const pxRect& bounds) { DrawHotbar(screen, bounds); },
            .onInput = [this](const InputEvent& event, const pxRect& bounds) { return SelectHotbarSlot(event, bounds); },
        });
        hud.Add({
            .layout = {{0, 1}, {1, 1}, {24, -31}, {-24, 0}},
            .draw = [this](ScreenCanvas& screen, const pxRect& bounds) {
                const auto size = screen.Size();
                if (size.x < 660 || size.y < 260) return;
                screen.Text(progress_.muted
                        ? "A / D   Move     Space   Jump     E   Interact     F   Flashlight     R   Reset room     M   Unmute"
                        : "A / D   Move     Space   Jump     E   Interact     F   Flashlight     R   Reset room     M   Mute",
                    bounds.Location(), {font, 14, {174, 194, 209}});
            },
        });
    }

    void DrawObjective(ScreenCanvas& screen) {
        const auto screenSize = screen.Size();
        const double width = std::min(420.0, std::max(0.0, screenSize.x - 40.0));
        if (width < 110) return;
        const auto hint = InteractionHint();
        const bool showCheckpoint = width >= 320;
        const double checkpointY = hint.empty() ? 89 : 112;
        const double height = (hint.empty() ? 82 : 105) + (showCheckpoint ? 23 : 0);
        for (std::size_t i = 0; i < sockets_.size(); ++i) {
            if (!sockets_[i]) continue;
            const auto at = Position(sockets_[i]);
            const auto center = screen.WorldToScreen({at.x, at.y - 35});
            const double zoom = screen.WorldToScreen({at.x + 1, at.y}).x - center.x;
            const TextStyle style{font, 13 * zoom, {242, 227, 191}};
            const auto size = screen.MeasureText(socketLabels[i], style);
            const pxPoint topLeft{center.x - size.x * .5, center.y - size.y * .5};
            const bool underHud = topLeft.x < 20 + width && topLeft.y + size.y > 20 && topLeft.y < 20 + height;
            if (!underHud) screen.Text(socketLabels[i], topLeft, style);
        }
        screen.Rect({20, 20}, {width, height}, {10, 19, 31, 234});
        screen.Rect({20, 20}, {3, height}, powerOn_ ? green : teal);
        screen.Text(names[room_], {36, 31}, {font, 21, {239, 246, 250}});
        screen.Text(Objective(), {36, 63}, {font, 15, {182, 207, 220}});
        if (!hint.empty()) screen.Text(hint, {36, 89}, {font, 15, {91, 235, 220}});
        if (showCheckpoint) {
            const std::string_view status = checkpointNoticeTime_ > 0 ? checkpointNotice_ : "F5  Save checkpoint    F9  Load";
            screen.Text(status, {36, checkpointY}, {font, 14, {174, 194, 209}});
        }
    }

    static auto HotbarSlots(const pxRect& bounds) {
        std::array<pxRect, hotbarKeys.size()> slots{};
        if (bounds.width < 110 || bounds.y < 148) return slots;
        constexpr double gap = 6;
        const double slotSize = std::min(bounds.height, bounds.width / slots.size() - gap);
        const double width = (slotSize + gap) * hotbarKeys.size() - gap;
        for (std::size_t i = 0; i < slots.size(); ++i) {
            slots[i] = {bounds.Right() - width + i * (slotSize + gap), bounds.Bottom() - slotSize, slotSize, slotSize};
        }
        return slots;
    }

    bool SelectHotbarSlot(const InputEvent& event, const pxRect& bounds) {
        const auto* button = std::get_if<MouseButtonEvent>(&event);
        if (!button || button->button != MouseButton::Left || !button->Pressed()) return false;
        const auto slots = HotbarSlots(bounds);
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (slots[i].Contains(button->position)) {
                progress_.selectedSlot = i;
                return true;
            }
        }
        return false;
    }

    void DrawHotbar(ScreenCanvas& screen, const pxRect& bounds) const {
        const auto slots = HotbarSlots(bounds);
        if (slots.front().IsEmpty()) return;
        constexpr std::array<std::string_view, hotbarKeys.size()> slotLabels{"3", "4", "5", "6"};
        for (std::size_t i = 0; i < slots.size(); ++i) {
            const auto at = slots[i].Location();
            const double slotSize = slots[i].width;
            const bool selected = i == progress_.selectedSlot;
            screen.Rect(at, {slotSize, slotSize}, selected ? teal : pxColorRgba{58, 81, 97});
            screen.Rect({at.x + 2, at.y + 2}, {slotSize - 4, slotSize - 4}, {12, 21, 33, 244});
            screen.Text(slotLabels[i], {at.x + 5, at.y + 4}, {font, 12, {174, 194, 209}});
            if (const auto& item = progress_.hotbar[i]) {
                const auto& style = smallItemStyles[item->style];
                const pxPoint center{at.x + slotSize * .58, at.y + slotSize * .62};
                const double scale = slotSize / 42;
                screen.Rect({center.x - style.halfSize.x * scale, center.y - style.halfSize.y * scale},
                    style.halfSize * (2 * scale), style.color);
                if (selected) {
                    const TextStyle label{font, 14, {239, 246, 250}};
                    const double labelWidth = screen.MeasureText(style.name, label).x;
                    screen.Text(style.name, {(slots.front().x + slots.back().Right() - labelWidth) * .5, at.y - 21}, label);
                }
            }
        }
    }

    void BuildSmallItems(World& world) {
        for (std::size_t i = 0; i < smallItemStyles.size(); ++i) {
            const auto& style = smallItemStyles[i];
            auto item = Find(world, style.name);
            if (!item) continue;
            const auto id = item.Get<SceneId>().value;
            if (std::ranges::any_of(progress_.hotbar, [id](const auto& slot) { return slot && slot->id == id; })) {
                world.Destroy(item);
                continue;
            }
            item.Add<Shape>(Shape{ShapeKind::Quad, style.halfSize, style.color});
            item.Add<Emission2D>() = {style.color, .44};
            smallItems_[i] = item;
        }
    }

    std::optional<std::size_t> ReachableSmallItem(pxPoint at) const {
        for (std::size_t i = 0; i < smallItems_.size(); ++i) {
            if (Near(at, smallItems_[i], 32)) return i;
        }
        return std::nullopt;
    }

    std::optional<std::size_t> EmptyHotbarSlot() const {
        const auto slot = std::ranges::find_if(progress_.hotbar, [](const auto& item) { return !item; });
        if (slot == progress_.hotbar.end()) return std::nullopt;
        return static_cast<std::size_t>(slot - progress_.hotbar.begin());
    }

    void PickUpSmallItem(World& world, std::size_t style) {
        const auto slot = EmptyHotbarSlot();
        if (!slot) return;
        auto& entity = smallItems_[style];
        progress_.hotbar[*slot] = SmallItem{entity.Get<SceneId>().value, style};
        progress_.selectedSlot = *slot;
        world.Destroy(entity);
        entity = {};
        PlayCue(world, pickupSound, .50f);
    }

    void UpdateFlashlight(World& world) {
        const auto at = Position(player_);
        auto& transform = flashlight_.Get<Transform2D>();
        const double aim = facing_ > 0 ? -.18 : std::numbers::pi + .18;
        const bool turned = transform.rotation != aim;
        transform.position = {at.x + 17 * facing_, at.y + 4};
        transform.rotation = aim;
        const bool enabled = progress_.flashlightRequested && !carriedCell_;
        flashlight_.Get<Light2D>().enabled = enabled;
        flashlight_.Get<Shape>().visible = !carriedCell_;
        flashlight_.Get<Emission2D>().intensity = enabled ? .42 : 0;
        if (turned) world.ResetInterpolation(flashlight_);
    }

    static void StyleCell(Entity cell) {
        cell.Add<Shape>(Shape{ShapeKind::Quad, {11, cellHalfHeight}, {80, 214, 195}});
        cell.Add<Emission2D>() = {{121, 255, 215}, .7};
    }

    static void MakeCellDynamic(Entity cell) {
        auto& collider = cell.Add<Collider2D>();
        collider.halfSize = {11, cellHalfHeight};
        collider.friction = .24;
        auto& body = cell.Add<RigidBody2D>();
        body.massOverride = .42;
        body.linearDamping = .08;
        body.continuous = true;
    }

    static Entity CreateCell(World& world, std::uint64_t id, pxPoint position, std::string_view name) {
        auto cell = world.Create(name);
        cell.Add<SceneId>(SceneId{id});
        cell.Add<Transform2D>().position = position;
        StyleCell(cell);
        return cell;
    }

    void BuildCells(World& world, bool arriving) {
        for (const auto [id, name, scene] : world.Registry().view<const pixie::Name, const SceneId>().each()) {
            if (name.value == cellName && scene.value && world.Registry().all_of<Transform2D>(id)) {
                cells_.push_back(world.Wrap(id));
            }
        }
        if (arriving) {
            std::erase_if(cells_, [&](const Entity& cell) {
                const auto id = cell.Get<SceneId>().value;
                if (id != progress_.carriedCell && !CellInstalled(id) && !progress_.placedCells.contains(id)) return false;
                world.Destroy(cell);
                return true;
            });
        }
        for (const auto cell : cells_) {
            StyleCell(cell);
            MakeCellDynamic(cell);
        }
        if (!arriving) return;

        for (const auto& [id, placement] : progress_.placedCells) {
            if (placement.room != room_) continue;
            auto cell = CreateCell(world, id, placement.motion.position, cellName);
            MakeCellDynamic(cell);
            RestoreBody(cell, placement.motion);
            cells_.push_back(cell);
        }
        if (progress_.carriedCell) {
            carriedCell_ = CreateCell(world, *progress_.carriedCell, Position(player_), carriedCellName);
            UpdateCarriedCell();
        }
    }

    Entity ReachableCell(pxPoint at) const {
        Entity nearest;
        double bestDistance = cellReach * cellReach;
        for (const auto cell : cells_) {
            if (!cell) continue;
            const auto position = Position(cell);
            const double dx = position.x - at.x;
            const double dy = position.y - at.y;
            const double distance = dx * dx + dy * dy;
            if (distance >= bestDistance) continue;
            bestDistance = distance;
            nearest = cell;
        }
        return nearest;
    }

    std::string_view InteractionHint() const {
        if (!player_) return {};
        if (rideFloor_) return "Elevator in transit";
        const auto at = Position(player_);
        if (carriedCell_ && ReachableSocket(at)) return "E   Insert power cell";
        if (Near(at, elevator_, 42)) {
            if (ElevatorPowered()) return "0 / 1 / 2   Select elevator floor";
            return progress_.installedCells[0] || progress_.installedCells[1] ? "Elevator offline (1 / 2 cells)" : "Elevator offline (0 / 2 cells)";
        }
        if (Near(at, coreSwitch_, 55) && !progress_.coreOn) return "E   Bring the core online";
        if (!carriedCell_ && ReachableCell(at)) return "E   Pick up power cell";
        if (const auto item = ReachableSmallItem(at)) {
            return EmptyHotbarSlot() ? smallItemStyles[*item].pickupHint : "Hotbar full";
        }
        if (carriedCell_) return "Q   Drop power cell";
        return {};
    }

    void UpdateCarriedCell() {
        if (!carriedCell_) return;
        const auto position = Position(player_);
        auto& transform = carriedCell_.Get<Transform2D>();
        transform.position = {position.x + 17 * facing_, position.y + 4};
        transform.rotation = .12 * facing_;
    }

    void PickUpCell(World& world, Entity cell) {
        std::erase(cells_, cell);
        const auto id = cell.Get<SceneId>().value;
        progress_.placedCells.erase(id);
        progress_.carriedCell = id;
        cell.Remove<RigidBody2D>();
        cell.Remove<Collider2D>();
        cell.Get<pixie::Name>().value = carriedCellName;
        carriedCell_ = cell;
        UpdateCarriedCell();
        world.ResetInterpolation(cell);
        PlayCue(world, pickupSound, .62f);
    }

    void PutDownCell(World& world) {
        const auto* collision = SceneCollisionWorld2D(world);
        if (!collision) return;
        const auto at = Position(player_);
        const double clearance = player_.Get<CharacterMotor2D>().radius + 15;
        pxPoint position{at.x + clearance * facing_, at.y + 4};
        const auto clear = [&](pxPoint point) {
            return collision->OverlapBox(point, {11, cellHalfHeight}, {1, ~std::uint64_t{0}, false}).empty();
        };
        if (!clear(position)) {
            position.x = at.x - clearance * facing_;
            if (!clear(position)) return;
        }
        const auto id = carriedCell_.Get<SceneId>().value;
        progress_.placedCells.insert_or_assign(id, CellPlacement{room_, BodyMotion2D{position}});
        progress_.carriedCell.reset();
        auto& transform = carriedCell_.Get<Transform2D>();
        transform.position = position;
        transform.rotation = 0;
        carriedCell_.Get<pixie::Name>().value = cellName;
        MakeCellDynamic(carriedCell_);
        cells_.push_back(carriedCell_);
        world.ResetInterpolation(carriedCell_);
        carriedCell_ = {};
    }

    std::optional<std::size_t> ReachableSocket(pxPoint at) const {
        for (std::size_t i = 0; i < sockets_.size(); ++i) {
            if (!progress_.installedCells[i] && Near(at, sockets_[i], 44)) return i;
        }
        return std::nullopt;
    }

    void InstallCell(World& world, std::size_t slot) {
        progress_.installedCells[slot] = carriedCell_.Get<SceneId>().value;
        progress_.carriedCell.reset();
        auto& transform = carriedCell_.Get<Transform2D>();
        transform.position = Position(sockets_[slot]);
        transform.rotation = 0;
        carriedCell_.Get<pixie::Name>().value = installedNames[slot];
        world.ResetInterpolation(carriedCell_);
        carriedCell_ = {};
        SetIndicator(socketIndicators_[slot], true);
        const bool powered = ElevatorPowered();
        SetIndicator(elevatorIndicator_, powered);
        PlayCue(world, powered ? powerSound : buttonSound, .62f);
    }

    void DeclareNeighbors(World& world) const {
        std::vector<DestinationId> neighbors;
        if (room_ > 0) neighbors.push_back(destinations[room_ - 1]);
        if (room_ < groundFloor) {
            neighbors.push_back(destinations[room_ + 1]);
        } else {
            for (std::size_t floor = groundFloor; floor <= coreFloor; ++floor) {
                if (floor != room_) neighbors.push_back(destinations[floor]);
            }
        }
        SetDestinationPreloadTargets(world, neighbors);
    }

    void SelectElevatorFloor(World& world, const Input& input, pxPoint at) {
        if (rideFloor_ || !ElevatorPowered() || !Near(at, elevator_, 42)) return;
        for (std::size_t i = 0; i < floorKeys.size(); ++i) {
            if (input.WasPressed(floorKeys[i]) && groundFloor + i != room_) {
                rideFloor_ = groundFloor + i;
                PlayCue(world, shutterSound, .58f);
                break;
            }
        }
    }

    void UpdateElevatorDoors() {
        if (!elevatorLeft_ || !elevatorRight_) return;
        const double offset = 23 + 61 * (1 - elevatorClosed_);
        elevatorLeft_.Get<Transform2D>().position.x = elevatorX - offset;
        elevatorRight_.Get<Transform2D>().position.x = elevatorX + offset;
    }

    void TravelBetweenFloors(World& world, pxPoint at, double delta) {
        if (rideFloor_) {
            const auto transition = LatestDestinationTransition(world);
            if (transition.status == DestinationTransitionStatus::Refused && transition.requested == destinations[*rideFloor_]) {
                rideFloor_.reset();
            } else {
                elevatorClosed_ = std::min(1.0, elevatorClosed_ + delta * 2.3);
                UpdateElevatorDoors();
                if (elevatorClosed_ >= 1) RequestTravel(world, *rideFloor_, Arrival::Elevator);
                return;
            }
        }
        elevatorClosed_ = std::max(0.0, elevatorClosed_ - delta * 3.2);
        UpdateElevatorDoors();
        if (at.x <= 45) {
            RequestTravel(world, room_ - 1, room_ == groundFloor ? Arrival::Corridor : Arrival::LowerLanding);
        } else if (room_ < coreFloor && at.x >= 1192 && at.y > 295) {
            RequestTravel(world, room_ + 1, Arrival::UpperLanding);
        }
    }

    std::string_view Objective() const {
        switch (room_) {
        case 0: return "Reach the transit door.";
        case 1: return accessOpen_ ? "Access granted. Cross the doorway." : "Press E at the wall switch.";
        case 2: return loaded_ ? "Pressure detected. Exit to the right." : "Push the crate onto the pressure plate.";
        case 3: return powerOn_ ? "Lights online. Pendulum Bay is open." : "Press E at the power lever.";
        case pendulumRoom: return "Push the test weight or continue right.";
        case groundFloor: return "Stairs down on the right. Reach the core.";
        case machineryFloor: return ElevatorPowered() ? "Elevator online. Stairs at both ends." : "Fit two cells in the sockets left of the lift.";
        default: return progress_.coreOn ? "Core online. Laboratory power restored." : "Bring the core online at the far end.";
        }
    }

    bool ExitUnlocked() const {
        switch (room_) {
        case 0: return entryOpened_;
        case 1: return accessOpen_;
        case 2: return loaded_;
        case 3: return powerOn_;
        default: return false;
        }
    }

    void StartAudio(World& world) {
        startedAudio_ = true;
        if (auto* audio = SceneAudio(world)) {
            audio->SetVolume(progress_.muted ? 0.0f : labVolume);
            for (const auto sound : sounds) audio->Preload(sound);
            audio->Loop(ambience, .36f);
        }
    }

    void PlayCue(World& world, std::string_view sound, float gain) {
        if (auto* audio = SceneAudio(world); audio && audio->Play(sound, gain)) {
            LogInfo(std::string("Lumen Lab audio cue: ") + std::string(sound));
        }
    }

    void UpdateFixtures(double delta) {
        fixtureTime_ += delta;
        for (const auto& fixture : fixtures_) {
            const auto& rest = fixture.rest;
            const auto phase = fixtureTime_ * 1.1 + rest.position.x * .013;
            const auto angle = .016 * std::sin(phase);
            const auto arm = rest.position.y - lampPivotY;
            auto& transform = fixture.entity.Get<Transform2D>();
            transform.position = {rest.position.x - arm * std::sin(angle), lampPivotY + arm * std::cos(angle)};
            transform.rotation = rest.rotation + angle;
        }
    }

    void EnsurePendulumJoint(World& world) {
        auto* physics = ScenePhysicsWorld2D(world);
        if (!physics || physics->ContainsJoint(pendulumJoint_)) return;
        const auto mount = SceneBody2D(world, pendulumMount_.Id());
        const auto bob = SceneBody2D(world, pendulum_.Id());
        if (mount.value && bob.value) {
            pendulumJoint_ = physics->AddRevoluteJoint(mount, bob, {{0, 0}, {0, -pendulumLength}});
        }
    }

    void UpdatePendulumRod() {
        const auto mount = Position(pendulumMount_);
        const auto& bob = pendulum_.Get<Transform2D>();
        auto& rod = pendulumRod_.Get<Transform2D>();
        rod.position = {mount.x + .47 * (bob.position.x - mount.x), mount.y + .47 * (bob.position.y - mount.y)};
        rod.rotation = bob.rotation;
    }

    void UpdatePendulum(World& world, double delta) {
        if (!pendulumRod_) return;
        UpdatePendulumRod();
        impactCooldown_ = std::max(0.0, impactCooldown_ - delta);
        const auto* coupling = CharacterCoupling2D(world, player_.Id());
        const auto bob = pendulum_.Id();
        const auto player = player_.Id();
        const bool contact = std::ranges::any_of(ScenePhysicsEvents2D(world), [&](const ScenePhysicsEvent2D& event) {
            return event.event.kind == PhysicsEventKind2D::Begin && event.event.pair == PhysicsPairKind2D::Contact
                && ((event.entityA == bob && event.entityB == player) || (event.entityB == bob && event.entityA == player));
        });
        if (impactCooldown_ == 0 && (contact || (coupling && coupling->pushedImpulse > 5 &&
                Near(Position(player_), pendulum_, 78)))) {
            PlayCue(world, impactSound, .72f);
            impactCooldown_ = .48;
        }
    }

    void UpdateCamera(Camera2D& camera, double playerX, bool immediate) {
        const auto box = camera.Viewport();
        if (box.width <= 0 || box.height <= 0) return;
        constexpr double frameWidth = 850;
        constexpr double frameHeight = 490;
        constexpr double corridorCenterY = 108;
        camera.SetZoom(std::min(box.width / frameWidth, box.height / frameHeight));
        const bool hasLandings = room_ >= groundFloor;
        const pxPoint minimum{0, (hasLandings ? 90 : corridorCenterY) - frameHeight / 2};
        const pxPoint maximum{widths[room_], (hasLandings ? 192 : corridorCenterY) + frameHeight / 2};

        auto target = camera;
        target.SetCenter({playerX, hasLandings ? Position(player_).y - 133 : corridorCenterY});
        target.ConstrainTo(minimum, maximum);
        const auto center = target.Center();
        const auto current = camera.Center();
        camera.SetCenter(immediate ? center : pxPoint::Lerp(current, center, .15));
        camera.ConstrainTo(minimum, maximum);
    }

    bool CrateOnPlate(World& world, pxPoint plate, double halfWidth) const {
        const auto* physics = SceneCollisionWorld2D(world);
        const auto body = SceneBody2D(world, crate_.Id());
        if (!physics || !body.value) return false;
        const auto at = Position(crate_);
        const auto half = crate_.Get<Collider2D>().halfSize.x;
        const double overlap = std::min(at.x + half, plate.x + halfWidth)
                             - std::max(at.x - half, plate.x - halfWidth);
        if (overlap < (crateOnPlate_ ? 8 : 12)) return false;
        // Box2D also reports speculative contacts. Require upward support from the floor.
        return std::ranges::any_of(physics->BodyContacts(body), [&](const auto& contact) {
            if (contact.separation > 1) return false;
            const bool crateFirst = contact.a.body == body;
            const auto other = crateFirst ? contact.b.collider : contact.a.collider;
            return SceneColliderEntity2D(world, other) == floor_.Id()
                && (crateFirst ? contact.normal.y : -contact.normal.y) > .5;
        });
    }

    void UpdatePressure(World& world, double delta) {
        if (!plate_ || !floor_) return;
        const auto* motion = CharacterMotion2D(world, player_.Id());
        const auto at = Position(player_);
        const auto plate = Position(plate_);
        const auto halfWidth = plate_.Get<Shape>().size.x;
        const auto floorTop = Position(floor_).y - floor_.Get<Collider2D>().halfSize.y;
        const auto& motor = player_.Get<CharacterMotor2D>();
        const double feet = at.y + motor.radius + motor.halfSegment;
        const bool playerOnPlate = motion && motion->grounded && std::abs(at.x - plate.x) <= halfWidth
            && std::abs(feet - floorTop) < 2;
        crateOnPlate_ = crate_ && CrateOnPlate(world, plate, halfWidth);
        const bool loaded = playerOnPlate || crateOnPlate_;
        if (loaded_ != loaded) PlayCue(world, plateSound, loaded ? .78f : .48f);
        loaded_ = loaded;
        const double goal = loaded_ ? 1 : 0;
        plateDepth_ += std::clamp(goal - plateDepth_, -delta * 8, delta * 8);
        plate_.Get<Transform2D>().position.y = plateRestY + plateTravel * plateDepth_;
        SetIndicator(loadIndicator_, loaded_);
    }

    void ApplyShutter() {
        if (!shutter_) return;
        shutter_.Get<Transform2D>().position.y = closedShutterY - 116 * shutterOpen_;
        if (barrier_) barrier_.Get<Collider2D>().enabled = shutterOpen_ < .96;
    }

    void UpdateLights() {
        for (auto lamp : lamps_) {
            auto& light = lamp.Get<Light2D>();
            light.enabled = powerOn_;
            light.intensity = lightLevel_ * 1.8;
            lamp.Get<Emission2D>().intensity = lightLevel_ * .88;
        }
        if (!lever_) return;
        lever_.Get<Transform2D>().rotation = -.43 + .96 * lightLevel_;
        SetIndicator(powerIndicator_, powerOn_);
    }

    void RequestTravel(World& world, std::size_t next, Arrival arrival = Arrival::Corridor) {
        if (RequestDestination(world, destinations[next], static_cast<std::uint64_t>(arrival)) == DestinationRequest::Queued) {
            SetDestinationHandoff(world, CaptureCheckpoint(world));
        }
    }

    std::string CaptureCheckpoint(World& world) {
        progress_.departed = room_;
        const auto* cellPhysics = SceneCollisionWorld2D(world);
        for (const auto cell : cells_) {
            if (!cell) continue;
            const auto body = SceneBody2D(world, cell.Id());
            const auto& transform = cell.Get<Transform2D>();
            const auto motion = cellPhysics && body.value ? cellPhysics->BodyMotion(body)
                : BodyMotion2D{transform.position, transform.rotation};
            progress_.placedCells.insert_or_assign(cell.Get<SceneId>().value, CellPlacement{room_, motion});
        }
        if (room_ == 1) progress_.accessOpen = accessOpen_;
        if (crate_) {
            if (const auto* physics = SceneCollisionWorld2D(world)) {
                const auto body = SceneBody2D(world, crate_.Id());
                if (body.value) {
                    progress_.crate = physics->BodyMotion(body);
                    progress_.crateOnPlate = crateOnPlate_;
                }
            }
        }
        if (room_ == 3) progress_.powerOn = powerOn_;
        if (pendulum_) {
            const auto* physics = SceneCollisionWorld2D(world);
            const auto body = SceneBody2D(world, pendulum_.Id());
            if (physics && body.value) progress_.pendulum = physics->BodyMotion(body);
        }
        return EncodeCheckpoint({progress_, Position(player_), facing_, entryOpened_});
    }

    void ReportCheckpoint(std::string_view message) {
        checkpointNotice_ = message;
        checkpointNoticeTime_ = 3.5;
        LogInfo(checkpointNotice_);
    }

    std::filesystem::path CheckpointPath() const {
        const auto folder = UserDataFolder(Name());
        if (folder.empty()) return {};
        std::error_code error;
        const auto path = std::filesystem::absolute(folder / "checkpoint.json", error);
        return error ? std::filesystem::path{} : path;
    }

    void SaveCurrentCheckpoint(World& world) {
        if (rideFloor_ || LatestDestinationTransition(world).status == DestinationTransitionStatus::Pending) {
            ReportCheckpoint("Finish changing rooms before saving");
            return;
        }
        const auto path = CheckpointPath();
        if (path.empty()) {
            ReportCheckpoint("Checkpoint folder unavailable");
            return;
        }
        const auto error = WriteCheckpoint(path, {ActiveDestination(world), CaptureCheckpoint(world)});
        if (!error.empty()) LogWarning(error);
        ReportCheckpoint(error.empty() ? "Checkpoint saved" : "Checkpoint could not be saved");
    }

    void LoadSavedCheckpoint(World& world) {
        if (rideFloor_ || LatestDestinationTransition(world).status == DestinationTransitionStatus::Pending) {
            ReportCheckpoint("Finish changing rooms before loading");
            return;
        }
        const auto path = CheckpointPath();
        if (path.empty()) {
            ReportCheckpoint("Checkpoint folder unavailable");
            return;
        }
        auto saved = ReadCheckpoint(path);
        if (!saved.value) {
            if (!saved.error.empty()) LogWarning(saved.error);
            ReportCheckpoint(saved.error.empty() ? "No checkpoint saved" : "Checkpoint could not be read");
            return;
        }
        const auto destination = std::ranges::find(destinations, saved.value->destination);
        const auto state = DecodeCheckpoint(saved.value->payload);
        if (!state || destination == destinations.end() ||
            state->progress.departed != static_cast<std::size_t>(destination - destinations.begin())) {
            ReportCheckpoint("Invalid Lumen Lab checkpoint");
            return;
        }
        loadingCheckpoint_ = RequestCheckpoint(world, std::move(*saved.value)) == DestinationRequest::Queued;
        if (loadingCheckpoint_) ReportCheckpoint("Loading checkpoint");
        else ReportCheckpoint("Checkpoint could not be loaded");
    }

    void UpdateRoom(World& world, double delta) {
        checkpointNoticeTime_ = std::max(0.0, checkpointNoticeTime_ - delta);
        const auto at = Position(player_);
        visor_.Get<Transform2D>().position = {at.x + 4 * facing_, at.y - 10};
        UpdateCarriedCell();
        UpdateFlashlight(world);

        UpdatePressure(world, delta);
        UpdatePendulum(world, delta);
        if (room_ == 0 && at.x >= widths[0] - 245) entryOpened_ = true;
        const bool inDoorway = std::abs(at.x - (widths[room_] - 92)) <= 27;
        const double target = ExitUnlocked() || (inDoorway && shutterOpen_ >= .96) ? 1 : 0;
        if (shutter_ && shutterTarget_ != target) {
            PlayCue(world, shutterSound, .8f);
            shutterTarget_ = target;
        }
        shutterOpen_ += std::clamp(target - shutterOpen_, -delta * 1.9, delta * 2.7);
        ApplyShutter();
        SetIndicator(indicator_, shutterOpen_ >= .96);

        if (powerOn_) lightLevel_ = std::min(1.0, lightLevel_ + delta * 3.6);
        UpdateLights();
        UpdateFixtures(delta);
        if (saveRequested_) {
            saveRequested_ = false;
            SaveCurrentCheckpoint(world);
        }

        if (LatestDestinationTransition(world).status == DestinationTransitionStatus::Pending) {
            if (!loadingCheckpoint_) SetDestinationHandoff(world, CaptureCheckpoint(world));
        } else if (room_ >= groundFloor) {
            TravelBetweenFloors(world, at, delta);
        } else if (room_ == pendulumRoom && at.x >= widths[room_] - 53) {
            RequestTravel(world, groundFloor);
        } else if (room_ > 0 && at.x <= 48) {
            RequestTravel(world, room_ - 1);
        } else if (room_ + 1 < destinations.size() && shutterOpen_ >= .96 && at.x >= widths[room_] - 53) {
            RequestTravel(world, room_ + 1);
        }
    }

    void ResetRoom(World& world) {
        player_.Get<Transform2D>().position = resetPosition_;
        visor_.Get<Transform2D>().position = {resetPosition_.x + 4 * facing_, resetPosition_.y - 10};
        rideFloor_.reset();
        elevatorClosed_ = 0;
        UpdateElevatorDoors();
        world.ResetInterpolation(player_);
        world.ResetInterpolation(visor_);
        UpdateCarriedCell();
        if (carriedCell_) world.ResetInterpolation(carriedCell_);
        UpdateFlashlight(world);
        world.ResetInterpolation(flashlight_);
        entryOpened_ = false;
        shutterOpen_ = 0;
        shutterTarget_ = 0;
        if (room_ == 1) {
            accessOpen_ = false;
            progress_.accessOpen = false;
            SetIndicator(indicator_, false);
        }
        if (crate_) {
            progress_.crate.reset();
            progress_.crateOnPlate = false;
            crateOnPlate_ = false;
            loaded_ = false;
            plateDepth_ = 0;
            ResetBody(world, crate_, initialCrate_);
        }
        if (room_ == 3) {
            powerOn_ = false;
            lightLevel_ = 0;
            progress_.powerOn = false;
            UpdateLights();
        }
        if (pendulumRod_) {
            progress_.pendulum.reset();
            ResetBody(world, pendulum_, initialPendulum_);
            UpdatePendulumRod();
            world.ResetInterpolation(pendulumRod_);
        }
        ApplyShutter();
        ResetSceneMovement2D(world);
    }

    Progress progress_;
    std::size_t room_ = 0;
    Entity player_, visor_, flashlight_, shutter_, barrier_, button_, indicator_, previousIndicator_;
    Entity crate_, plate_, floor_, loadIndicator_, lever_, powerIndicator_;
    Entity pendulumMount_, pendulum_, pendulumRod_;
    Entity carriedCell_, elevator_, elevatorLeft_, elevatorRight_, elevatorIndicator_, coreSwitch_;
    std::array<Entity, 2> sockets_;
    std::array<Entity, 2> socketIndicators_;
    std::vector<Entity> cells_;
    std::array<Entity, smallItemStyles.size()> smallItems_;
    std::optional<std::size_t> rideFloor_;
    pxPoint resetPosition_;
    double elevatorClosed_ = 0;
    JointHandle2D pendulumJoint_;
    std::vector<Entity> lamps_;
    std::vector<FixturePart> fixtures_;
    Transform2D initialCrate_, initialPendulum_;
    bool startedAudio_ = false;
    bool entryOpened_ = false;
    bool accessOpen_ = false;
    bool powerOn_ = false;
    bool loaded_ = false;
    bool crateOnPlate_ = false;
    bool saveRequested_ = false;
    bool loadingCheckpoint_ = false;
    bool checkpointRestored_ = false;
    std::string checkpointNotice_;
    double checkpointNoticeTime_ = 0;
    double facing_ = 1;
    double shutterOpen_ = 0;
    double shutterTarget_ = 0;
    double plateDepth_ = 0;
    double lightLevel_ = 0;
    double fixtureTime_ = 0;
    double impactCooldown_ = 0;
};

} // namespace

std::unique_ptr<Project> CreateProject() { return std::make_unique<LumenLab>(); }

} // namespace pixie
