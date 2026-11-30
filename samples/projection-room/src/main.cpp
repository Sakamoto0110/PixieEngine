#include "RoomMesh.hpp"

#include "pixie/app/Run.hpp"
#include "pixie/app/RunOptions.hpp"
#include "pixie/runtime/CameraFollow.hpp"
#include "pixie/runtime/CollisionWorld2D.hpp"
#include "pixie/runtime/LightingDrawing.hpp"
#include "pixie/runtime/ParticleSpawner.hpp"
#include "pixie/runtime/ParticleStep.hpp"
#include "pixie/runtime/ParticleSystem.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>

namespace projection_room {
namespace {

using namespace pixie;

constexpr pxPoint kStart{16, 175};
constexpr double kPlayerRadius = 15;
constexpr double kSpeed = 200;
constexpr double kTilt = 51;
constexpr CameraFollowSmoothing kFollow{0.16};
constexpr pxColorRgba kWall{105, 135, 157};
constexpr pxColorRgba kTrim{135, 172, 185};
constexpr pxColorRgba kCrate{151, 120, 84};

class Room final : public App {
public:
    Room(bool particleLights, bool overhead) : overhead_(overhead) {
        BuildRoom();
        sparks_ = AddPool({210, 95}, {255, 177, 68}, 3.3f, 31, 1.2f, true);
        dust_ = AddPool({-225, 142}, {150, 180, 218, 135}, 6.0f, 38, 2.6f, false);
        SetParticleLights(particleLights);
        AddParticleStep(world_);
    }

    bool Start(Window& window) override {
        window_ = &window;
        return mesh_.Create() && lighting_.Create() && particles_.Create();
    }

    void Stop() override {
        particles_.Destroy();
        lighting_.Destroy();
        mesh_.Destroy();
    }

    void Update(const FrameTime& time, const Input& input) override {
        previousPlayer_ = player_;
        previousFocus_ = focus_;
        if (input.WasPressed(Key::R)) {
            previousPlayer_ = player_ = previousFocus_ = focus_ = kStart;
            facing_ = -std::numbers::pi / 2;
        }
        if (input.WasPressed(Key::E)) SetParticleLights(!sparks_.Get<ParticleLight2D>().illuminates);
        if (input.WasPressed(Key::L)) headlamp_ = !headlamp_;
        if (input.WasPressed(Key::P)) overhead_ = !overhead_;

        const auto held = [&](Key letter, Key arrow) { return input.IsDown(letter) || input.IsDown(arrow) ? 1.0 : 0.0; };
        const pxVec2 movement{held(Key::D, Key::Right) - held(Key::A, Key::Left),
                              held(Key::S, Key::Down) - held(Key::W, Key::Up)};
        if (const double length = glm::length(movement); length > 0) {
            const auto velocity = movement * (kSpeed / length);
            player_ = collision_.MoveCapsule(player_, kPlayerRadius, 0, velocity * time.delta, velocity).position;
            facing_ = std::atan2(movement.y, movement.x);
        }
        focus_ = pxPoint::Lerp(focus_, player_, kFollow.WeightForStep(time.delta));
        world_.Step(time.delta, input);
    }

