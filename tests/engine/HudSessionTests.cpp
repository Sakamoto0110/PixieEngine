#include "Check.hpp"
#include "pixie/platform/Window.hpp"
#include "pixie/render/gl/GlLoader.hpp"
#include "pixie/runtime/Hud.hpp"
#include "pixie/runtime/ProjectSession.hpp"
#include "pixie/runtime/ScreenCanvas.hpp"
#include "pixie/runtime/World.hpp"

#include <array>

using namespace pixie;

namespace {

constexpr FramebufferSize size{96, 96};

class HudTestProject final : public Project {
public:
    std::string_view Name() const override { return "HUD test"; }

    void Build(World& world, Camera2D&) override {
        auto& hud = GetHud(world);
        hud.Add({.draw = [](ScreenCanvas& screen, const pxRect&) {
            const std::array points{pxPoint{0, 48}, pxPoint{96, 48}};
            screen.Path(points, 16, {255, 0, 0});
        }});
        modal = hud.Add({.input = HudInputMode::Modal, .visible = false,
            .draw = [](ScreenCanvas& screen, const pxRect&) {
                screen.Rect({36, 36}, {24, 24}, {0, 255, 0});
            }});
        world.AddSystem(SystemPhase::PostUpdate, "HUD input check",
            [this](World&, const FrameTime&, const Input& input) { worldDown = input.IsDown(Key::D); });
    }

    void BeforeStep(World&, Camera2D&, const Input& input) override {
        beforeDown = input.IsDown(Key::D);
        beforeReleased = input.WasReleased(Key::D);
    }

    HudLayerId modal = HudLayerId::None;
    bool beforeDown = false;
    bool beforeReleased = false;
    bool worldDown = false;
};

} // namespace

TEST(ProjectSessionRoutesHudInputAndDrawsEntireLayersInOrder) {
    Window window;
    CHECK(window.Create(size.width, size.height, "HUD session test", false));
    if (!window.Handle()) return;
    window.MakeCurrent();
    if (!LoadGl()) { CHECK(false); return; }

    auto project = std::make_unique<HudTestProject>();
    auto& probe = *project;
    ProjectSession session(std::move(project), {});
    if (!session.Start(size)) { CHECK(false); session.Stop(); return; }
    Input input;
    input.SetKey(static_cast<int>(Key::D), true);
    session.Update(1.0 / 60.0, input);
    CHECK(probe.beforeDown && probe.worldDown);
    input.EndUpdate();
    auto& hud = GetHud(session.GetWorld());
    CHECK(hud.SetVisible(probe.modal, true));
    session.Update(1.0 / 60.0, input);
    CHECK(!probe.beforeDown && probe.beforeReleased && !probe.worldDown);

    const auto texture = session.RenderToTarget(1);
    CHECK(texture != 0);
    std::array<unsigned char, size.width * size.height * 4> pixels{};
    if (texture) {
        glGetTextureImage(texture, 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixels.size()), pixels.data());
        const auto center = (48 * size.width + 48) * 4;
        const auto left = (48 * size.width + 12) * 4;
        CHECK(pixels[center + 1] > 230 && pixels[center] < 10);
        CHECK(pixels[left] > 230 && pixels[left + 1] < 10);
    }

    session.Reset();
    session.Update(1.0 / 60.0, input);
    CHECK(!probe.beforeDown && !probe.worldDown);
    input.SetKey(static_cast<int>(Key::D), false);
    input.SetKey(static_cast<int>(Key::D), true);
    session.Update(1.0 / 60.0, input);
    CHECK(probe.beforeDown && probe.worldDown);
    session.Stop();
}
