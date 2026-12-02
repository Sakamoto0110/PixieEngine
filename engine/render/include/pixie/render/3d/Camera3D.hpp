#pragma once

#include "pixie/core/Spatial3D.hpp"
#include "pixie/render/Export.hpp"
#include "pixie/render/View.hpp"

#include <pixie/pxPoint.hpp>

#include <optional>

namespace pixie {

struct ScreenProjection3D {
    pxPoint pixel;
    double depth = 0.0;
};

class Camera3D {
public:
    void SetViewport(FramebufferSize size) { viewport_ = size; }
    FramebufferSize Viewport() const { return viewport_; }
    const pxVec3& Position() const { return position_; }

    /// Chooses a stable frame even when the camera is directly above or below the target.
    PIXIE_RENDER_API bool LookAt(pxVec3 position, pxVec3 target, pxVec3 upHint = {0, 1, 0});
    PIXIE_RENDER_API bool SetPerspective(double verticalFovDegrees, double nearClip, double farClip);
    PIXIE_RENDER_API bool SetOrthographic(double viewHeight, double nearClip, double farClip);

    /// Requires a positive viewport. Uses the shared View contract and OpenGL clip coordinates.
    PIXIE_RENDER_API View MakeView() const;
    /// Pixel coordinates have a top-left origin. Normalized depth is zero at near and one at far.
    PIXIE_RENDER_API std::optional<ScreenProjection3D> WorldToScreen(pxVec3 point) const;
    PIXIE_RENDER_API std::optional<Ray3D> ScreenRay(pxPoint pixel) const;

private:
    FramebufferSize viewport_;
    pxVec3 position_{0.0};
    pxVec3 forward_{0.0, 0.0, -1.0};
    pxVec3 up_{0.0, 1.0, 0.0};
    double verticalMeasure_ = 55.0;
    double near_ = 0.05;
    double far_ = 1000.0;
    bool perspective_ = true;
};

} // namespace pixie