    void Render(const FrameTime& time, const Input&) override {
        const auto size = window_->GetFramebufferSize();
        if (size.width <= 0 || size.height <= 0) return;
        camera_.SetViewport(size);
        camera_.SetZoom(std::min(size.width / 1060.0, size.height / 700.0) * 1.05);
        camera_.SetTiltDegrees(overhead_ ? 0 : kTilt);
        camera_.SetCenter(pxPoint::Lerp(previousFocus_, focus_, time.alpha) + pxVec2(0.0, overhead_ ? 0.0 : -84.0));
        const auto player = pxPoint::Lerp(previousPlayer_, player_, time.alpha);
        const auto space = RoomView(camera_);
        const auto ground = camera_.MakeView();
        const auto visible = camera_.VisibleWorld();

        GatherLights(world_, time.alpha, &visible, lights_);
        if (headlamp_) {
            Light2D beam;
            beam.type = LightType2D::Spot;
            beam.color = {172, 222, 255};
            beam.intensity = 1.25;
            beam.range = 315;
            beam.coneAngle = 1.45;
            beam.coneSoftness = 0.5;
            beam.sourceRadius = 9;
            lights_.push_back(MakeLightInstance(beam, player, facing_));
        }
        mesh_.SetLights(lights_);
        BuildPlayerMesh(player);
        lighting_.BeginWorld(size, {13, 20, 32});
        mesh_.BeginDepth(size);
        mesh_.Draw(floor_, space, MeshPass::Floor);
        mesh_.Draw(floorDetails_, space, MeshPass::FloorDetails);
        mesh_.Draw(solids_, space, MeshPass::SolidFaces);
        mesh_.Draw(playerMesh_, space, MeshPass::SolidFaces);
        glDepthMask(GL_FALSE);
        DrawPool(dust_, time.alpha, LiftPlane(space, 4));
        const auto sparkPlane = LiftPlane(space, 10);
        DrawPool(sparks_, time.alpha, sparkPlane);

        lighting_.BeginReceivers();
        mesh_.Draw(solids_, space, MeshPass::SolidReceivers);
        mesh_.Draw(playerMesh_, space, MeshPass::SolidReceivers);
        if (sparks_.Get<ParticleLight2D>().emissive) {
            lighting_.BeginEmission();
            particles_.SetEmissionPass(true);
            DrawPool(sparks_, time.alpha, sparkPlane);
            particles_.SetEmissionPass(false);
        }
        mesh_.EndDepth();

        GatherParticleLights(world_, time.alpha, &visible, 96, lights_);
        GatherOccluders(world_, time.alpha, edges_);
        lighting_.Finish(ground, illumination_, lights_, edges_);
    }

    bool VerifySimulation() {
        Input input;
        constexpr double step = 1.0 / 60.0;
        const auto press = [&](Key key, bool down) { input.SetKey(static_cast<int>(key), down); };
        const auto advance = [&](unsigned count) {
            for (unsigned i = 0; i < count; ++i) {
                Update({step}, input);
                input.EndUpdate();
            }
        };
        press(Key::W, true);
        advance(1);
        const bool delayedFollow = player_.y < focus_.y && focus_.y < kStart.y;
        advance(89);
        press(Key::W, false);
        const bool passedDoor = player_.y < -115.0 && std::abs(player_.x - kStart.x) < 0.1;
        press(Key::D, true);
        advance(115);
        press(Key::D, false);
        const bool blockedByCrate = player_.x > 100 && player_.x < 154 && std::abs(player_.y + 125) < 1;
        const bool followed = delayedFollow && glm::length(focus_ - player_) < 1.0;
        SetParticleLights(true);
        std::vector<LightInstance> splats;
        GatherParticleLights(world_, 1, nullptr, 96, splats);
        const bool liveSparksLightTheFloor = !splats.empty() && sparks_.Get<ParticleLight2D>().emissive;
        press(Key::E, true);
        advance(1);
        splats.clear();
        GatherParticleLights(world_, 1, nullptr, 96, splats);
        const bool particlesContinueWithoutLight = !sparks_.Get<ParticleLight2D>().emissive && splats.empty() &&
            !sparks_.Get<ParticleSystem>().particles.empty() && !dust_.Get<ParticleSystem>().particles.empty();

        Camera2D overheadCamera;
        overheadCamera.SetViewport({640, 480});
        overheadCamera.SetCenter(player_);
        const auto overheadView = RoomView(overheadCamera);
        const auto project = [&](double offset, double height) {
            return overheadView.ViewProjection() * pxVec4(player_.x + offset, player_.y, height, 1.0);
        };
        const auto ground = project(64, 0);
        const auto raised = project(64, 64);
        const auto center = project(0, 64);
        const bool overheadPerspective = std::abs(center.x) < 1e-12 && std::abs(center.y) < 1e-12 &&
            ground.w > raised.w && raised.w > 0.0 && raised.x / raised.w > ground.x / ground.w;

        std::cout << "Door traversal: " << passedDoor << ", crate collision: " << blockedByCrate
                  << ", camera follow: " << followed << ", particle light: " << liveSparksLightTheFloor
                  << ", particles with lighting disabled: " << particlesContinueWithoutLight
                  << ", overhead perspective: " << overheadPerspective << '\n';
        return passedDoor && blockedByCrate && followed && liveSparksLightTheFloor &&
               particlesContinueWithoutLight && overheadPerspective;
    }

private:
    void AddSolid(pxPoint position, pxVec2 halfSize, double height, pxColorRgba color) {
        collision_.AddBox(position, halfSize);
        auto entity = world_.Create();
        entity.Add<Transform2D>().position = position;
        entity.Add<Collider2D>().halfSize = halfSize;
        entity.Add<Occluder2D>();
        Box(solids_, position, halfSize, 0, height, color);
    }

