#include "Check.hpp"

#include "pixie/platform/Window.hpp"
#include "pixie/render/2d/Camera2D.hpp"
#include "pixie/render/2d/ShapeRenderer.hpp"
#include "pixie/render/RenderTarget.hpp"
#include "pixie/render/gl/GlLoader.hpp"

#include <array>
#include <cstdint>

TEST(PolygonAntialiasingProducesPartialCoverageInAnOffscreenTarget) {
    using namespace pixie;
    constexpr FramebufferSize size{64, 64};
    Window window;
    CHECK(window.Create(size.width, size.height, "Shape coverage", false));
    if (!window.Handle()) return;
    window.MakeCurrent();
    if (!LoadGl()) { CHECK(false); return; }

    RenderTarget target;
    if (!target.Create(size)) { CHECK(false); return; }
    ShapeRenderer shapes;
    if (!shapes.Create()) { CHECK(false); shapes.Destroy(); target.Destroy(); return; }
    Camera2D camera;
    camera.SetViewport(size);
    const std::array instances{ShapeInstance{{.1f, .25f}, .37f, {19, 8}, {255, 255, 255}}};
    std::array<std::uint8_t, static_cast<std::size_t>(size.width) * size.height * 4> pixels{};

    for (const auto kind : {ShapeKind::Quad, ShapeKind::Triangle}) {
        for (const bool enabled : {false, true}) {
            target.Bind();
            ClearColor(0, 0, 0);
            shapes.SetPolygonAntialiasing(enabled);
            shapes.Draw(kind, instances, camera.MakeView());
            glGetTextureImage(target.ColorTexture(), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                              static_cast<GLsizei>(pixels.size()), pixels.data());
            unsigned partial = 0, filled = 0;
            for (std::size_t index = 0; index < pixels.size(); index += 4) {
                if (pixels[index] == 255) ++filled;
                else if (pixels[index] != 0) ++partial;
            }
            CHECK(filled > 40);
            CHECK(enabled ? partial > 20 : partial == 0);
        }
    }
    shapes.Destroy();
    RenderTarget::BindDefault();
    target.Destroy();
}
