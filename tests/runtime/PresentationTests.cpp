#include "Check.hpp"
#include "pixie/runtime/CameraBounds2D.hpp"
#include "pixie/runtime/CameraFollow2D.hpp"
#include "pixie/runtime/GameplayCamera.hpp"
#include "pixie/runtime/Presentation2D.hpp"
#include "pixie/runtime/LightingEnvironment2D.hpp"
#include "pixie/runtime/ViewportCamera2D.hpp"
#include "pixie/runtime/Scene.hpp"
#include "pixie/runtime/Transform2D.hpp"
#include <nlohmann/json.hpp>
#include <cmath>
#include <limits>

using namespace pixie;

TEST(SceneEnvironmentOverrideDoesNotInstallOrEnableLighting) {
    World world;
    CHECK(world.CreateScope(ScopeId{7}, "room"));
    SceneEnvironment2D local; local.overrideWorld = true; local.value.ambientIntensity = 0.2;
    CHECK(world.SetScopeEnvironment(ScopeId{7}, local));
    auto resolved = ResolveViewportEnvironment2D(world, {EnvironmentSelectionKind2D::Scene, ScopeId{7}});
    CHECK(resolved.kind == EnvironmentResolutionKind2D::SceneOverride);
    CHECK(resolved.lighting.state == LightingState2D::Absent && !resolved.lighting.environment);
    CHECK(world.EntityCount() == 0 && !world.Presentation());
    WorldPresentation2D root; root.lighting = LightingState2D::Disabled;
    CHECK(world.SetPresentation(root));
    resolved = ResolveViewportEnvironment2D(world, {EnvironmentSelectionKind2D::Scene, ScopeId{7}});
    CHECK(resolved.lighting.state == LightingState2D::Disabled);
    CHECK(resolved.lighting.environment && resolved.lighting.environment->ambientIntensity == 0.2);
    root.lighting = LightingState2D::Configured; root.view.exposure = 2; root.renderer.maxParticleLights = 31;
    CHECK(world.SetPresentation(root));
    auto lighting = ResolveLightingSettings2D(world, 7);
    CHECK(lighting.enabled && lighting.ambientIntensity == 0.2 && lighting.exposure == 2 && lighting.maxParticleLights == 31);
    local.overrideWorld = false; CHECK(world.SetScopeEnvironment(ScopeId{7}, local));
    CHECK(ResolveLightingSettings2D(world, 7).ambientIntensity == root.environment.ambientIntensity);
    CHECK(world.Scopes()[0].environment->value.ambientIntensity == 0.2);
}

TEST(CanonicalPresentationRoundTripPreservesInactiveAndUnknownData) {
    ComponentTypes types; DescribeRuntimeComponents(types); World world;
    const std::string input = R"({"format":"pixie-scene","version":2,"seed":19,
      "presentation":{"schemaVersion":1,"lightingState":"disabled","futureRoot":17,
        "environment":{"ambientIntensity":0.3,"futureEnvironment":{"keep":true}},
        "view":{"exposure":2,"bloom":true,"futureView":13},
        "renderer":{"quality":"high","maxParticleLights":37,"futureRenderer":29},
        "legacyEffects":{"normalHeight":61,"futureLegacy":41},"camera":"11"},
      "sceneScopes":[{"id":"7","name":"room","futureScope":23,"camera":"11",
        "environment":{"mode":"inherit","futureOverride":31,"value":{"ambientIntensity":0.1,"futureValue":43}}}],
      "entities":[{"id":"11","components":{"Transform2D":{"position":[20,30]},"Camera2D":{"zoom":2}}}]})";
    CHECK(ReadScene(world, types, input).ok);
    auto encoded = nlohmann::json::parse(WriteScene(world, types));
    CHECK(encoded["presentation"]["futureRoot"] == 17);
    CHECK(encoded["presentation"]["environment"]["futureEnvironment"]["keep"] == true);
    CHECK(encoded["presentation"]["view"]["futureView"] == 13);
    CHECK(encoded["presentation"]["renderer"]["futureRenderer"] == 29);
    CHECK(encoded["presentation"]["legacyEffects"]["futureLegacy"] == 41);
    CHECK(encoded["sceneScopes"][0]["environment"]["value"]["futureValue"] == 43);
    CHECK(encoded["sceneScopes"][0]["environment"]["value"]["ambientIntensity"] == 0.1);
    CHECK(encoded["sceneScopes"][0]["environment"]["mode"] == "inherit");
    World reopened; CHECK(ReadScene(reopened, types, encoded.dump()).ok);
    CHECK(reopened.Presentation() == world.Presentation());
    CHECK(reopened.Scopes()[0].environment == world.Scopes()[0].environment);
    CHECK(reopened.Scopes()[0].camera == 0x11);
}

