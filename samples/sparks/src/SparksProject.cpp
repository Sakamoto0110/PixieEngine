#include "SparksProject.hpp"
#include "pixie/core/Log.hpp"
#include "pixie/runtime/ComponentTypes.hpp"
#include "pixie/runtime/Name.hpp"
#include "pixie/runtime/ParticlePhysics2D.hpp"
#include "pixie/runtime/ParticleSystem.hpp"
#include "pixie/runtime/Scene.hpp"
#include "pixie/runtime/SceneMovement2D.hpp"
#include "pixie/runtime/Shape.hpp"
#include "pixie/runtime/World.hpp"
#include <algorithm>
#include <cmath>
#include <memory>

using namespace pixie;
namespace {
Entity Named(World& world, std::string_view name) {
    for (auto [id, existing] : world.Registry().view<const Name>().each())
        if (existing.value == name) return world.Wrap(id);
    auto entity = world.Create(name); AddToScene(entity); return entity;
}
}
void SparksProject::Describe(ComponentTypes& types) const {
    types.Add<SparksScenario>("SparksScenario").Scenario()
        .Field<&SparksScenario::burstCount>("burstCount").Label("click burst").Tooltip("Sparks emitted by each click on empty space.").Range(1, 1000);
}
void SparksProject::Build(World& world, Camera2D&) {
    scenario_ = Named(world, "scenario");
    if (!scenario_.Has<SparksScenario>()) scenario_.Add<SparksScenario>();
    floor_ = Named(world, "floor");
    if (!floor_.Has<Transform2D>()) {
        floor_.Add<Transform2D>().position = {0, 150};
        floor_.Add<Collider2D>().halfSize = {430, 10};
        auto& shape = floor_.Add<Shape>(); shape.size = {430, 10}; shape.color = {75, 95, 120};
    }
    box_ = Named(world, "drag box");
    if (!box_.Has<Transform2D>()) {
        box_.Add<Transform2D>().position = {-120, 122};
        box_.Add<Collider2D>().halfSize = {18, 18};
        auto& body = box_.Add<RigidBody2D>(); body.massOverride = 1; body.fixedRotation = true;
        auto& shape = box_.Add<Shape>(); shape.size = {18, 18}; shape.color = {90, 180, 245};
    }
    pool_ = Named(world, "sparks");
    if (!pool_.Has<ParticleSystem>()) {
        auto& system = pool_.Add<ParticleSystem>(); system.capacity = 10000;
        system.style.shape = ParticleShape::Streak;
        system.style.additive = true;
        pool_.Add<ParticlePhysics2D>().collisionRadius = 1.5;
    }
    player_ = Named(world, "player");
    if (!player_.Has<Transform2D>()) {
        player_.Add<Transform2D>().position = {-220, 116};
        auto& motor = player_.Add<CharacterMotor2D>(); motor.acceleration = 4500; motor.maxPushForce = 2500;
        player_.Add<KeyboardControl2D>();
        auto& shape = player_.Add<Shape>(); shape.size = {12, 24}; shape.color = {245, 220, 100};
    }
    initialBox_ = previousBox_ = box_.Get<Transform2D>().position;
    initialPlayer_ = player_.Get<Transform2D>().position;
    seed_ = world.GetRandom().Seed();
    dragRemainder_ = 0;
    InstallSceneMovement2D(world);
    world.AddSystem(SystemPhase::PostUpdate, "sparks.floor-contact",
        [this](World& current, const FrameTime&, const Input&) { FloorSparks(current); });
    LogInfo("sparks: A/D or arrows move the player; Space jumps; push the blue box for floor sparks; click fires a burst; R resets");
}
void SparksProject::Burst(World& world, pxPoint at, int count, double direction) {
    auto& system = pool_.Get<ParticleSystem>();
    auto& random = world.GetRandom();
    for (int i=0; i<count; ++i) {
        const pxVec2f velocity{static_cast<float>(random.Range(-200, 200)+direction),
                              static_cast<float>(random.Range(-340, -60))};
        const pxColorRgba color{255, static_cast<std::uint8_t>(random.Int(110, 220)), 35};
        if (!system.Emit({static_cast<float>(at.x), static_cast<float>(at.y)}, velocity,
                         static_cast<float>(random.Range(1.5, 3.0)), color,
                         1.5f, ParticleShape::Streak, true)) break;
    }
}
bool SparksProject::SpawnAt(World& world, pxPoint at) {
    Burst(world, at, std::clamp(scenario_.Get<SparksScenario>().burstCount, 1, 1000));
    return true;
}
void SparksProject::ResetRoom(World& world) {
    pool_.Get<ParticleSystem>().particles.clear();
    box_.Get<Transform2D>().position = initialBox_;
    player_.Get<Transform2D>().position = initialPlayer_;
    ResetSceneMovement2D(world);
    world.GetRandom().Reseed(seed_);
    previousBox_ = initialBox_;
    dragRemainder_ = 0;
}
void SparksProject::BeforeStep(World& world, Camera2D& camera, const Input& input) {
    player_.Get<KeyboardControl2D>().enabled = !input.WasPressed(Key::R);
    if (input.WasPressed(Key::R)) { ResetRoom(world); return; }
    if (input.WasPressed(MouseButton::Left)) SpawnAt(world, camera.ScreenToWorld(input.Cursor()));
}
void SparksProject::FloorSparks(World& world) {
    const auto position = box_.Get<Transform2D>().position;
    const auto half = box_.Get<Collider2D>().halfSize;
    const auto floorAt = floor_.Get<Transform2D>().position;
    const auto floorHalf = floor_.Get<Collider2D>().halfSize;
    const double top = floorAt.y-floorHalf.y;
    const double old = previousBox_.x, dx = position.x-old;
    previousBox_ = position;
    if (std::abs(position.y+half.y-top) > 1 || std::abs(dx) < 0.02) return;
    if (position.x+half.x < floorAt.x-floorHalf.x || position.x-half.x > floorAt.x+floorHalf.x) return;
    dragRemainder_ += std::abs(dx)*0.6;
    const int count = std::min(static_cast<int>(dragRemainder_), 500);
    dragRemainder_ -= count;
    for (int i=0; i<count; ++i) {
        const double fraction = (i+0.5)/count;
        Burst(world, {old+dx*fraction+(dx>0 ? -half.x : half.x), top-2}, 1,
              dx>0 ? -80 : 80);
    }
}
namespace pixie {
std::unique_ptr<Project> CreateProject() { return std::make_unique<SparksProject>(); }
}
