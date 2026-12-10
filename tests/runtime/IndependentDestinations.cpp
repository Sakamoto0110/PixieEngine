#include "Check.hpp"
#include "pixie_capi.h"
#include "pixie/platform/Window.hpp"
#include "pixie/render/gl/GlLoader.hpp"
#include "pixie/runtime/CameraBounds2D.hpp"
#include "pixie/runtime/CameraFollow2D.hpp"
#include "pixie/runtime/Checkpoint.hpp"
#include "pixie/runtime/GameplayCamera.hpp"
#include "pixie/runtime/InputTriggers.hpp"
#include "pixie/runtime/Name.hpp"
#include "pixie/runtime/ProjectApp.hpp"
#include "pixie/runtime/Scene.hpp"
#include "pixie/runtime/SceneMovement2D.hpp"
#include "pixie/runtime/Shape.hpp"
#include "pixie/runtime/Transform2D.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace pixie;

namespace {

constexpr FramebufferSize kSize{96, 96};
constexpr DestinationId kA = 0xa0;
constexpr DestinationId kB = 0xb0;
constexpr DestinationId kMissing = 0xc0;
constexpr DestinationId kCorrupt = 0xd0;
constexpr DestinationId kUnknown = 0xe0;
constexpr std::uint64_t kWorldActor = 0x100;
constexpr std::uint64_t kActorA = 0x101;
constexpr std::uint64_t kActorB = 0x102;

struct TemporaryProject {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("pixie-destinations-" + std::to_string(NewSceneId()));
    ~TemporaryProject() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

void CreatePayload(const std::filesystem::path& path, int format, std::uint64_t entityId, pxColorRgba color,
                   bool sensor = false) {
    constexpr std::string_view v2 = R"({"format":"pixie-scene","version":2,"sceneScopes":[],"entities":[]})";
    constexpr std::string_view v3 = R"({"format":"pixie-scene","version":3,"entities":[]})";
    ComponentTypes types;
    DescribeRuntimeComponents(types);
    World world;
    if (format > 1) CHECK(ReadScene(world, types, format == 2 ? v2 : v3).ok);
    auto actor = world.Create("coincident actor");
    actor.Add<SceneId>(SceneId{entityId});
    actor.Add<Transform2D>();
    actor.Add<Shape>(Shape{ShapeKind::Circle, pxVec2(18.0), color});
    actor.Add<Collider2D>();
    actor.Add<RigidBody2D>().type = BodyType2D::Dynamic;
    if (sensor) {
        auto pad = world.Create("only in A");
        pad.Add<Transform2D>();
        pad.Add<Collider2D>().sensor = true;
        AddToScene(pad);
    }
    CHECK(SaveSceneFile(world, types, path).ok);
}

Entity Actor(World& world) {
    const auto view = world.Registry().view<const Shape>();
    return view.empty() ? Entity{} : world.Wrap(*view.begin());
}

size_t CenterChannel(ProjectSession& session) {
    const auto texture = session.RenderToTarget(1);
    CHECK(texture != 0);
    if (!texture) return 3;
    const auto size = session.GetCamera().Viewport();
    std::array<std::uint8_t, 4> pixel{};
    glGetTextureSubImage(texture, 0, size.width / 2, size.height / 2, 0, 1, 1, 1,
                         GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixel.size()), pixel.data());
    return static_cast<std::size_t>(std::max_element(pixel.begin(), pixel.begin() + 3) - pixel.begin());
}

struct Progress {
    std::vector<DestinationId> triggerOwners;
    std::vector<DestinationId> requestsAfterPhysics;
    DestinationId next = kWorldDestination;
    bool requestOnNextStep = false;
    unsigned builds = 0;
    std::optional<Checkpoint> restoreOnNextStep;
    std::string handoff;
};

class RouteProject final : public Project {
public:
    explicit RouteProject(Progress& progress) : progress_(progress) {}
    std::string_view Name() const override { return "Independent route"; }