    void AddLamp(pxPoint position, pxColorRgba color, double intensity, double range) {
        auto lamp = world_.Create();
        lamp.Add<Transform2D>().position = position;
        auto& light = lamp.Add<Light2D>();
        light.color = color;
        light.intensity = intensity;
        light.range = range;
        light.sourceRadius = 14;
        Surface(floorDetails_, position, {9, 9}, 0.2, color);
    }

    void BuildRoom() {
        Surface(floor_, {0, 0}, {600, 418}, 0, {71, 86, 106});
        AddSolid({0, -416}, {610, 10}, 92, kWall);
        AddSolid({-610, 0}, {10, 416}, 92, kWall);
        AddSolid({610, 0}, {10, 416}, 92, kWall);
        AddSolid({0, 416}, {610, 10}, 38, kWall);
        AddSolid({-342, -49}, {266, 11}, 82, kWall);
        AddSolid({342, -49}, {266, 11}, 82, kWall);
        Box(solids_, {-76, -49}, {5, 14}, 0, 85, kTrim);
        Box(solids_, {76, -49}, {5, 14}, 0, 85, kTrim);
        Surface(floorDetails_, {0, -49}, {71, 4}, 0.2, {172, 199, 208});

        AddSolid({180, -125}, {35, 35}, 56, kCrate);
        Box(solids_, {180, -125}, {30, 5}, 56, 59, {198, 158, 98});
        AddSolid({-168, 24}, {44, 31}, 46, {80, 137, 150});
        Box(solids_, {-168, 24}, {30, 23}, 46, 54, {113, 196, 198});
        AddSolid({315, 152}, {47, 35}, 72, {115, 139, 153});
        Box(solids_, {315, 152}, {42, 30}, 72, 80, {193, 139, 69});
        AddSolid({-310, -174}, {39, 34}, 55, kCrate);
        AddSolid({-240, -200}, {30, 28}, 36, kCrate);
        AddSolid({275, -254}, {41, 30}, 52, {83, 127, 151});
        AddSolid({-386, 231}, {42, 37}, 58, {92, 135, 139});
        AddSolid({116, 315}, {38, 26}, 39, kCrate);

        AddLamp({-190, 185}, {90, 224, 238}, 2.0, 435);
        AddLamp({228, 123}, {255, 158, 74}, 1.85, 380);
        AddLamp({-110, -228}, {99, 168, 255}, 2.15, 390);
        AddLamp({286, -183}, {144, 229, 199}, 1.75, 360);
        LightingSettings2D settings;
        settings.ambient = {115, 121, 151};
        settings.ambientIntensity = 0.82;
        settings.toneMapping = LightToneMapping2D::Aces;
        settings.bloom = true;
        settings.bloomThreshold = 0.68;
        settings.bloomIntensity = 0.28;
        illumination_ = MakeLightingParameters(settings);
    }

