#pragma once

#include "pixie/render/3d/Camera3D.hpp"
#include "pixie/runtime/CameraFollow.hpp"

namespace pixie {

/// Follows a resolved world position using the same half-life contract as the 2D controller.
class CameraFollow3D {
public:
    CameraFollowSmoothing smoothing;
    pxVec3 eyeOffset{0.0, 8.0, 0.0};
    pxVec3 up{0.0, 1.0, 0.0};

    void Reset() { hasFocus_ = false; }

    bool Update(Camera3D& camera, pxVec3 target, double deltaSeconds) {
        if (!IsFinite3D(target) || !smoothing.IsValid() ||
            !std::isfinite(deltaSeconds) || deltaSeconds < 0) return false;
        const auto focus = hasFocus_ ? glm::mix(focus_, target, smoothing.WeightForStep(deltaSeconds)) : target;
        if (!camera.LookAt(focus + eyeOffset, focus, up)) return false;
        focus_ = focus;
        hasFocus_ = true;
        return true;
    }

private:
    pxVec3 focus_{0.0};
    bool hasFocus_ = false;
};

} // namespace pixie