TEST(MixedAndInvalidPresentationRejectBeforeMutation) {
    ComponentTypes types; DescribeRuntimeComponents(types);
    for (const auto* presentation : {
        R"({"schemaVersion":1,"lightingState":"configured","view":{"exposure":-1}})",
        R"({"schemaVersion":1,"lightingState":"unknown"})",
        R"({"schemaVersion":1,"renderer":{"maxParticleLights":1.5}})",
        R"({"schemaVersion":1,"environment":{"ambient":[4294967296,0,0]}})",
        R"({"schemaVersion":1,"environment":{"fogColor":[-4294967296,0,0]}})",
        R"({"schemaVersion":1.0})",
        R"({"schemaVersion":1,"camera":"0"})"}) {
        World world(91);
        const auto input = std::string(R"({"format":"pixie-scene","version":2,"seed":17,"sceneScopes":[],"entities":[],"presentation":)") + presentation + "}";
        CHECK(!ReadScene(world, types, input).ok);
        CHECK(world.EntityCount() == 0 && world.GetRandom().Seed() == 91 && !world.Presentation());
    }
    World mixed(91);
    CHECK(!ReadScene(mixed, types, R"({"format":"pixie-scene","version":2,"seed":17,"sceneScopes":[],
       "presentation":{"schemaVersion":1},"entities":[{"id":"1","components":{"LightingSettings2D":{}}}]})").ok);
    CHECK(mixed.EntityCount() == 0 && mixed.GetRandom().Seed() == 91);
}

TEST(StableAuthoredCameraFallbackAndUndoIntent) {
    World world; Camera2D free; free.SetViewport({640, 480}); free.SetCenter({1, 2});
    auto global = world.Create(); global.Add<SceneId>(SceneId{11}); global.Add<Transform2D>().position = {20, 30};
    global.Add<CameraComponent2D>().zoom = 2;
    auto local = world.Create(); local.Add<SceneId>(SceneId{12}); local.Add<Transform2D>().position = {40, 50};
    local.Add<CameraComponent2D>().zoom = 3;
    WorldPresentation2D settings; settings.camera = 11; CHECK(world.SetPresentation(settings));
    CHECK(world.CreateScope(ScopeId{7}, "room")); CHECK(world.SetScopeCamera(ScopeId{7}, 12));
    const CameraSelection2D selection{CameraSelectionKind2D::Entity, 99, ScopeId{7}};
    auto resolved = ResolveViewportCamera2D(world, free, selection);
    CHECK(resolved.kind == CameraResolutionKind2D::SceneDefault && resolved.camera.Center() == pxPoint(40, 50));
    CHECK(!resolved.diagnostic.empty());
    local.Get<CameraComponent2D>().enabled = false;
    resolved = ResolveViewportCamera2D(world, free, selection);
    CHECK(resolved.kind == CameraResolutionKind2D::WorldDefault && resolved.camera.Zoom() == 2);
    world.Destroy(global);
    resolved = ResolveViewportCamera2D(world, free, selection);
    CHECK(resolved.kind == CameraResolutionKind2D::Free && resolved.camera.Center() == free.Center());
    global = world.Create(); global.Add<SceneId>(SceneId{11}); global.Add<Transform2D>().position = {60, 70}; global.Add<CameraComponent2D>().zoom = 4;
    resolved = ResolveViewportCamera2D(world, free, selection);
    CHECK(resolved.kind == CameraResolutionKind2D::WorldDefault && resolved.camera.Center() == pxPoint(60, 70));
    CHECK(selection.entity == 99 && selection.scene.value == 7);
    CHECK(ResolveViewportCamera2D(world, free, {}).camera.Center() == free.Center());
}