    void Build(World& world, Camera2D&) override {
        // This counter is test instrumentation. Game progress in the test is advanced in callbacks.
        ++progress_.builds;
        CHECK(RequestDestination(world, kA) == DestinationRequest::Unavailable);
        if (auto actor = Actor(world)) {
            if (const auto payload = CheckpointPayload(world)) {
                CHECK(!DestinationHandoff(world));
                if (*payload != "saved operator") throw std::runtime_error("invalid operator checkpoint");
                actor.Get<Transform2D>().position.x = 25;
            }
            actor.Add<InputTriggers>().bindings = {
                {TriggerDefinition{TriggerType::Key, true, static_cast<int>(Key::A), TriggerEdge::Press, 0,
                                   TriggerActionRef("travel")}, {}}
            };
        }
        world.Triggers().Subscribe("travel", [this](Entity source, const InputEvent&) {
            World& live = source.GetWorld();
            CHECK(live.IsStepping());
            progress_.triggerOwners.push_back(ActiveDestination(live));
            CHECK(RequestDestination(live, kA, 37) == DestinationRequest::Queued);
            CHECK(RequestDestination(live, kA) == DestinationRequest::Busy);
            CHECK(RequestDestination(live, kB) == DestinationRequest::Busy);
            CHECK(ActiveDestination(live) == kWorldDestination && source.IsAlive());
            CHECK(LatestDestinationTransition(live).status == DestinationTransitionStatus::Pending);
            CHECK(LatestDestinationTransition(live).arrival == 37);
            CHECK(SetDestinationHandoff(live, "before physics"));
            CHECK(!DestinationHandoff(live));
            source.Get<Transform2D>().position.x = 10;
        });
        world.AddSystem(SystemPhase::PostUpdate, "route after physics", [this](World& live, const FrameTime&, const Input&) {
            if (ActiveDestination(live) == kWorldDestination &&
                LatestDestinationTransition(live).status == DestinationTransitionStatus::Pending &&
                LatestDestinationTransition(live).arrival == 37) {
                if (progress_.requestsAfterPhysics.empty())
                    progress_.requestsAfterPhysics.push_back(ActiveDestination(live));
                CHECK(Actor(live).IsAlive());
                CHECK(SetDestinationHandoff(live, "after physics"));
            }
        });
        if (const auto payload = DestinationHandoff(world)) progress_.handoff = *payload;
    }

    void BeforeStep(World& world, Camera2D&, const Input&) override {
        if (progress_.restoreOnNextStep) {
            CHECK(RequestCheckpoint(world, std::move(*progress_.restoreOnNextStep)) == DestinationRequest::Queued);
            progress_.restoreOnNextStep.reset();
            CHECK(!SetDestinationHandoff(world, "must not replace checkpoint"));
            CHECK(!CheckpointPayload(world));
            return;
        }
        if (!progress_.requestOnNextStep) return;
        progress_.requestOnNextStep = false;
        const auto active = ActiveDestination(world);
        const auto result = RequestDestination(world, progress_.next);
        CHECK(result == (active == progress_.next ? DestinationRequest::AlreadyActive : DestinationRequest::Queued));
        CHECK(ActiveDestination(world) == active);
    }

private:
    Progress& progress_;
};

void CheckActive(ProjectSession& session, DestinationId destination, std::uint64_t entityId,
                 size_t count, size_t colorChannel) {
    CHECK(session.ActiveDestinationId() == destination);
    CHECK(session.GetWorld().EntityCount() == count);
    const auto entity = session.PickViewport({}, kSize, pxPoint(kSize.width / 2, kSize.height / 2));
    CHECK(entity.IsAlive());
    if (entity) CHECK(entity.Get<SceneId>().value == entityId);
    CHECK(CenterChannel(session) == colorChannel);
}

void CompleteDestinationRequest(ProjectSession& session) {
    session.StepOnce();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (session.DestinationOutcome().status == DestinationTransitionStatus::Pending
           && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        session.StepOnce();
    }
}

std::string Snapshot(PixieSession* session) {
    int32_t length = 0;
    CHECK(pixie_project_snapshot(session, nullptr, 0, &length) == PIXIE_OK && length > 0);
    std::string text(static_cast<std::size_t>(length) + 1, '\0');
    CHECK(pixie_project_snapshot(session, text.data(), length + 1, &length) == PIXIE_OK);
    text.resize(static_cast<std::size_t>(length));
    return text;
}

} // namespace

