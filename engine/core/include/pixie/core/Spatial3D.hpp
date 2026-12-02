#pragma once

#include <pixie/math/pxMat.hpp>
#include <pixie/math/pxVec.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>

namespace pixie {

inline bool IsFinite3D(const pxVec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

struct Ray3D {
    pxVec3 origin{0.0};
    pxVec3 direction{0.0, 0.0, -1.0};
};

/// Right-handed, Y-up pose. Scale acts before rotation and translation.
struct Transform3D {
    pxVec3 position{0.0};
    glm::dquat rotation{1.0, 0.0, 0.0, 0.0};
    pxVec3 scale{1.0};

    bool IsValid() const {
        const double length2 = glm::dot(rotation, rotation);
        return IsFinite3D(position) && IsFinite3D(scale) &&
            scale.x != 0 && scale.y != 0 && scale.z != 0 &&
            std::isfinite(length2) && length2 > 0;
    }

    /// Requires a valid pose. Normalizes the orientation before applying it.
    pxMat4 Matrix() const {
        auto matrix = glm::mat4_cast(glm::normalize(rotation));
        matrix[0] *= scale.x;
        matrix[1] *= scale.y;
        matrix[2] *= scale.z;
        matrix[3] = pxVec4(position, 1.0);
        return matrix;
    }
};

} // namespace pixie