TEST(GameplayCameraSelectionIsWorldLocalAndKeepsViewportOverridesIndependent) {
    World world;
    Camera2D free;
    free.SetViewport({640, 480});
    free.SetCenter({1, 2});
    auto global = world.Create();
    global.Add<SceneId>(SceneId{11});
    global.Add<Transform2D>().position = {20, 30};
    global.Add<CameraComponent2D>().zoom = 2;
    auto local = world.Create();
    local.Add<SceneId>(SceneId{12});
    local.Add<Transform2D>().position = {40, 50};
    local.Add<CameraComponent2D>().zoom = 3;
    WorldPresentation2D settings;
    settings.camera = 11;
    CHECK(world.SetPresentation(settings));
    CHECK(world.CreateScope(ScopeId{7}, "room"));
    CHECK(world.SetScopeCamera(ScopeId{7}, 12));

    const CameraSelection2D gameplay{CameraSelectionKind2D::Gameplay, 0, {}};
    const auto resolve = [&] { return ResolveViewportCamera2D(world, free, gameplay); };
    CHECK(resolve().kind == CameraResolutionKind2D::WorldDefault);
    CHECK(SetGameplayCamera(world, {GameplayCameraKind::Defaults, 0, ScopeId{7}}));
    CHECK(resolve().kind == CameraResolutionKind2D::SceneDefault);
    CHECK(SetGameplayCamera(world, {GameplayCameraKind::Entity, 11, ScopeId{7}}));
    CHECK(resolve().kind == CameraResolutionKind2D::Entity && resolve().entity == 11);
    global.Get<Transform2D>().position = {60, 70};
    CHECK(resolve().camera.WorldToScreen({60, 70}) == pxPoint(320, 240));
    CHECK(!SetGameplayCamera(world, {GameplayCameraKind::Entity, 0, {}}));
    CHECK(resolve().entity == 11);
    CHECK(ResolveViewportCamera2D(world, free, {}).camera.Center() == free.Center());
    world.Destroy(global);
    const auto fallback = resolve();
    CHECK(fallback.kind == CameraResolutionKind2D::SceneDefault && !fallback.diagnostic.empty());
    CHECK(GetGameplayCamera(world).entity == 11);
    CHECK(SetGameplayCamera(world, {GameplayCameraKind::Free, 0, {}}));
    CHECK(resolve().camera.Center() == free.Center() && resolve().diagnostic.empty());

    World next;
    CHECK(GetGameplayCamera(next).kind == GameplayCameraKind::Defaults);
}

TEST(CameraFollowUsesElapsedSecondsWithoutChangingTheAuthoredCamera) {
    const auto run = [](int steps) {
        World world;
        Camera2D free;
        auto camera = world.Create("Camera");
        camera.Add<SceneId>(SceneId{11});
        camera.Add<Transform2D>().position = {500, 600};
        camera.Add<CameraComponent2D>().zoom = 2;
        auto player = world.Create();
        player.Add<Transform2D>().position = {8, 12};
        const CameraSelection2D choice{CameraSelectionKind2D::Entity, 11, {}};
        ComponentTypes types;
        DescribeRuntimeComponents(types);
        const auto authored = WriteScene(world, types);

        CHECK(SetCameraFollow2D(camera, player, {{2, -2}, {0.25}}));
        CHECK(ResolveViewportCamera2D(world, free, choice).camera.Center() == pxPoint(10, 10));
        player.Get<Transform2D>().position = {88, -28};
        for (int step = 0; step < steps; ++step) world.Step(0.25 / steps, {});

        CHECK(camera.Get<Transform2D>().position == pxPoint(500, 600));
        CHECK(WriteScene(world, types) == authored);
        const auto resolved = ResolveViewportCamera2D(world, free, choice);
        CHECK(resolved.kind == CameraResolutionKind2D::Entity && resolved.camera.Zoom() == 2);
        return resolved.camera.Center();
    };

    const auto single = run(1);
    const auto multiple = run(16);
    CHECK(std::abs(single.x - 50) < 1e-10 && std::abs(single.y + 10) < 1e-10);
    CHECK(std::abs(single.x - multiple.x) < 1e-10 && std::abs(single.y - multiple.y) < 1e-10);
}

