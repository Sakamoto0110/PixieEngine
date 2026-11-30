#pragma once

#include <cmath>
#include <numbers>

namespace pixie {

/// Exponential smoothing shared by camera controllers. A half-life is the time in seconds
/// for the remaining distance to a stationary target to halve. Zero snaps to the target.
struct CameraFollowSmoothing {
    double halfLifeSeconds = 0.15;

    bool IsValid() const { return std::isfinite(halfLifeSeconds) && halfLifeSeconds >= 0.0; }

    /// Blend weight for a positive time step. Invalid settings or times return zero.
    double WeightForStep(double deltaSeconds) const {
        if (!IsValid() || !std::isfinite(deltaSeconds) || deltaSeconds <= 0.0) return 0.0;
        if (halfLifeSeconds == 0.0) return 1.0;
        return -std::expm1(-std::numbers::ln2 * (deltaSeconds / halfLifeSeconds));
    }
};

} // namespace pixie
