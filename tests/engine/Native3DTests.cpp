#include "Check.hpp"

#include "pixie/core/Image.hpp"
#include "pixie/platform/Window.hpp"
#include "pixie/render/3d/Camera3D.hpp"
#include "pixie/render/3d/LineRenderer3D.hpp"
#include "pixie/render/3d/MeshRenderer3D.hpp"
#include "pixie/render/3d/ParticleRenderer3D.hpp"
#include "pixie/render/RenderTarget.hpp"
#include "pixie/render/gl/GlLoader.hpp"

#include <array>
#include <cmath>

using namespace pixie;

TEST(NativeCamera3DCentersDirectlyAboveTheTargetAndUnprojectsRays) {
    Camera3D camera;
    camera.SetViewport({800, 600});
    CHECK(camera.LookAt({2, 8, 3}, {2, 0, 3}));
    CHECK(camera.SetPerspective(50, 0.1, 100));
    CHECK(!camera.SetPerspective(180, 0.1, 100));
    CHECK(!camera.LookAt({2, 8, 3}, {2, 8, 3}));
    const auto center = camera.WorldToScreen({2, 0, 3});
    const auto high = camera.WorldToScreen({3, 2, 3});
    const auto ground = camera.WorldToScreen({3, 0, 3});
    CHECK(center && center->pixel == pxPoint(400, 300));
    CHECK(high && ground && high->depth < ground->depth && high->pixel.x > ground->pixel.x);
    const auto ray = camera.ScreenRay({400, 300});
    CHECK(ray && glm::length(ray->direction - pxVec3(0, -1, 0)) < 1e-10);
    CHECK(!camera.WorldToScreen({2, 11, 3}));

    CHECK(camera.SetOrthographic(10, 0.1, 100));
    const auto left = camera.ScreenRay({0, 300});
    const auto right = camera.ScreenRay({800, 300});
    CHECK(left && right && glm::length(left->direction - right->direction) < 1e-10);
    CHECK(left && right && left->origin.x < right->origin.x);
}

TEST(Native3DMeshPrimitivesHaveIndexedOutwardWindingAndRejectInvalidTopology) {
    auto cube = MakeBoxMesh3D({1, 2, 3});
    CHECK(cube.IsValid() && cube.vertices.size() == 24 && cube.triangles.size() == 12);
    for (const auto& [a, b, c] : cube.triangles) {
        const auto normal = glm::cross(cube.vertices[b].position - cube.vertices[a].position,
                                       cube.vertices[c].position - cube.vertices[a].position);
        CHECK(glm::dot(normal, cube.vertices[a].normal) > 0);
    }
    if (!cube.triangles.empty()) {
        cube.triangles.front().c = 30;
        CHECK(!cube.IsValid());
    }
    CHECK(MakePlaneMesh3D({5, 4}).IsValid());
    CHECK(!MakeBoxMesh3D({1, 0, 2}).IsValid());
}