TEST(DestinationRequestsPublishOnlyAtTheBoundaryAndRestoreSavedState) {
    TemporaryProject temp;
    std::filesystem::create_directories(temp.path / "payloads");
    ProjectFile project;
    project.name = "Route";
    project.version = kProjectVersion;
    project.startScene = "payloads/world.scene";
    project.independentScenes = {{kA, "Duplicate", "payloads/a.scene"}, {kB, "Duplicate", "payloads/b.scene"},
        {kMissing, "Missing", "payloads/missing.scene"}, {kCorrupt, "Corrupt", "payloads/corrupt.scene"}};
    CHECK(WriteProjectFile(temp.path / "Route.pixie", project).empty());
    CreatePayload(temp.path / project.startScene, 1, kWorldActor, pxColorRgba(245, 25, 25));
    CreatePayload(temp.path / "payloads/a.scene", 2, kActorA, pxColorRgba(25, 245, 25), true);
    CreatePayload(temp.path / "payloads/b.scene", 3, kActorB, pxColorRgba(25, 25, 245));
    std::ofstream(temp.path / "payloads/corrupt.scene") << R"({"format":"pixie-scene","version":2,"entities":[]})";

    Window window;
    CHECK(window.Create(kSize.width, kSize.height, "Independent destinations", false));
    if (!window.Handle()) return;
    window.MakeCurrent();
    if (!LoadGl()) { CHECK(false); return; }

    Progress progress;
    const auto factory = [&progress] { return std::make_unique<RouteProject>(progress); };
    ProjectSession session(factory(), {}, factory);
    CHECK(session.OpenProject(temp.path));
    if (!session.Start(kSize)) { CHECK(false); session.Stop(); return; }
    CHECK(session.SelectDestination(kA));
    CheckActive(session, kA, kActorA, 2, 1);
    CHECK(session.Play());
    CheckActive(session, kWorldDestination, kWorldActor, 1, 0);
    auto revision = session.WorldRevision();
    CHECK(RequestDestination(session.GetWorld(), kB) == DestinationRequest::Unavailable);
    session.GetInput().SetKey(static_cast<int>(Key::A), true);
    CompleteDestinationRequest(session);
    CHECK(session.WorldRevision() == ++revision);
    CHECK(progress.triggerOwners == std::vector<DestinationId>{kWorldDestination});
    CHECK(progress.requestsAfterPhysics == std::vector<DestinationId>{kWorldDestination});
    CHECK(progress.handoff == "after physics" && !DestinationHandoff(session.GetWorld()));
    CHECK(!session.GetInput().IsDown(Key::A));
    CHECK(session.GetWorld().Elapsed() == 0 && session.GetWorld().Steps() == 0);
    CHECK(session.DestinationOutcome().status == DestinationTransitionStatus::Completed);
    CHECK(session.DestinationOutcome().arrival == 37);
    CheckActive(session, kA, kActorA, 2, 1);
    session.StepOnce();
    const auto collisions = ScenePhysicsEvents2D(session.GetWorld());
    CHECK(std::ranges::any_of(collisions, [](const ScenePhysicsEvent2D& event) {
        return event.event.pair == PhysicsPairKind2D::Sensor && event.event.kind == PhysicsEventKind2D::Begin;
    }));
    const auto* physics = SceneCollisionWorld2D(session.GetWorld());
    CHECK(physics && physics->Stats().bodies == 2);

    for (const auto refused : {kUnknown, kMissing, kCorrupt}) {
        auto& world = session.GetWorld();
        const auto time = world.Elapsed();
        const auto builds = progress.builds;
        progress.next = refused;
        progress.requestOnNextStep = true;
        CompleteDestinationRequest(session);
        const auto result = session.DestinationOutcome();
        CHECK(result.status == DestinationTransitionStatus::Refused && result.requested == refused && !result.diagnostic.empty());
        CHECK(session.WorldRevision() == revision && &session.GetWorld() == &world && world.Elapsed() > time);
        CHECK(progress.builds == builds && session.ActiveDestinationId() == kA);
    }
    progress.next = kA;
    progress.requestOnNextStep = true;
    session.StepOnce();
    CHECK(session.WorldRevision() == revision);
    CHECK(session.DestinationOutcome().requested == kCorrupt);

    progress.next = kB;
    progress.requestOnNextStep = true;
    CompleteDestinationRequest(session);
    CHECK(session.WorldRevision() == ++revision && session.GetWorld().Elapsed() == 0);
    CheckActive(session, kB, kActorB, 1, 2);
    CHECK(ScenePhysicsEvents2D(session.GetWorld()).empty());
    CHECK(progress.triggerOwners.size() == 1);
    progress.next = kWorldDestination;
    progress.requestOnNextStep = true;
    CompleteDestinationRequest(session);
    CHECK(session.WorldRevision() == ++revision && session.GetWorld().Elapsed() == 0);
    CHECK(Actor(session.GetWorld()).Get<Transform2D>().position == pxPoint(0, 0));
    CheckActive(session, kWorldDestination, kWorldActor, 1, 0);

    progress.restoreOnNextStep = Checkpoint{kWorldDestination, "saved operator"};
    CompleteDestinationRequest(session);
    CHECK(session.WorldRevision() == ++revision);
    CHECK(session.ActiveDestinationId() == kWorldDestination && session.GetWorld().Steps() == 0);
    CHECK(session.DestinationOutcome().status == DestinationTransitionStatus::Completed);
    CHECK(Actor(session.GetWorld()).Get<Transform2D>().position.x == 25);
    CHECK(!CheckpointPayload(session.GetWorld()) && !DestinationHandoff(session.GetWorld()));

    auto& savedWorld = session.GetWorld();
    progress.restoreOnNextStep = Checkpoint{kA, "invalid operator"};
    CompleteDestinationRequest(session);
    CHECK(session.DestinationOutcome().status == DestinationTransitionStatus::Refused);
    CHECK(session.DestinationOutcome().diagnostic.find("invalid operator checkpoint") != std::string_view::npos);
    CHECK(session.WorldRevision() == revision && &session.GetWorld() == &savedWorld);
    CHECK(Actor(session.GetWorld()).Get<Transform2D>().position.x == 25);

    CHECK(session.StopPlaying());
    CHECK(session.WorldRevision() == ++revision && session.DestinationOutcome().status == DestinationTransitionStatus::None);
    CheckActive(session, kA, kActorA, 2, 1);
    session.Stop();
}

