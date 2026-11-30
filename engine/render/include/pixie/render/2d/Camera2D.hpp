#pragma once

#include "pixie/render/Export.hpp"

#include "pixie/render/View.hpp"

#include <pixie/math/pxMat.hpp>
#include <pixie/math/pxVec.hpp>
#include <pixie/pxPoint.hpp>
#include <pixie/pxRect.hpp>

namespace pixie {

// A 2D view of the world: which world point sits at the middle of the viewport, and how many
// framebuffer pixels one world unit covers at the center. World and screen both have Y pointing down, as
// PixieLib's pxOrtho2D does, so a positive rotation turns from +X toward +Y, clockwise on screen.
class Camera2D {
public:
    // The framebuffer the camera draws into, in pixels.
    void SetViewport(FramebufferSize size) { viewport_ = size; }
    FramebufferSize Viewport() const { return viewport_; }

    void SetCenter(pxPoint center) { center_ = center; }
    pxPoint Center() const { return center_; }

    // Pixels per world unit; clamped to [kMinZoom, kMaxZoom].
    PIXIE_RENDER_API void SetZoom(double zoom);
    double Zoom() const { return zoom_; }

    // Tilt away from a straight-down view. Zero uses the original orthographic projection.
    // A positive tilt foreshortens the ground and enlarges the near side (positive world Y).
    // Returns false and preserves the current tilt for angles outside [0, kMaxTiltDegrees].
    PIXIE_RENDER_API bool SetTiltDegrees(double degrees);
    double TiltDegrees() const { return tiltDegrees_; }

    // Outside the projectable half-plane, the conversion returns positive infinity on both axes.
    PIXIE_RENDER_API pxPoint ScreenToWorld(pxPoint screen) const;
    PIXIE_RENDER_API pxPoint WorldToScreen(pxPoint world) const;

    // Moves the world point at the center by screenDelta in pixels.
    PIXIE_RENDER_API void Pan(pxVec2 screenDelta);
    // Moves the world point under screenStart by screenDelta in pixels.
    PIXIE_RENDER_API void PanAt(pxPoint screenStart, pxVec2 screenDelta);
    // Multiplies the zoom by factor, keeping the world point under the screen point where it is.
    PIXIE_RENDER_API void ZoomAt(pxPoint screen, double factor);

    // Axis-aligned bounds of the ground visible inside the viewport.
    PIXIE_RENDER_API pxRect VisibleWorld() const;
    /// Keeps the viewport inside the given world rectangle where it fits. On an oversized
    /// axis, centers the view on the bounds. Invalid bounds, pose or viewport leave it unchanged.
    PIXIE_RENDER_API bool ConstrainTo(pxPoint minimum, pxPoint maximum);
    // World to clip space, for the GPU.
    PIXIE_RENDER_API pxMat4f ViewProjection() const;
    /// Captures the current camera transform. Set a positive viewport before drawing.
    PIXIE_RENDER_API View MakeView() const;

    static constexpr double kMinZoom = 1e-4;
    static constexpr double kMaxZoom = 1e4;
    static constexpr double kMaxTiltDegrees = 60.0;

private:
    PIXIE_RENDER_API pxVec2 HalfViewport() const;

    FramebufferSize viewport_;
    pxPoint center_;
    double zoom_ = 1.0;
    double tiltDegrees_ = 0.0;
};

} // namespace pixie
