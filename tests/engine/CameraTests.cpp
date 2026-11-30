#include "Check.hpp"

#include "pixie/render/2d/Camera2D.hpp"

#include <cmath>
#include <limits>

using pixie::Camera2D;

namespace {

bool Near(double a, double b, double tolerance) {
    return std::abs(a - b) <= tolerance;
}

bool Near(pxPoint a, pxPoint b, double tolerance) {
    return Near(a.x, b.x, tolerance) && Near(a.y, b.y, tolerance);
}

Camera2D MakeCamera() {
    Camera2D camera;
    camera.SetViewport({1280, 720});
    camera.SetCenter(pxPoint(150.0, -40.0));
    camera.SetZoom(2.5);
    return camera;
}

// Where the GPU puts a world point, in framebuffer pixels (Y down), through ViewProjection.
pxPoint ThroughGpu(const Camera2D& camera, pxPoint world) {
    const pxVec4f clip = camera.ViewProjection() *
                         pxVec4f(static_cast<float>(world.x), static_cast<float>(world.y), 0.0f, 1.0f);
    const pixie::FramebufferSize viewport = camera.Viewport();
    return pxPoint((clip.x / clip.w + 1.0) * 0.5 * viewport.width,
                   (1.0 - clip.y / clip.w) * 0.5 * viewport.height);
}

} // namespace

TEST(CenterIsAtTheMiddleOfTheViewport) {
    const Camera2D camera = MakeCamera();
    CHECK(Near(camera.WorldToScreen(camera.Center()), pxPoint(640.0, 360.0), 1e-9));
}

TEST(ScreenAndWorldConversionsAreInverse) {
    const Camera2D camera = MakeCamera();
    for (const pxPoint screen : {pxPoint(0, 0), pxPoint(1280, 720), pxPoint(333.5, 97.25)}) {
        CHECK(Near(camera.WorldToScreen(camera.ScreenToWorld(screen)), screen, 1e-9));
    }
}

TEST(GpuMatrixAgreesWithScreenToWorld) {
    // The cursor marker is drawn at ScreenToWorld(cursor); the GPU must put it back on the cursor.
    Camera2D camera = MakeCamera();
    for (const double zoom : {0.05, 0.3, 1.0, 2.5, 40.0}) {
        camera.SetZoom(zoom);
        for (const pxPoint cursor : {pxPoint(0, 0), pxPoint(1279, 719), pxPoint(400, 610)}) {
            CHECK(Near(ThroughGpu(camera, camera.ScreenToWorld(cursor)), cursor, 0.01));
        }
    }
}

TEST(ZoomAtKeepsThePointUnderTheCursor) {
    Camera2D camera = MakeCamera();
    const pxPoint cursor(900.0, 150.0);
    const pxPoint before = camera.ScreenToWorld(cursor);
    camera.ZoomAt(cursor, 3.0);
    CHECK(Near(camera.Zoom(), 7.5, 1e-12));
    CHECK(Near(camera.ScreenToWorld(cursor), before, 1e-9));
    camera.ZoomAt(cursor, 1.0 / 30.0);
    CHECK(Near(camera.ScreenToWorld(cursor), before, 1e-9));
}

TEST(PanMovesTheWorldWithTheCursor) {
    Camera2D camera = MakeCamera();
    const pxPoint grabbed = camera.ScreenToWorld(pxPoint(100.0, 100.0));
    camera.Pan(pxVec2(30.0, -12.0));
    CHECK(Near(camera.WorldToScreen(grabbed), pxPoint(130.0, 88.0), 1e-9));
}

TEST(VisibleWorldSpansTheViewport) {
    const Camera2D camera = MakeCamera();
    const pxRect visible = camera.VisibleWorld();
    CHECK(Near(visible.width, 1280.0 / 2.5, 1e-9));
    CHECK(Near(visible.height, 720.0 / 2.5, 1e-9));
    CHECK(Near(pxPoint(visible.x, visible.y), camera.ScreenToWorld(pxPoint(0, 0)), 1e-9));
}