namespace {

std::array<unsigned char, 4> ReadPixel3D(pxPoint pixel, FramebufferSize size) {
    std::array<unsigned char, 4> rgba{};
    glReadPixels(static_cast<GLint>(pixel.x), size.height - 1 - static_cast<GLint>(pixel.y), 1, 1,
                 GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    return rgba;
}

} // namespace

TEST(Native3DLinesReplaceDynamicDataBetweenDraws) {
    Window window;
    if (!window.Create(80, 80, "Native 3D line test", false)) {
        CHECK(false);
        return;
    }
    window.MakeCurrent();
    if (!LoadGl()) {
        CHECK(false);
        return;
    }
    constexpr FramebufferSize size{80, 80};
    const View view(pxMat4(1.0), pxMat4(1.0), size);
    RenderTarget target;
    LineRenderer3D renderer;
    const bool ready = target.CreateWithDepth(size) && renderer.Create();
    CHECK(ready);
    if (ready) {
        target.Bind();
        glClearColor(0, 0, 0, 1);
        std::array segments{LineSegment3D{{{-0.75f, -0.0125f, 0}, {1, 0, 0}},
                                          {{0.75f, -0.0125f, 0}, {1, 0, 0}}}};
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(renderer.Draw(view, segments));
        CHECK(ReadPixel3D({40, 40}, size)[0] > 200);
        segments[0].first.position.y = 0.4875f;
        segments[0].last.position.y = 0.4875f;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(renderer.Draw(view, segments));
        CHECK(ReadPixel3D({40, 40}, size)[0] == 0);
        CHECK(ReadPixel3D({40, 20}, size)[0] > 200);
        RenderTarget::BindDefault();
    }
    renderer.Destroy();
    target.Destroy();
}

TEST(Native3DSurfaceLinesKeepTheirProjectionAndRespectOccluders) {
    Window window;
    if (!window.Create(128, 128, "Native 3D surface lines test", false)) {
        CHECK(false);
        return;
    }
    window.MakeCurrent();
    if (!LoadGl()) {
        CHECK(false);
        return;
    }

    constexpr FramebufferSize size{128, 128};
    constexpr float slope = 0.12f;
    const View view(pxMat4(1.0), pxMat4(1.0), size);
    const auto quad = [](float left, float right, float incline, float depth) {
        Mesh3D mesh;
        const pxVec3f normal = glm::normalize(pxVec3f(0, -incline, 1));
        mesh.vertices = {{{left, -1, depth - incline}, normal}, {{right, -1, depth - incline}, normal},
                         {{right, 1, depth + incline}, normal}, {{left, 1, depth + incline}, normal}};
        mesh.triangles = {{0, 1, 2}, {0, 2, 3}};
        return mesh;
    };

    RenderTarget target;
    MeshBuffer3D surface, blocker;
    MeshRenderer3D meshes;
    LineRenderer3D lines;
    const bool ready = target.CreateWithDepth(size) && surface.Create(quad(-1, 1, slope, 0)) &&
        blocker.Create(quad(-0.15f, 0.15f, 0, -0.05f)) && meshes.Create() && lines.Create();
    CHECK(ready);
    if (ready) {
        const auto draw = [](const MeshBuffer3D& mesh, pxVec4f color) {
            MeshDraw3D item;
            item.mesh = &mesh;
            item.material.baseColor = color;
            return item;
        };
        const std::array solids{draw(surface, {0, 0, 1, 1}), draw(blocker, {0, 1, 0, 1})};
        Lighting3D lighting;
        lighting.ambient = {1, 1, 1};
        target.Bind();
        unsigned stable = 0;
        for (int i = 0; i < 12; ++i) {
            const float y = (static_cast<float>(i) + 0.2f) / 512.0f;
            const std::array segments{LineSegment3D{{{-0.8f, y, y * slope}, {1, 0, 0}},
                                                   {{0.8f, y, y * slope}, {1, 0, 0}}}};
            glClearColor(0, 0, 0, 1);
            ClearDepth();
            glClear(GL_COLOR_BUFFER_BIT);
            CHECK(meshes.Draw(view, solids, lighting));
            CHECK(lines.Draw(view, segments, LineRenderer3D::kSurfaceDepthBias));
            const double expectedRow = (1.0 - y) * size.height / 2.0;
            bool visible = false;
            for (int offset = -1; offset <= 1; ++offset) {
                const double row = std::floor(expectedRow) + offset;
                visible |= ReadPixel3D({32, row}, size)[0] > 200;
                const auto hidden = ReadPixel3D({64, row}, size);
                CHECK(hidden[0] < 15 && hidden[1] > 200);
            }
            stable += visible ? 1u : 0u;
        }
        CHECK(stable == 12);
        RenderTarget::BindDefault();
    }
    lines.Destroy();
    meshes.Destroy();
    blocker.Destroy();
    surface.Destroy();
    target.Destroy();
}

TEST(Native3DRenderingUsesDepthMaterialsAndShadowCasting) {
    Window window;
    const bool hasWindow = window.Create(160, 160, "Native 3D test", false);
    CHECK(hasWindow);
    if (!hasWindow) return;
    window.MakeCurrent();
    const bool hasGl = LoadGl();
    CHECK(hasGl);
    if (!hasGl) return;

    constexpr FramebufferSize size{160, 160};
    constexpr pxPoint center(80, 80);
    RenderTarget target;
    MeshRenderer3D renderer;
    ParticleRenderer3D particles;
    MeshBuffer3D cube;
    MeshBuffer3D plane;
    Texture tint;
    const bool ready = target.CreateWithDepth(size) && renderer.Create(256) && particles.Create() &&
        cube.Create(MakeBoxMesh3D({0.5f, 0.5f, 0.5f})) &&
        plane.Create(MakePlaneMesh3D({4, 4})) && tint.Create(Image{1, 1, {0, 255, 0, 255}});
    CHECK(ready);
    if (ready) {
        CHECK(target.HasDepth());
        CHECK(target.Resize({161, 161}) && target.HasDepth());
        CHECK(!target.Resize({0, 0}) && !target.IsValid());
        CHECK(target.Resize(size) && target.HasDepth());
        target.Bind();
        Camera3D camera;
        camera.SetViewport(size);
        CHECK(camera.LookAt({0, 8, 0}, {0, 0, 0}));
        const auto view = camera.MakeView();
        std::array<MeshDraw3D, 2> meshes{};
        meshes[0].mesh = &cube;
        meshes[0].transform.position = {0, 1.3, 0};
        meshes[0].material.baseColor = {1, 0, 0, 1};
        meshes[1].mesh = &plane;
        meshes[1].castsShadow = false;
        meshes[1].material.albedo = &tint;

        Lighting3D lighting;
        lighting.ambient = {1, 1, 1};
        ClearColor(0, 0, 0);
        ClearDepth();
        CHECK(renderer.Draw(view, meshes, lighting));
        auto pixel = ReadPixel3D(center, size);
        CHECK(pixel[0] > 230 && pixel[1] < 15);

        Particle3D dust;
        dust.position = {0, 0.4, 0};
        dust.color = {0, 0, 1, 1};
        dust.diameter = 0.6f;
        dust.emission = 1.0f;
        CHECK(particles.Draw(view, std::span<const Particle3D>(&dust, 1)));
        pixel = ReadPixel3D(center, size);
        CHECK(pixel[0] > 230 && pixel[2] < 15);
        dust.position.y = 2.5;
        CHECK(particles.Draw(view, std::span<const Particle3D>(&dust, 1)));
        pixel = ReadPixel3D(center, size);
        CHECK(pixel[2] > 230 && pixel[0] < 15);

        dust.streak = {1.4, 0, 0};
        dust.diameter = 0.13f;
        CHECK(particles.Draw(view, std::span<const Particle3D>(&dust, 1), pxVec3f(0)));
        const auto onLine = camera.WorldToScreen(dust.position + pxVec3(0.5, 0, 0));
        const auto offLine = camera.WorldToScreen(dust.position + pxVec3(0.5, 0, 0.28));
        CHECK(onLine && offLine);
        if (onLine && offLine) {
            CHECK(ReadPixel3D(onLine->pixel, size)[2] > 230);
            CHECK(ReadPixel3D(offLine->pixel, size)[2] < 15);
        }

        meshes[0].material.alpha = MaterialAlpha3D::Blend;
        meshes[0].material.baseColor.a = 0.5f;
        ClearDepth();
        CHECK(renderer.Draw(view, meshes, lighting));
        pixel = ReadPixel3D(center, size);
        CHECK(pixel[0] > 110 && pixel[0] < 150 && pixel[1] > 110 && pixel[1] < 150);

        meshes[0].material.alpha = MaterialAlpha3D::Mask;
        meshes[0].material.baseColor.a = 0.25f;
        ClearDepth();
        CHECK(renderer.Draw(view, meshes, lighting));
        pixel = ReadPixel3D(center, size);
        CHECK(pixel[0] < 15 && pixel[1] > 230);

        auto glass = VisualMaterial3D::Glass();
        auto panes = meshes;
        panes[0].mesh = &plane;
        panes[0].transform.position = {0, 0.25, 0};
        panes[0].sharedMaterial = &glass;
        const auto renderPane = [&](const View& paneView) {
            ClearColor(0, 0, 0);
            ClearDepth();
            CHECK(renderer.Draw(paneView, panes, lighting));
            return ReadPixel3D(center, size);
        };
        const auto front = renderPane(view);
        CHECK(front[0] > 35 && front[1] > 200 && front[2] > 70 && front[2] < 100);
        Camera3D grazingCamera = camera;
        CHECK(grazingCamera.LookAt({0, 2, 6}, {0, 0.25, 0}));
        const auto edge = renderPane(grazingCamera.MakeView());
        CHECK(edge[0] > front[0] + 8 && edge[2] > front[2] + 8);
        glass.baseColor.a = 0;
        const auto transparent = renderPane(grazingCamera.MakeView());
        CHECK(transparent[0] < 15 && transparent[1] > 230 && transparent[2] < 15);

        Light3D sun;
        sun.kind = LightKind3D::Directional;
        sun.direction = {4, -8, 0};
        sun.intensity = 0.8f;
        lighting.ambient = {0.09f, 0.09f, 0.09f};
        lighting.lights = std::span<const Light3D>(&sun, 1);
        meshes[0].material.alpha = MaterialAlpha3D::Opaque;
        Camera3D shadowCamera;
        shadowCamera.SetViewport({256, 256});
        CHECK(shadowCamera.SetOrthographic(10, 0.1, 30));
        CHECK(shadowCamera.LookAt({-4, 8, 0}, {0, 0, 0}));
        const auto sample = camera.WorldToScreen({1.04, 0, 0});
        CHECK(sample.has_value());
        if (sample) {
            ClearDepth();
            CHECK(renderer.Draw(view, meshes, lighting));
            const auto lit = ReadPixel3D(sample->pixel, size);
            lighting.shadow = ShadowView3D{shadowCamera.MakeView()};
            ClearDepth();
            CHECK(renderer.Draw(view, meshes, lighting));
            const auto shaded = ReadPixel3D(sample->pixel, size);
            CHECK(lit[1] > 150 && shaded[1] < 55);
            lighting.secondaryShadow = lighting.shadow;
            lighting.shadow.reset();
            ClearDepth();
            CHECK(renderer.Draw(view, meshes, lighting));
            CHECK(ReadPixel3D(sample->pixel, size)[1] < 55);

            std::array roomLights{sun, sun, sun, sun};
            for (std::size_t i = 0; i + 1 < roomLights.size(); ++i) roomLights[i].intensity = 0;
            auto additional = std::array{ShadowView3D{shadowCamera.MakeView(), 2},
                                         ShadowView3D{shadowCamera.MakeView(), 3}};
            lighting.lights = roomLights;
            lighting.shadow = ShadowView3D{shadowCamera.MakeView(), 0};
            lighting.secondaryShadow = ShadowView3D{shadowCamera.MakeView(), 1};
            lighting.additionalShadows = additional;
            ClearDepth();
            CHECK(renderer.Draw(view, meshes, lighting));
            CHECK(ReadPixel3D(sample->pixel, size)[1] < 55);
            additional[1].lightIndex = 2;
            CHECK(!renderer.Draw(view, meshes, lighting));
            lighting.additionalShadows = {};
            ClearDepth();
            CHECK(renderer.Draw(view, meshes, lighting));
            CHECK(ReadPixel3D(sample->pixel, size)[1] > 150);
        }
        CHECK(glGetError() == GL_NO_ERROR);
    }
    RenderTarget::BindDefault();
    tint.Destroy();
    plane.Destroy();
    cube.Destroy();
    particles.Destroy();
    renderer.Destroy();
    target.Destroy();
}

TEST(Native3DParticlesOnlyEmitLightWhenConfiguredAndHonorTheBudget) {
    std::array<Particle3D, 3> particles{};
    particles[1].lightRadius = 5;
    particles[1].lightIntensity = 2;
    particles[1].color = {1, 0.5f, 0, 0.25f};
    particles[2].lightRadius = 8;
    particles[2].lightIntensity = 1;
    std::array<Light3D, 1> lights{};
    CHECK(CollectParticleLights3D(particles, lights) == 1);
    CHECK(lights[0].kind == LightKind3D::Point && lights[0].range == 5 && lights[0].intensity == 0.5f);
    particles[1].lightRadius = 0;
    particles[2].lightIntensity = 0;
    CHECK(CollectParticleLights3D(particles, lights) == 0);
}