TEST(PlayerUsesTheActiveWorldGameplayCameraForDrawingAndPicking) {
    TemporaryProject temp;
    std::filesystem::create_directories(temp.path / "payloads");
    ProjectFile project;
    project.name = "Gameplay camera";
    project.version = kProjectVersion;
    project.startScene = "payloads/world.scene";
    project.independentScenes = {{kA, "Scene A", "payloads/a.scene"}};
    CHECK(WriteProjectFile(temp.path / "Camera.pixie", project).empty());

    ComponentTypes types;
    DescribeRuntimeComponents(types);
    const auto save = [&](const std::filesystem::path& path, std::uint64_t id, pxPoint position, pxColorRgba color) {
        World world;
        CHECK(ReadScene(world, types, R"({"format":"pixie-scene","version":2,"sceneScopes":[],"entities":[]})").ok);
        auto actor = world.Create("Camera marker");
        actor.Add<SceneId>(SceneId{id});
        actor.Add<Transform2D>().position = position;
        actor.Add<CameraComponent2D>().zoom = 2;
        actor.Add<Shape>(Shape{ShapeKind::Circle, pxVec2(18.0), color});
        WorldPresentation2D presentation;
        presentation.camera = id;
        CHECK(world.SetPresentation(presentation));
        CHECK(SaveSceneFile(world, types, path).ok);
    };
    save(temp.path / project.startScene, kWorldActor, {120, 90}, pxColorRgba(245, 25, 25));
    save(temp.path / "payloads/a.scene", kActorA, {-180, 40}, pxColorRgba(25, 245, 25));

    Window window;
    CHECK(window.Create(kSize.width, kSize.height, "Gameplay camera", false));
    if (!window.Handle()) return;
    window.MakeCurrent();
    if (!LoadGl()) { CHECK(false); return; }

    Progress progress;
    const auto factory = [&progress] { return std::make_unique<RouteProject>(progress); };
    ProjectApp app(factory(), {}, factory);
    auto& session = app.Session();
    CHECK(session.OpenProject(temp.path));
    if (!app.Start(window)) { CHECK(false); app.Stop(); return; }
    const auto checkViewport = [&](std::uint64_t id, pxPoint center, std::size_t colorChannel) {
        const auto choice = session.ViewportCameraSelection();
        CHECK(choice.kind == CameraSelectionKind2D::Gameplay);
        const auto view = session.ResolvedCamera();
        CHECK(view.kind == CameraResolutionKind2D::WorldDefault && view.camera.Center() == center);
        const auto picked = session.PickViewport(choice, kSize, {kSize.width / 2, kSize.height / 2});
        CHECK(picked.IsAlive());
        if (picked) CHECK(picked.Get<SceneId>().value == id);
        CHECK(CenterChannel(session) == colorChannel);
    };
    checkViewport(kWorldActor, {120, 90}, 0);
    auto& world = session.GetWorld();
    auto camera = Actor(world);
    auto target = world.Create("Camera follow target");
    target.Add<Transform2D>().position = {120, 90};
    auto marker = world.Create("Smoothed center marker");
    marker.Add<Transform2D>().position = {170, 90};
    marker.Add<Shape>(Shape{ShapeKind::Circle, pxVec2(12.0), pxColorRgba(25, 25, 245)});
    CHECK(SetCameraFollow2D(camera, target, {{0, 0}, {0.25}}));
    target.Get<Transform2D>().position = {220, 90};
    session.Update(0.25, {});
    const auto center = session.ResolvedCamera().camera.Center();
    CHECK(std::abs(center.x - 170) < 1e-10 && center.y == 90);
    CHECK(session.PickViewport(session.ViewportCameraSelection(), kSize, {kSize.width / 2, kSize.height / 2}) == marker);
    CHECK(CenterChannel(session) == 2);
    camera.Add<CameraBounds2D>(CameraBounds2D{{0, -100}, {164, 200}});
    session.Resize(kSize);
    marker.Get<Transform2D>().position = {140, 90};
    CHECK(session.ResolvedCamera().camera.Center() == pxPoint(140, 90));
    CHECK(session.PickViewport(session.ViewportCameraSelection(), kSize, {kSize.width / 2, kSize.height / 2}) == marker);
    CHECK(CenterChannel(session) == 2);
    camera.Add<CameraTilt2D>().degrees = 50;
    const auto tilted = session.ResolvedCamera().camera;
    CHECK(tilted.TiltDegrees() == 50);
    const pxPoint sample(70.5, 70.5);
    marker.Get<Transform2D>().position = tilted.ScreenToWorld(sample);
    CHECK(session.PickViewport(session.ViewportCameraSelection(), kSize, sample) == marker);
    const auto texture = session.RenderToTarget(1);
    std::array<std::uint8_t, 4> pixel{};
    glGetTextureSubImage(texture, 0, 70, kSize.height - 71, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                         static_cast<GLsizei>(pixel.size()), pixel.data());
    CHECK(pixel[2] > pixel[0] && pixel[2] > pixel[1]);
    CHECK(SetGameplayCamera(session.GetWorld(), {GameplayCameraKind::Free, 0, {}}));
    CHECK(session.ResolvedCamera().kind == CameraResolutionKind2D::Free);
    progress.next = kA;
    progress.requestOnNextStep = true;
    CompleteDestinationRequest(session);
    CHECK(session.DestinationOutcome().status == DestinationTransitionStatus::Completed);
    checkViewport(kActorA, {-180, 40}, 1);
    app.Stop();
}