    Entity AddPool(pxPoint position, pxColorRgba color, float size, double rate, float lifetime, bool sparks) {
        auto entity = world_.Create();
        entity.Add<Transform2D>().position = position;
        auto& pool = entity.Add<ParticleSystem>();
        pool.capacity = 256;
        pool.style.color = color;
        pool.style.size = size;
        pool.style.additive = sparks;
        pool.style.shape = sparks ? ParticleShape::Streak : ParticleShape::Disc;
        auto& light = entity.Add<ParticleLight2D>();
        light.lightRadius = 39;
        light.lightIntensity = 0.48;
        light.lightCap = 56;
        auto& source = entity.Add<ParticleSpawner>();
        source.system = entity.Id();
        source.rate = rate;
        source.lifetime = lifetime;
        source.shape = EmissionShape::Circle;
        source.radius = sparks ? 16 : 29;
        source.speedMin = sparks ? 21 : 8;
        source.speedMax = sparks ? 88 : 34;
        return entity;
    }

    void SetParticleLights(bool enabled) {
        auto& effect = sparks_.Get<ParticleLight2D>();
        effect.illuminates = enabled;
        effect.emissive = enabled;
    }

    void DrawPool(Entity entity, double alpha, const View& plane) {
        const auto& pool = entity.Get<ParticleSystem>();
        particles_.Draw(pool.particles, pool.style, alpha, plane);
    }

    void BuildPlayerMesh(pxPoint position) {
        playerMesh_.clear();
        Box(playerMesh_, position, {10, 8}, 0, 19, {37, 58, 75});
        Box(playerMesh_, position, {14, 10}, 18, 38, {215, 178, 92});
        Box(playerMesh_, position, {9, 9}, 37, 53, {173, 224, 237});
        const pxVec2 direction(std::cos(facing_), std::sin(facing_));
        Box(playerMesh_, position + direction * 7.0, {5, 5}, 45, 51, {19, 63, 92});
    }

    Window* window_ = nullptr;
    World world_;
    CollisionWorld2D collision_;
    Entity sparks_, dust_;
    Camera2D camera_;
    RoomMeshRenderer mesh_;
    LightRenderer lighting_;
    ParticleRenderer particles_;
    LightingParameters illumination_;
    Mesh floor_, floorDetails_, solids_, playerMesh_;
    std::vector<LightInstance> lights_;
    std::vector<OccluderEdge> edges_;
    pxPoint player_ = kStart;
    pxPoint previousPlayer_ = kStart;
    pxPoint focus_ = kStart;
    pxPoint previousFocus_ = kStart;
    double facing_ = -std::numbers::pi / 2;
    bool headlamp_ = true;
    bool overhead_;
};

bool ParseSwitch(std::string_view value, bool& flag) {
    if (value != "on" && value != "off") return false;
    flag = value == "on";
    return true;
}

} // namespace
} // namespace projection_room

int main(int argc, char** argv) {
    using namespace projection_room;
    pixie::RunConfig config;
    config.title = "Projection Room | WASD move | P camera | E sparks | L headlamp | R reset";
    bool particleLights = true;
    bool overhead = true;
    bool selfTest = false;
    const std::array options{
        pixie::RunOption{"--particle-lights", "on|off", "initial glow and light from sparks",
            [&](std::string_view value) { return ParseSwitch(value, particleLights); }},
        pixie::RunOption{"--overhead", "on|off", "start directly overhead or at an angle",
            [&](std::string_view value) { return ParseSwitch(value, overhead); }},
        pixie::RunOption{"--self-test", "on|off", "verify the room simulation without a window",
            [&](std::string_view value) { return ParseSwitch(value, selfTest); }},
#ifdef PIXIE_DEVELOPMENT
        pixie::RunOption{"--hidden", "on|off", "create a hidden window for capture",
            [&](std::string_view value) { return ParseSwitch(value, config.hidden); }},
#endif
    };
    if (!pixie::ParseRunOptions(argc, argv, "projection-room", config, options)) return 2;
    Room room(particleLights, overhead);
    if (selfTest) return room.VerifySimulation() ? 0 : 1;
    return pixie::Run(room, config);
}
