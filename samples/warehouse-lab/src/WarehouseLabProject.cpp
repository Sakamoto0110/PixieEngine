#include "pixie/core/Log.hpp"
#include "pixie/render/3d/Camera3D.hpp"
#include "pixie/runtime/CollisionWorld3D.hpp"
#include "pixie/runtime/Name.hpp"
#include "pixie/runtime/Project.hpp"
#include "pixie/runtime/ScreenCanvas.hpp"
#include "pixie/runtime/StaticModel3D.hpp"
#include "pixie/runtime/World.hpp"
#include "pixie/runtime/WorldView3D.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace pixie {
namespace {

constexpr pxVec3 kUp{0, 1, 0};
constexpr pxVec3 kDown{0, -1, 0};
constexpr double kPlayerHeight = 1.64;
constexpr double kCapsuleOffset = 0.81;
constexpr double kBallRadius = 0.19;
constexpr double kGravity = 9.81;
constexpr double kReach = 2.6;
constexpr std::size_t kRoomCount = 6;
constexpr std::array<std::string_view, 3> kGIAlgorithms{
    "Irradiance Probes", "Light Propagation Volumes", "Reflective Shadow Maps"};
constexpr std::array<std::string_view, 8> kGIControls{
    "Algorithm", "IndirectLightingEnabled", "IndirectIntensity", "BounceCount",
    "ProbeResolution", "ProbeSpacing", "UpdateBudgetMs", "VisibilityWeighting"};

struct PendantColor {
    std::string_view suffix;
    const char* litModel;
    pxVec3f color;
};

constexpr std::array kPendantColors{
    PendantColor{" red", "models/pendant-red.glb", {1.0f, 0.08f, 0.045f}},
    PendantColor{" green", "models/pendant-green.glb", {0.08f, 1.0f, 0.13f}},
    PendantColor{" blue", "models/pendant-blue.glb", {0.11f, 0.28f, 1.0f}},
    PendantColor{"", "models/pendant-on.glb", {1.0f, 0.81f, 0.62f}},
};

std::string_view AssetName(const StaticModelInstance3D& instance) {
    auto name = std::string_view(instance.model);
    name.remove_prefix(name.find_last_of('/') + 1);
    return name.substr(0, name.find_last_of('.'));
}

Transform3D Pose(const StaticModelInstance3D& instance) {
    return {{instance.x, instance.y, instance.z},
            glm::dquat(glm::radians(pxVec3{instance.rotationX, instance.rotationY, instance.rotationZ})),
            {instance.scaleX, instance.scaleY, instance.scaleZ}};
}

void SetPosition(StaticModelInstance3D& instance, pxVec3 point) {
    instance.x = point.x;
    instance.y = point.y;
    instance.z = point.z;
}

pxVec3 Forward(double yaw, double pitch = 0) {
    return {std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
}

Mesh3D MakeStairRamp() {
    Mesh3D ramp;
    constexpr pxVec3f normal{0, 0.848f, 0.530f};
    ramp.vertices = {{{-0.86f, 0, 0}, normal}, {{0.86f, 0, 0}, normal},
                     {{0.86f, 3, -4.48f}, normal}, {{-0.86f, 3, -4.48f}, normal},
                     {{0.86f, 3, -5.02f}, {0, 1, 0}}, {{-0.86f, 3, -5.02f}, {0, 1, 0}}};
    ramp.triangles = {{0, 1, 2}, {0, 2, 3}, {3, 2, 4}, {3, 4, 5}};
    return ramp;
}

Entity AddVisual(World& world, std::string_view label, std::string_view asset) {
    auto entity = world.Create(label);
    auto& instance = entity.Add<StaticModelInstance3D>();
    instance.model = std::string("models/") + std::string(asset) + ".glb";
    instance.visible = false;
    return entity;
}

enum class Interaction { None, Door, Shutter, Switch, Flashlight };

struct InteractionTarget {
    Interaction kind = Interaction::None;
    std::size_t index = 0;
};

std::size_t RoomCircuit(std::string_view name) {
    if (name.starts_with("Room ") && name.size() > 6 && name[5] >= '1' && name[5] <= '6' && name[6] == ' ')
        return static_cast<std::size_t>(name[5] - '0');
    return 0;
}

struct HingedPanel {
    Entity entity;
    Transform3D rest;
    ColliderId3D collider = 0;
    pxVec3 boxCenter{0};
    pxVec3 boxSize{1};
    double initialYaw = 0;
    double angle = 0;
    double openAngle = 98;
    bool open = false;
    bool door = false;
    bool exterior = false;
};

struct Pendant {
    Entity entity;
    std::size_t circuit;
    double pitch = 0;
    double roll = 0;
    const PendantColor* appearance;
};

struct WallSwitch {
    ColliderId3D collider;
    std::size_t circuit;
};

struct Ball {
    Entity entity;
    pxVec3 position{0};
    pxVec3 velocity{0};
    pxVec3 spin{0};
    double age = 0;
};

class WarehouseProject final : public Project {
public:
    std::string_view Name() const override { return "Warehouse lighting lab"; }
    pxColorRgba Background() const override { return {118, 154, 176}; }
    void Build(World& world, Camera2D&) override;
    void DrawScreen(World&, ScreenCanvas& screen) override;

private:
    WorldFrame3D Frame(FramebufferSize size);
    void Step(World& world, double seconds, const Input& input);
    ColliderId3D AddBox(const Transform3D& pose, pxVec3 center, pxVec3 size);
    Transform3D PanelBox(const HingedPanel& panel) const;
    void StepPanel(HingedPanel& panel, double seconds);
    InteractionTarget Aim() const;
    void Interact();
    void Throw(World& world);
    void StepBalls(double seconds);
    void SetFigure(double seconds);
    void SetTorch();
    void UpdateGIMenu(const Input& input);
    void DrawGI(ScreenCanvas& screen) const;
    pxVec3 Eye() const;

    Mesh3D box_ = MakeBoxMesh3D({0.5f, 0.5f, 0.5f});
    Mesh3D ramp_ = MakeStairRamp();
    CollisionWorld3D collision_;
    WorldView3D* view_ = nullptr;
    Entity dirt_, spawn_, flashlight_;
    std::vector<HingedPanel> panels_;
    std::vector<Pendant> pendants_;
    std::vector<WallSwitch> switches_;
    std::array<Entity, 10> figure_;
    ColliderId3D torchCollider_ = 0;
    std::vector<Ball> balls_;
    std::vector<Light3D> lights_;
    std::vector<ShadowView3D> spotShadows_;
    pxVec3 spawnPosition_{0, kCapsuleOffset + 0.02, 11};
    pxVec3 position_{0, kCapsuleOffset + 0.02, 11};
    double verticalSpeed_ = 0;
    double yaw_ = 0, pitch_ = 0, bodyYaw_ = 0;
    double gait_ = 0, speed_ = 0;
    bool running_ = false;
    std::array<bool, kRoomCount + 1> circuits_{};
    bool torchHeld_ = false;
    bool torchOn_ = false;
    bool discardLook_ = false;
    InteractionTarget aimed_;
    GIRequest3D gi_;
    bool giMenu_ = false;
    std::size_t giSelected_ = 0;
};

ColliderId3D WarehouseProject::AddBox(const Transform3D& pose, pxVec3 center, pxVec3 size) {
    return collision_.AddStaticMesh(box_, {pxVec3(pose.Matrix() * pxVec4(center, 1.0)), pose.rotation, size * pose.scale},
                                    {0.36, 0});
}

void WarehouseProject::Build(World& world, Camera2D&) {
    collision_.Clear();
    panels_.clear();
    pendants_.clear();
    switches_.clear();
    balls_.clear();
    lights_.reserve(MeshRenderer3D::kMaxLights);
    spotShadows_.reserve(MeshRenderer3D::kMaxShadows - 1);
    torchCollider_ = 0;
    dirt_ = spawn_ = flashlight_ = {};
    circuits_.fill(false);
    torchHeld_ = torchOn_ = running_ = discardLook_ = false;
    aimed_ = {};
    gi_ = {};
    gi_.minimum = {-18.6f, 0.18f, -48.7f};
    gi_.maximum = {18.6f, 7.35f, 7.5f};
    gi_.settings.IndirectLightingEnabled = true;
    gi_.settings.ProbeResolution = 6;
    gi_.settings.ProbeSpacing = 2.0f;
    gi_.settings.UpdateBudgetMs = 4.0f;
    giMenu_ = false;
    giSelected_ = 0;
    spawnPosition_ = {0, kCapsuleOffset + 0.02, 11};
    yaw_ = pitch_ = bodyYaw_ = gait_ = speed_ = verticalSpeed_ = 0;

    world.Each<const StaticModelInstance3D, const pixie::Name>(
        [&](Entity entity, const StaticModelInstance3D& instance, const pixie::Name& name) {
        if (!instance.visible) return;
        const auto asset = AssetName(instance);
        const auto pose = Pose(instance);
        if (name.value == "Player start") {
            spawn_ = entity;
            spawnPosition_ = pose.position + kUp * kCapsuleOffset;
            yaw_ = glm::radians(-instance.rotationY);
        } else if (asset == "dirt") {
            dirt_ = entity;
            auto ground = pose;
            ground.scale.x *= 32;
            ground.scale.z *= 32;
            AddBox(ground, {0, -0.5, 0}, {1, 1, 1});
        } else if (asset == "concrete" || asset == "deck" || asset == "steel") {
            AddBox(pose, {0, 0, 0}, {1, 1, 1});
        } else if (asset == "stairs") {
            collision_.AddStaticMesh(ramp_, pose, {0.25, 0});
        } else if (asset == "door" || asset == "window") {
            const bool door = asset == "door";
            const pxVec3 center = door ? pxVec3{1.10, 1.40, 0} : pxVec3{0.90, 0.60, 0};
            const pxVec3 size = door ? pxVec3{2.20, 2.80, 0.18} : pxVec3{1.80, 1.23, 0.18};
            const auto collider = AddBox(pose, center, size);
            const bool exterior = !door || name.value == "Entrance door";
            panels_.push_back({entity, pose, collider, center, size, instance.rotationY,
                               0, door ? 103.0 : -105.0, false, door, exterior});
        } else if (asset == "switch") {
            switches_.push_back({AddBox(pose, {0, 0, 0}, {0.38, 0.5, 0.26}), RoomCircuit(name.value)});
        } else if (asset == "table") {
            AddBox(pose, {0, 0.48, 0}, {2.4, 0.96, 1.15});
        } else if (asset == "flashlight") {
            flashlight_ = entity;
            torchCollider_ = AddBox(pose, {0, 0, 0}, {0.20, 0.16, 0.42});
        } else if (asset == "pendant") {
            const auto color = std::ranges::find_if(kPendantColors, [&](const PendantColor& choice) {
                return name.value.ends_with(choice.suffix);
            });
            pendants_.push_back({entity, RoomCircuit(name.value), instance.rotationX, instance.rotationZ, &*color});
        } else if (asset == "chrome" || asset == "amber" || asset == "ceramic" || asset == "glass" || asset == "frost") {
            AddBox(pose, {0, 0, 0}, {1.5, 1.5, 1.5});
        } else if (asset.starts_with("shinigami-")) {
            AddBox(pose, {0, 1.05, 0}, {0.92, 2.10, 0.78});
        }
    });

    position_ = spawnPosition_;
    bodyYaw_ = yaw_;
    view_ = &world.Registry().ctx().emplace<WorldView3D>(
        WorldView3D{[this](FramebufferSize size) { return Frame(size); }});
    view_->indirect = &gi_;
    view_->indirectGeometry = [](std::string_view name, std::string_view model) {
        return name != "Thrown sphere" && !model.starts_with("models/body-") &&
            !model.starts_with("models/pendant") && model != "models/flashlight.glb";
    };
    view_->indirectLight = [this](const Light3D& light) { return !torchOn_ || &light != lights_.data() + 1; };
    world.AddSystem(SystemPhase::PreUpdate, "Warehouse", [this](World& current, const FrameTime& time, const Input& input) {
        Step(current, time.delta, input);
    });
}

Transform3D WarehouseProject::PanelBox(const HingedPanel& panel) const {
    const auto rotation = panel.rest.rotation * glm::angleAxis(glm::radians(panel.angle), kUp);
    return {panel.rest.position + rotation * (panel.boxCenter * panel.rest.scale),
            rotation, panel.boxSize * panel.rest.scale};
}

void WarehouseProject::StepPanel(HingedPanel& panel, double seconds) {
    if (!panel.entity) return;
    const auto target = panel.open ? panel.openAngle : 0.0;
    if (panel.angle == target) return;
    panel.angle += std::clamp(target - panel.angle, -172 * seconds, 172 * seconds);
    panel.entity.Get<StaticModelInstance3D>().rotationY = panel.initialYaw + panel.angle;
    collision_.UpdateStaticMesh(panel.collider, box_, PanelBox(panel));
    if (panel.angle == target) ++gi_.revision;
}

pxVec3 WarehouseProject::Eye() const {
    return position_ + kUp * (kPlayerHeight - kCapsuleOffset) + Forward(yaw_) * 0.14;
}

InteractionTarget WarehouseProject::Aim() const {
    const auto hit = collision_.Raycast({Eye(), Forward(yaw_, pitch_)}, kReach);
    if (!hit) return {};
    for (std::size_t i = 0; i < panels_.size(); ++i)
        if (hit->collider == panels_[i].collider)
            return {panels_[i].door ? Interaction::Door : Interaction::Shutter, i};
    for (const auto& item : switches_)
        if (hit->collider == item.collider) return {Interaction::Switch, item.circuit};
    if (hit->collider == torchCollider_) return {Interaction::Flashlight};
    return {};
}

void WarehouseProject::Interact() {
    switch (aimed_.kind) {
        case Interaction::Door:
        case Interaction::Shutter: panels_[aimed_.index].open = !panels_[aimed_.index].open; break;
        case Interaction::Switch:
            circuits_[aimed_.index] = !circuits_[aimed_.index];
            ++gi_.revision;
            for (const auto& pendant : pendants_)
                if (pendant.circuit == aimed_.index)
                    pendant.entity.Get<StaticModelInstance3D>().model =
                        circuits_[aimed_.index] ? pendant.appearance->litModel : "models/pendant.glb";
            break;
        case Interaction::Flashlight:
            torchHeld_ = true;
            collision_.Remove(torchCollider_);
            torchCollider_ = 0;
            break;
        case Interaction::None: break;
    }
}

void WarehouseProject::Throw(World& world) {
    const auto forward = Forward(yaw_, pitch_);
    if (collision_.Raycast({Eye(), forward}, 0.79)) return;
    if (balls_.size() == 32) {
        balls_.front().entity.Destroy();
        balls_.erase(balls_.begin());
    }
    constexpr std::array materials{"chrome", "amber", "ceramic", "glass", "frost"};
    const int choice = world.GetRandom().Int(0, static_cast<int>(materials.size()) - 1);
    auto entity = AddVisual(world, "Thrown sphere", materials[static_cast<std::size_t>(choice)]);
    auto& instance = entity.Get<StaticModelInstance3D>();
    instance.visible = true;
    instance.scaleX = instance.scaleY = instance.scaleZ = kBallRadius;
    const auto start = Eye() + forward * 0.60;
    SetPosition(instance, start);
    balls_.push_back({entity, start, forward * 10.3 + kUp * 0.9});
}

void WarehouseProject::StepBalls(double seconds) {
    const Capsule3D sphere{kBallRadius, 0, {0.32, 0.53}};
    for (auto& ball : balls_) {
        ball.age += seconds;
        ball.velocity.y -= seconds * kGravity;
        const auto motion = collision_.MoveCapsule(ball.position, sphere, ball.velocity, seconds);
        ball.velocity = motion.velocity;
        if (motion.grounded && std::abs(ball.velocity.y) < 0.27) {
            ball.velocity.y = 0;
            const double drag = std::exp(-1.8 * seconds);
            ball.velocity.x *= drag;
            ball.velocity.z *= drag;
        }
        const auto distance = motion.position - ball.position;
        ball.spin += glm::degrees(glm::cross(kUp, distance) / kBallRadius);
        ball.position = motion.position;
        auto& instance = ball.entity.Get<StaticModelInstance3D>();
        SetPosition(instance, ball.position);
        instance.rotationX = ball.spin.x;
        instance.rotationZ = ball.spin.z;
    }
    std::erase_if(balls_, [](auto& ball) {
        if (ball.age < 80 && ball.position.y > -40) return false;
        ball.entity.Destroy();
        return true;
    });
}

void WarehouseProject::SetFigure(double seconds) {
    const auto difference = std::remainder(yaw_ - bodyYaw_, glm::two_pi<double>());
    bodyYaw_ += difference * (1 - std::exp(-10 * seconds));
    gait_ += speed_ * seconds * 3.8;
    const auto basis = glm::angleAxis(-bodyYaw_, kUp);
    const auto feet = position_ - kUp * kCapsuleOffset;
    const auto place = [&](std::size_t index, pxVec3 local, pxVec3 scale, double swing) {
        auto& instance = figure_[index].Get<StaticModelInstance3D>();
        SetPosition(instance, feet + basis * local);
        instance.visible = true;
        instance.scaleX = scale.x;
        instance.scaleY = scale.y;
        instance.scaleZ = scale.z;
        instance.rotationX = glm::degrees(swing);
        instance.rotationY = glm::degrees(-bodyYaw_);
    };
    place(0, {0, 1.16, 0.12}, {0.41, 0.48, 0.27}, 0);
    place(1, {0, 1.67, 0.20}, {0.19, 0.21, 0.18}, 0);
    for (std::size_t side = 0; side < 2; ++side) {
        const double sign = side == 0 ? -1 : 1;
        const double swing = std::sin(gait_) * std::min(speed_ / 4.0, 1.0) * sign;
        place(2 + side, {sign * 0.29, 1.08, 0.10 + swing * 0.10}, {0.14, 0.52, 0.14}, swing * 0.48);
        place(4 + side, {sign * 0.12, 0.69, 0.12 - swing * 0.10}, {0.18, 0.43, 0.19}, -swing * 0.50);
        place(6 + side, {sign * 0.12, 0.32 + std::max(0.0, swing) * 0.09, 0.12 - swing * 0.21},
              {0.16, 0.38, 0.16}, -swing * 0.39);
        place(8 + side, {sign * 0.12, 0.10 + std::max(0.0, swing) * 0.10, 0.03 - swing * 0.25},
              {0.17, 0.19, 0.34}, -swing * 0.19);
    }
}

void WarehouseProject::SetTorch() {
    if (!torchHeld_ || !flashlight_) return;
    auto& instance = flashlight_.Get<StaticModelInstance3D>();
    const auto right = glm::cross(Forward(yaw_), kUp);
    SetPosition(instance, Eye() + Forward(yaw_, pitch_) * 0.37 + right * 0.23 - kUp * 0.20);
    instance.rotationX = glm::degrees(pitch_);
    instance.rotationY = -glm::degrees(yaw_);
}

void WarehouseProject::Step(World& world, double seconds, const Input& input) {
    if (!running_) {
        running_ = true;
        constexpr std::array bodyParts{"Torso", "Head", "Left arm", "Right arm", "Left thigh", "Right thigh",
                                       "Left shin", "Right shin", "Left boot", "Right boot"};
        for (std::size_t i = 0; i < bodyParts.size(); ++i)
            figure_[i] = AddVisual(world, bodyParts[i], i < 4 ? "body-gold" : i < 8 ? "body-blue" : "body-dark");
        if (spawn_) spawn_.Get<StaticModelInstance3D>().visible = false;
        if (dirt_) {
            auto& ground = dirt_.Get<StaticModelInstance3D>();
            ground.scaleX *= 32;
            ground.scaleZ *= 32;
        }
    }
    for (const auto& event : input.Events())
        if (const auto* focus = std::get_if<InputFocusEvent>(&event); focus && !focus->focused)
            view_->capturesPointer = false;
    UpdateGIMenu(input);
    if (input.WasPressed(MouseButton::Right) || input.WasPressed(Key::Escape)) view_->capturesPointer = false;
    if (input.WasPressed(MouseButton::Left) && !view_->capturesPointer && !giMenu_) {
        view_->capturesPointer = true;
        discardLook_ = true;
    }
    if (view_->capturesPointer) {
        const auto look = input.CursorMoved();
        if (!discardLook_) {
            yaw_ = std::remainder(yaw_ + look.x * 0.0027, glm::two_pi<double>());
            pitch_ = std::clamp(pitch_ - look.y * 0.0027, -1.48, 1.48);
        }
        if (look.x != 0 || look.y != 0) discardLook_ = false;
    }
    const auto forward = Forward(yaw_);
    const auto right = glm::cross(forward, kUp);
    const auto axis = [&](Key pos, Key neg) {
        return giMenu_ ? 0.0 : double(input.IsDown(pos)) - double(input.IsDown(neg));
    };
    auto walk = forward * axis(Key::W, Key::S) + right * axis(Key::D, Key::A);
    if (glm::length(walk) > 1) walk = glm::normalize(walk);
    walk *= 4.0;
    verticalSpeed_ -= seconds * kGravity;
    const Capsule3D actor{0.28, kCapsuleOffset - 0.28, {0, 0}};
    const auto motion = collision_.MoveCapsule(position_, actor, walk + kUp * verticalSpeed_, seconds);
    const auto traveled = motion.position - position_;
    speed_ = glm::length(pxVec2(traveled.x, traveled.z)) / seconds;
    position_ = motion.position;
    verticalSpeed_ = motion.grounded ? 0.0 : motion.velocity.y;
    if (position_.y < -20) {
        position_ = spawnPosition_;
        verticalSpeed_ = 0;
    }

    aimed_ = Aim();
    if (!giMenu_ && input.WasPressed(Key::E)) Interact();
    if (!giMenu_ && torchHeld_ && input.WasPressed(Key::F)) torchOn_ = !torchOn_;
    if (!giMenu_ && input.WasPressed(MouseButton::Left)) Throw(world);
    for (auto& panel : panels_) StepPanel(panel, seconds);
    SetFigure(seconds);
    SetTorch();
    StepBalls(seconds);

    if (giMenu_) return;
    for (std::size_t i = 0; i < pendants_.size(); ++i) {
        auto& instance = pendants_[i].entity.Get<StaticModelInstance3D>();
        instance.rotationX = pendants_[i].pitch + std::sin(world.Elapsed() * 1.19 + double(i)) * 3.2;
        instance.rotationZ = pendants_[i].roll + std::sin(world.Elapsed() * 0.94 + double(i) * 2.1) * 2.5;
    }
}

WorldFrame3D WarehouseProject::Frame(FramebufferSize size) {
    const auto eye = Eye();
    const auto aim = Forward(yaw_, pitch_);
    Camera3D camera, sunCamera;
    camera.SetViewport(size);
    camera.LookAt(eye, eye + aim);
    camera.SetPerspective(66, 0.045, 245);
    const auto sun = glm::normalize(pxVec3{-0.56, -0.92, -0.76});
    lights_.clear();
    spotShadows_.clear();
    lights_.push_back({.kind = LightKind3D::Directional, .direction = sun, .color = {1, 0.96f, 0.87f}, .intensity = 3.0f});
    sunCamera.SetViewport({1024, 1024});
    const pxVec3 center{0, 1.4, -21.0};
    sunCamera.LookAt(center - sun * 47.0, center);
    sunCamera.SetOrthographic(72, 0.1, 110);
    const auto addSpot = [&](Light3D light, float bias, double nearClip = 0.12) {
        if (lights_.size() == MeshRenderer3D::kMaxLights ||
            spotShadows_.size() + 1 == MeshRenderer3D::kMaxShadows) return;
        Camera3D shadow;
        shadow.SetViewport({1024, 1024});
        shadow.LookAt(light.position, light.position + light.direction);
        shadow.SetPerspective(2 * light.outerAngleDegrees, nearClip, light.range);
        spotShadows_.push_back({shadow.MakeView(), lights_.size(), bias});
        lights_.push_back(light);
    };
    if (torchOn_) {
        addSpot({.kind = LightKind3D::Spot, .position = eye + aim * 0.19, .direction = aim,
                 .color = {0.82f, 0.90f, 1.0f}, .intensity = 16, .range = 18,
                 .innerAngleDegrees = 19, .outerAngleDegrees = 37}, 0.0012f, 0.13);
    }
    for (const auto& pendant : pendants_) {
        if (!circuits_[pendant.circuit]) continue;
        const auto pose = Pose(pendant.entity.Get<StaticModelInstance3D>());
        const auto lens = pxVec3(pose.Matrix() * pxVec4(0, -1.24, 0, 1));
        const auto down = pose.rotation * kDown;
        const auto color = pendant.appearance->color;
        addSpot({.kind = LightKind3D::Spot, .position = lens, .direction = down,
                 .color = color, .intensity = 28, .range = 16,
                 .innerAngleDegrees = 34, .outerAngleDegrees = 61}, 0.0007f);
        // A small upward spill exposes the fixture and adjacent ceiling.
        if (pendant.circuit == 0 && lights_.size() < MeshRenderer3D::kMaxLights)
            lights_.push_back({.kind = LightKind3D::Point, .position = lens + down * 0.12,
                .color = color, .intensity = 0.82f, .range = 2.6f});
    }
    for (const auto& panel : panels_) {
        if (!panel.exterior || panel.angle == 0) continue;
        const auto inward = panel.rest.rotation * pxVec3{0, 0, -1};
        const auto opening = pxVec3(panel.rest.Matrix() * pxVec4(panel.boxCenter, 1.0));
        const auto amount = static_cast<float>(std::clamp(std::abs(panel.angle / panel.openAngle), 0.0, 1.0));
        // The sun remains directional. A shadowed aperture light approximates
        // diffuse sky at the opening, including windows on the shaded facade.
        addSpot({.kind = LightKind3D::Spot, .position = opening + inward * 0.19,
                 .direction = glm::normalize(inward + kDown * 0.41),
                 .color = {0.73f, 0.84f, 1.0f}, .intensity = amount * (panel.door ? 6.5f : 5.2f),
                 .range = 11, .innerAngleDegrees = 32, .outerAngleDegrees = 59}, 0.0008f);
    }
    Lighting3D lighting{{0, 0, 0}, {}, ShadowView3D{sunCamera.MakeView(), 0, 0.0016f}, std::nullopt};
    lighting.exteriorSky = ExteriorSky3D{{-18, -0.028f, -48.0f}, {18, 7.23f, 6.22f},
        {0.38f, 0.46f, 0.55f}, {0.12f, 0.09f, 0.07f}};
    lighting.lights = lights_;
    lighting.additionalShadows = spotShadows_;
    return {camera.MakeView(), lighting};
}

void WarehouseProject::UpdateGIMenu(const Input& input) {
    if (input.WasPressed(Key::F4)) {
        giMenu_ = !giMenu_;
        if (giMenu_) view_->capturesPointer = false;
    }
    if (!giMenu_) return;
    if (input.WasPressed(Key::Escape)) {
        giMenu_ = false;
        return;
    }
    if (input.WasPressed(Key::Up))
        giSelected_ = (giSelected_ + kGIControls.size() - 1) % kGIControls.size();
    if (input.WasPressed(Key::Down)) giSelected_ = (giSelected_ + 1) % kGIControls.size();
    const int delta = int(input.WasPressed(Key::Right)) - int(input.WasPressed(Key::Left));
    if (!delta) return;
    auto& settings = gi_.settings;
    switch (giSelected_) {
        case 0:
            settings.algorithm = GIAlgorithm3D((int(settings.algorithm) + delta + int(kGIAlgorithms.size())) %
                                               int(kGIAlgorithms.size()));
            break;
        case 1: settings.IndirectLightingEnabled = !settings.IndirectLightingEnabled; break;
        case 2: settings.IndirectIntensity = std::clamp(settings.IndirectIntensity + delta * 0.25f, 0.0f, 8.0f); break;
        case 3: settings.BounceCount = std::clamp(settings.BounceCount + delta, 1, 4); break;
        case 4: settings.ProbeResolution = std::clamp(settings.ProbeResolution + delta * 2, 4, 16); break;
        case 5: settings.ProbeSpacing = std::clamp(settings.ProbeSpacing + delta * 0.25f, 0.5f, 8.0f); break;
        case 6: settings.UpdateBudgetMs = std::clamp(settings.UpdateBudgetMs + delta * 0.5f, 0.5f, 12.0f); break;
        case 7: settings.VisibilityWeighting = std::clamp(settings.VisibilityWeighting + delta * 0.25f, 0.0f, 1.0f); break;
    }
}

void WarehouseProject::DrawGI(ScreenCanvas& screen) const {
    const TextStyle text{"fonts/inter-regular.ttf", 14, {225, 238, 245}};
    const TextStyle heading{"fonts/inter-regular.ttf", 15, {167, 230, 255}};
    const TextStyle muted{"fonts/inter-regular.ttf", 13, {182, 199, 210}};
    const auto& s = gi_.settings;
    const auto& m = gi_.statistics;
    const auto algorithm = kGIAlgorithms[std::size_t(s.algorithm)];
    constexpr double row = 18;
    screen.Rect({12, 12}, {310, 201}, {6, 14, 22, 224});
    screen.Rect({12, 12}, {3, 201}, {106, 202, 236, 255});
    screen.Text(algorithm, {24, 19}, heading);
    char buffer[128];
    std::snprintf(buffer, sizeof(buffer), "F4  GI settings  |  %s  %d%%",
        !s.IndirectLightingEnabled ? "Off" : m.converged ? "Ready" : "Updating", int(m.progress * 100));
    screen.Text(buffer, {24, 41}, muted);
    const auto line = [&](int index, const char* format, auto value) {
        std::snprintf(buffer, sizeof(buffer), format, value);
        screen.Text(buffer, {24, 64 + index * row}, text);
    };
    line(0, "GIUpdateTimeMs   %.2f ms", m.GIUpdateTimeMs);
    if (m.resolveSampleAvailable) line(1, "GIResolveTimeMs   %.2f ms", m.GIResolveTimeMs);
    else screen.Text("GIResolveTimeMs   --", {24, 64 + row}, text);
    line(2, "ProbesUpdatedPerFrame   %zu", m.ProbesUpdatedPerFrame);
    line(3, "GIMemoryUsage   %.2f MiB", double(m.GIMemoryUsage) / (1024 * 1024));
    line(4, "GIConvergenceTimeMs   %.0f ms", m.GIConvergenceTimeMs);
    line(5, "GIRaysTraced   %zu", m.GIRaysTraced);
    line(6, "GIVirtualPointLights   %zu", m.GIVirtualPointLights);
    line(7, "GIVolumeUploadTimeMs   %.2f ms", m.GIVolumeUploadTimeMs);
    if (!giMenu_) return;

    constexpr double top = 225;
    screen.Rect({12, top}, {398, 220}, {6, 14, 22, 243});
    screen.Text("GI debug settings", {24, top + 8}, heading);
    screen.Text("Up / Down  Select   Left / Right  Change   Esc  Close", {24, top + 30}, muted);
    const auto decimal = [&](float value, const char* format) {
        std::snprintf(buffer, sizeof(buffer), format, double(value));
        return std::string(buffer);
    };
    const std::array values{std::string(algorithm), std::string(s.IndirectLightingEnabled ? "On" : "Off"),
        decimal(s.IndirectIntensity, "%.2f"), std::to_string(s.BounceCount),
        std::to_string(s.ProbeResolution), decimal(s.ProbeSpacing, "%.2f m"),
        decimal(s.UpdateBudgetMs, "%.1f ms"), decimal(s.VisibilityWeighting, "%.2f")};
    for (std::size_t i = 0; i < kGIControls.size(); ++i) {
        const double y = top + 52 + i * 20;
        if (i == giSelected_) screen.Rect({17, y - 1}, {388, 19}, {40, 79, 96, 255});
        screen.Text(kGIControls[i], {24, y}, text);
        screen.Text(values[i], {211, y}, text);
    }
}

void WarehouseProject::DrawScreen(World&, ScreenCanvas& screen) {
    if (!running_) return;
    DrawGI(screen);
    if (giMenu_) return;
    const auto size = screen.Size();
    const pxPoint center{size.x * 0.5, size.y * 0.5};
    screen.Circle(center, 2.0, {232, 244, 239, 215});
    const TextStyle label{"fonts/inter-regular.ttf", 14, {234, 244, 238}};
    const pxColorRgba backing{9, 16, 17, 195};
    const auto hint = [&](std::string_view text, double y) {
        const auto width = screen.MeasureText(text, label).x;
        const double x = (size.x - width) * 0.5;
        screen.Rect({x - 9, y - 4}, {width + 18, 23}, backing);
        screen.Text(text, {x, y}, label);
    };
    std::string_view prompt;
    switch (aimed_.kind) {
        case Interaction::Door: prompt = panels_[aimed_.index].open ? "E  Close door" : "E  Open door"; break;
        case Interaction::Shutter: prompt = panels_[aimed_.index].open ? "E  Close window" : "E  Open window"; break;
        case Interaction::Switch:
            if (aimed_.index == 0) prompt = circuits_[0] ? "E  Turn pendants off" : "E  Turn pendants on";
            else prompt = circuits_[aimed_.index] ? "E  Turn room light off" : "E  Turn room light on";
            break;
        case Interaction::Flashlight: prompt = "E  Pick up flashlight"; break;
        case Interaction::None: break;
    }
    if (!prompt.empty()) hint(prompt, center.y + 23);
    if (!view_->capturesPointer) hint("Click viewport to aim   •   WASD to move   •   RMB releases mouse", size.y - 38);
    else if (torchHeld_) hint(torchOn_ ? "F  Flashlight off" : "F  Flashlight on", size.y - 38);
}

} // namespace

std::unique_ptr<Project> CreateProject() { return std::make_unique<WarehouseProject>(); }

} // namespace pixie