TEST(CameraBoundsKeepTheVisibleWorldInsideEachAxisThatFits) {
    Camera2D camera;
    camera.SetViewport({160, 100});
    camera.SetZoom(2);
    camera.SetCenter({500, -500});
    CHECK(camera.ConstrainTo({10, 20}, {210, 120}));
    CHECK(camera.Center() == pxPoint(170, 45));
    CHECK(pxRect(10, 20, 200, 100).Contains(camera.VisibleWorld()));

    camera.SetViewport({600, 100});
    camera.SetCenter({500, 500});
    CHECK(camera.ConstrainTo({10, 20}, {210, 120}));
    CHECK(camera.Center() == pxPoint(110, 95));
    CHECK(camera.Zoom() == 2);
}

TEST(InvalidCameraBoundsLeaveTheCenterUntouched) {
    Camera2D camera;
    camera.SetViewport({160, 100});
    camera.SetCenter({7, 8});
    CHECK(!camera.ConstrainTo({10, 0}, {10, 100}));
    CHECK(!camera.ConstrainTo({0, 0}, {100, std::numeric_limits<double>::infinity()}));
    camera.SetViewport({0, 0});
    CHECK(!camera.ConstrainTo({0, 0}, {100, 100}));
    CHECK(camera.Center() == pxPoint(7, 8));
}

TEST(TiltedGroundChangesScaleWithDepthAndMatchesTheGpu) {
    Camera2D camera = MakeCamera();
    for (double tilt : {1.0, 45.0, Camera2D::kMaxTiltDegrees}) {
        CHECK(camera.SetTiltDegrees(tilt));
        CHECK(camera.WorldToScreen(camera.Center()) == pxPoint(640, 360));
        const auto nearCenter = camera.ScreenToWorld({640, 600});
        const auto farCenter = camera.ScreenToWorld({640, 120});
        const auto span = [&](pxPoint center) {
            return camera.WorldToScreen({center.x + 18, center.y}).x -
                   camera.WorldToScreen({center.x - 18, center.y}).x;
        };
        CHECK(span(nearCenter) > span(farCenter));
        for (const auto screen : {pxPoint(0, 0), pxPoint(1280, 720), pxPoint(340, 520), pxPoint(1280, 0), pxPoint(0, 720)}) {
            const auto ground = camera.ScreenToWorld(screen);
            CHECK(Near(camera.WorldToScreen(ground), screen, 1e-8));
            CHECK(Near(ThroughGpu(camera, ground), screen, 0.01));
            const auto visible = camera.VisibleWorld();
            CHECK(ground.x >= visible.x - 1e-9 && ground.x <= visible.Right() + 1e-9);
            CHECK(ground.y >= visible.y - 1e-9 && ground.y <= visible.Bottom() + 1e-9);
        }
    }
    CHECK(!std::isfinite(camera.ScreenToWorld({640, -3000}).y));
    CHECK(!std::isfinite(camera.WorldToScreen({150, 5000}).y));
    CHECK(!camera.SetTiltDegrees(61) && !camera.SetTiltDegrees(std::numeric_limits<double>::quiet_NaN()));
    CHECK(camera.TiltDegrees() == Camera2D::kMaxTiltDegrees);
    CHECK(camera.SetTiltDegrees(0.0));
    CHECK(camera.WorldToScreen({150, 68}) == MakeCamera().WorldToScreen({150, 68}));
}

TEST(TiltedGroundKeepsTheCursorAnchorAndFitsTheVisibleBounds) {
    Camera2D camera = MakeCamera();
    CHECK(camera.SetTiltDegrees(50));
    const pxPoint cursor(200, 300);
    const pxVec2 drag(125, -32);
    const auto anchor = camera.ScreenToWorld(cursor);
    camera.PanAt(cursor, drag);
    CHECK(Near(camera.WorldToScreen(anchor), cursor + drag, 1e-9));
    camera.ZoomAt(cursor + drag, 1.7);
    CHECK(Near(camera.WorldToScreen(anchor), cursor + drag, 1e-9));

    camera.SetCenter({3000, -3000});
    CHECK(camera.ConstrainTo({-600, -500}, {600, 500}));
    auto footprint = camera.VisibleWorld();
    CHECK(Near(footprint.Right(), 600, 1e-9));
    CHECK(Near(footprint.y, -500, 1e-9));
    CHECK(camera.ConstrainTo({-40, -20}, {40, 20}));
    footprint = camera.VisibleWorld();
    CHECK(Near(footprint.x + footprint.width * 0.5, 0, 1e-9));
    CHECK(Near(footprint.y + footprint.height * 0.5, 0, 1e-9));
}