TEST(CApiPersistsCatalogAndRetainsDirtyEditOwnershipAcrossPlay) {
    TemporaryProject temp;
    const auto folder = temp.path.string();
    CHECK(pixie_project_create(folder.c_str()) == PIXIE_OK);

    Window window;
    CHECK(window.Create(kSize.width, kSize.height, "Destination C API", false));
    if (!window.Handle()) return;
    window.MakeCurrent();
    PixieSession* raw = nullptr;
    CHECK(pixie_session_open_project(kSize.width, kSize.height, folder.c_str(), &raw) == PIXIE_OK);
    if (!raw) return;
    std::unique_ptr<PixieSession, decltype(&pixie_session_destroy)> session(raw, pixie_session_destroy);
    int32_t cameraKind = -1;
    std::uint64_t cameraEntity = 1, cameraScene = 1;
    CHECK(pixie_viewport_camera_set(raw, 3, 1, 0) == PIXIE_ERROR_ARGUMENT);
    CHECK(pixie_viewport_camera_set(raw, 3, 0, 1) == PIXIE_ERROR_ARGUMENT);
    CHECK(pixie_viewport_camera_set(raw, 3, 0, 0) == PIXIE_OK);
    CHECK(pixie_viewport_camera_get(raw, &cameraKind, &cameraEntity, &cameraScene) == PIXIE_OK &&
          cameraKind == 3 && cameraEntity == 0 && cameraScene == 0);
    int32_t count = 0, length = 0, status = -1, format = 0;
    std::uint64_t id = 9, a = 0, b = 0;
    CHECK(pixie_project_destination_count(raw, &count) == PIXIE_OK && count == 1);
    CHECK(pixie_project_destination_at(raw, 0, &id, nullptr, 0, &length) == PIXIE_OK && id == 0 && length == 5);
    CHECK(pixie_project_destination_at(raw, 1, &id, nullptr, 0, &length) == PIXIE_ERROR_NOT_FOUND);
    std::array<char, 32> name{};
    CHECK(pixie_project_destination_at(raw, 0, &id, name.data(), 5, &length) == PIXIE_ERROR_BUFFER);
    CHECK(pixie_project_destination_at(raw, 0, &id, name.data(), 6, &length) == PIXIE_OK && std::string_view(name.data()) == "World");
    CHECK(pixie_project_destination_create(raw, " ", &a) == PIXIE_ERROR_ARGUMENT);
    CHECK(pixie_project_destination_create(raw, "duplicate", &a) == PIXIE_OK && a != 0);
    CHECK(pixie_project_destination_create(raw, "duplicate", &b) == PIXIE_OK && b != 0 && a != b);
    CHECK(pixie_project_destination_active(raw, &id) == PIXIE_OK && id == 0);
    CHECK(pixie_project_destination_rename(raw, a, "renamed") == PIXIE_OK);
    CHECK(pixie_project_destination_at(raw, 1, &id, name.data(), static_cast<int32_t>(name.size()), &length) == PIXIE_OK);
    CHECK(id == a && length == 7 && std::string_view(name.data()) == "renamed");
    CHECK(pixie_project_scene_version(raw, &format) == PIXIE_OK && format == 1);
    CHECK(pixie_project_destination_select(raw, a) == PIXIE_OK);
    CHECK(pixie_project_scene_version(raw, &format) == PIXIE_OK && format == 2);
    CHECK(pixie_entities(raw, nullptr, 0, &count) == PIXIE_OK && count == 0);
    std::uint32_t created = 0;
    CHECK(pixie_entity_create(raw, "unsaved in A", &created) == PIXIE_OK);
    const std::string prePlay = Snapshot(raw);
    CHECK(prePlay.find("unsaved in A") != std::string::npos);
    PixieSceneEditToken edit{}, unchanged{}, played{}, restored{};
    CHECK(pixie_project_revision(raw, &edit) == PIXIE_OK);
    CHECK(pixie_project_destination_select(raw, a) == PIXIE_OK);
    CHECK(pixie_project_destination_select(raw, b) == PIXIE_ERROR_ARGUMENT);
    CHECK(pixie_project_revision(raw, &unchanged) == PIXIE_OK && unchanged.world_revision == edit.world_revision);
    CHECK(pixie_session_play(raw) == PIXIE_OK);
    CHECK(pixie_project_destination_active(raw, &id) == PIXIE_OK && id == 0);
    CHECK(pixie_viewport_camera_get(raw, &cameraKind, &cameraEntity, &cameraScene) == PIXIE_OK && cameraKind == 3);
    CHECK(pixie_project_revision(raw, &played) == PIXIE_OK && played.world_revision > edit.world_revision);
    CHECK(pixie_entities(raw, nullptr, 0, &count) == PIXIE_OK && count == 1);
    CHECK(pixie_project_destination_select(raw, a) == PIXIE_ERROR_ARGUMENT);
    CHECK(pixie_project_save(raw) == PIXIE_ERROR_IO);
    CHECK(pixie_project_destination_transition(raw, &status, &id, nullptr, 0, &length) == PIXIE_OK &&
          status == PIXIE_DESTINATION_TRANSITION_NONE && id == 0 && length == 0);
    CHECK(pixie_session_stop(raw) == PIXIE_OK);
    CHECK(pixie_project_destination_active(raw, &id) == PIXIE_OK && id == a);
    CHECK(pixie_project_revision(raw, &restored) == PIXIE_OK && restored.world_revision > played.world_revision);
    CHECK(pixie_project_unsaved(raw) == 1 && Snapshot(raw) == prePlay);
    CHECK(pixie_project_save(raw) == PIXIE_OK);
    CHECK(pixie_project_destination_select(raw, b) == PIXIE_OK);
    CHECK(pixie_entities(raw, nullptr, 0, &count) == PIXIE_OK && count == 0);
    CHECK(pixie_project_destination_select(raw, a) == PIXIE_OK);
    CHECK(Snapshot(raw) == prePlay);
    std::thread other([raw] {
        int32_t foreignCount = 0;
        CHECK(pixie_project_destination_count(raw, &foreignCount) == PIXIE_ERROR_ARGUMENT);
    });
    other.join();
    session.reset();

    CHECK(pixie_session_open_project(kSize.width, kSize.height, folder.c_str(), &raw) == PIXIE_OK);
    if (!raw) return;
    session.reset(raw);
    CHECK(pixie_project_destination_count(raw, &count) == PIXIE_OK && count == 3);
    CHECK(pixie_project_destination_at(raw, 1, &id, name.data(), static_cast<int32_t>(name.size()), &length) == PIXIE_OK);
    CHECK(id == a && std::string_view(name.data()) == "renamed");
    CHECK(pixie_project_destination_select(raw, a) == PIXIE_OK && Snapshot(raw) == prePlay);
    CHECK(pixie_project_destination_select(raw, 999) == PIXIE_ERROR_NOT_FOUND);
    const auto opened = OpenProjectFolder(temp.path);
    CHECK(opened.ok && opened.file.version == kProjectVersion);
    const auto* scene = opened.file.FindDestination(b);
    CHECK(scene != nullptr);
    if (!scene) return;
    std::ofstream(temp.path / scene->path) << "invalid";
    CHECK(pixie_project_revision(raw, &edit) == PIXIE_OK);
    CHECK(pixie_project_destination_select(raw, b) == PIXIE_ERROR_IO);
    CHECK(pixie_project_revision(raw, &unchanged) == PIXIE_OK && unchanged.world_revision == edit.world_revision);
    CHECK(pixie_project_destination_active(raw, &id) == PIXIE_OK && id == a && Snapshot(raw) == prePlay);
}

