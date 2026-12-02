#pragma once

#include <algorithm>
#include <cmath>

namespace pixie {

/// A kinematic angular DOF. The motor cannot exceed its hard angular stops.
class AngularJoint3D {
public:
    AngularJoint3D(double minimumRadians, double maximumRadians, double radiansPerSecond)
        : minimum_(minimumRadians), maximum_(maximumRadians), speed_(radiansPerSecond) {
        if (!std::isfinite(minimum_) || !std::isfinite(maximum_) || minimum_ > maximum_) {
            minimum_ = maximum_ = 0;
        }
        if (!std::isfinite(speed_) || speed_ < 0) speed_ = 0;
        angle_ = target_ = std::clamp(0.0, minimum_, maximum_);
    }

    void SetTarget(double radians) {
        if (std::isfinite(radians)) target_ = std::clamp(radians, minimum_, maximum_);
    }

    void Step(double seconds) {
        if (!std::isfinite(seconds) || seconds <= 0) return;
        const double reach = speed_ * seconds;
        angle_ = std::clamp(target_, std::max(minimum_, angle_ - reach), std::min(maximum_, angle_ + reach));
    }

    double Angle() const { return angle_; }
    double Target() const { return target_; }

private:
    double minimum_, maximum_, speed_;
    double angle_ = 0, target_ = 0;
};

} // namespace pixie