TEST(CameraFollowSamplesCompletedMovementAndRetainsTheCenterWhenTheTargetIsLost) {
    World world;
    Camera2D free;
    auto camera = world.Create();
    camera.Add<SceneId>(SceneId{11});
    camera.Add<Transform2D>().position = {3, 6};
    camera.Add<CameraComponent2D>();
    auto target = world.Create();
    target.Add<Transform2D>().position = {10, 20};
    const auto center = [&] {
        return ResolveViewportCamera2D(world, free, {CameraSelectionKind2D::Entity, 11, {}}).camera.Center();
    };
    CHECK(SetCameraFollow2D(camera, target, {{0, 0}, {0.25}}));
    CHECK(!SetCameraFollow2D(camera, camera));
    CHECK(!SetCameraFollow2D(camera, target, {{0, 0}, {-1}}));
    CHECK(!SetCameraFollow2D(camera, target, {{std::numeric_limits<double>::infinity(), 0}, {0}}));
    World foreign;
    auto other = foreign.Create();
    other.Add<Transform2D>();
    CHECK(!SetCameraFollow2D(camera, other));
    CHECK(center() == pxPoint(10, 20));

    world.AddSystem(SystemPhase::PostUpdate, "move follow target", [target](World& current, const FrameTime&, const Input&) {
        if (current.Steps() != 0) return;
        current.Defer([target](World&) { target.Get<Transform2D>().position = {110, 20}; });
    });
    world.Step(0.25, {});
    const auto halfway = center();
    CHECK(std::abs(halfway.x - 60) < 1e-10 && halfway.y == 20);
    world.Destroy(target);
    auto replacement = world.Create();
    replacement.Add<Transform2D>().position = {30, 20};
    world.Step(0.25, {});
    CHECK(center() == halfway);
    CHECK(SetCameraFollow2D(camera, replacement));
    CHECK(center() == halfway);
    CHECK(SetCameraFollow2D(camera, replacement, {{4, -2}, {0}}));
    CHECK(center() == pxPoint(34, 18));
    replacement.Get<Transform2D>().position = {90, 70};
    world.Step(0.25, {});
    CHECK(center() == pxPoint(94, 68));
    CHECK(ClearCameraFollow2D(camera));
    CHECK(!ClearCameraFollow2D(camera));
    CHECK(center() == pxPoint(3, 6));
}

TEST(AuthoredCameraBoundsRoundTripAndResolveSeparatelyForEachViewport) {
    ComponentTypes types;
    DescribeRuntimeComponents(types);
    World authored;
    CHECK(ReadScene(authored, types, R"({"format":"pixie-scene","version":2,"sceneScopes":[],
      "entities":[{"id":"b","components":{"Transform2D":{"position":[150,80]},"Camera2D":{"zoom":2},
        "CameraBounds2D":{"minimum":[10,20],"maximum":[150,100]}}}]})").ok);
    World world;
    CHECK(ReadScene(world, types, WriteScene(authored, types)).ok);
    const auto cameras = world.Registry().view<const CameraBounds2D>();
    CHECK(cameras.begin() != cameras.end());
    if (cameras.begin() == cameras.end()) return;
    const auto id = *cameras.begin();
    CHECK(cameras.get<const CameraBounds2D>(id).maximum == pxPoint(150, 100));
    const CameraSelection2D selected{CameraSelectionKind2D::Entity, 11, {}};
    Camera2D free;
    free.SetViewport({80, 80});
    free.SetCenter({170, 110});
    CHECK(ResolveViewportCamera2D(world, free, selected).camera.Center() == pxPoint(130, 80));
    free.SetViewport({400, 120});
    CHECK(ResolveViewportCamera2D(world, free, selected).camera.Center() == pxPoint(80, 70));
    CHECK(ResolveViewportCamera2D(world, free, {}).camera.Center() == free.Center());
    world.Registry().get<CameraBounds2D>(id).maximum = {0, 0};
    CHECK(ResolveViewportCamera2D(world, free, selected).camera.Center() == pxPoint(150, 80));
}

TEST(AuthoredCameraTiltRoundTripsAndLeavesOtherCamerasOrthographic) {
    ComponentTypes types;
    DescribeRuntimeComponents(types);
    World authored;
    CHECK(ReadScene(authored, types, R"({"format":"pixie-scene","version":2,"sceneScopes":[],"entities":[
      {"id":"1","components":{"Transform2D":{},"Camera2D":{},"CameraTilt2D":{"degrees":50}}},
      {"id":"2","components":{"Transform2D":{},"Camera2D":{}}}]})").ok);
    World world;
    CHECK(ReadScene(world, types, WriteScene(authored, types)).ok);
    Camera2D free;
    free.SetViewport({640, 480});
    CHECK(free.SetTiltDegrees(10));
    const auto resolve = [&](std::uint64_t id) {
        return ResolveViewportCamera2D(world, free, {CameraSelectionKind2D::Entity, id, {}});
    };
    CHECK(resolve(1).kind == CameraResolutionKind2D::Entity && resolve(1).camera.TiltDegrees() == 50);
    CHECK(resolve(2).kind == CameraResolutionKind2D::Entity && resolve(2).camera.TiltDegrees() == 0);
    CHECK(resolve(3).kind == CameraResolutionKind2D::Free && resolve(3).camera.TiltDegrees() == 10);
}