TEST(CatalogRejectsAmbiguousIdsAndPathsBeforeOpeningAnyPayload) {
    TemporaryProject temp;
    std::filesystem::create_directories(temp.path);
    const auto catalog = temp.path / "Route.pixie";
    const auto inspect = [&](std::string_view entries) {
        std::ofstream(catalog) << R"({"format":"pixie-project","version":2,"startScene":"world.scene","kept":{"a":1},"independentScenes":)"
                               << entries << "}";
        return OpenProjectFolder(temp.path);
    };
    CHECK(!inspect(R"([{"id":"0000000000000000","name":"A","path":"a.scene"}])").ok);
    CHECK(!inspect(R"([{"id":"000000000000000A","name":"A","path":"a.scene"}])").ok);
    CHECK(!inspect(R"([{"id":"0000000000000001","name":"A","path":"../a.scene"}])").ok);
    CHECK(!inspect(R"([{"id":"0000000000000001","name":"A","path":"World.scene"}])").ok);
    CHECK(!inspect(R"([{"id":"0000000000000001","name":"A","path":"a.scene"},{"id":"0000000000000001","name":"A","path":"b.scene"}])").ok);
    const auto valid = inspect(R"([{"id":"0000000000000001","name":"A","path":"a.scene"},{"id":"0000000000000002","name":"A","path":"b.scene"}])");
    CHECK(valid.ok && valid.file.independentScenes.size() == 2);
    CHECK(valid.file.extras == R"({"kept":{"a":1}})");
}

