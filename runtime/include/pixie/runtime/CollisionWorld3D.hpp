#pragma once

#include "pixie/core/Spatial3D.hpp"
#include "pixie/runtime/Export.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace pixie {

struct Mesh3D;

/// Unitless Coulomb friction coefficient and restitution in [0, 1].
struct PhysicsMaterial3D {
    double friction = 0.5;
    double restitution = 0.0;

    static constexpr PhysicsMaterial3D Glass() { return {0.25, 0.1}; }

    bool IsValid() const {
        return std::isfinite(friction) && friction >= 0 && std::isfinite(restitution) &&
               restitution >= 0 && restitution <= 1;
    }
};

using ColliderId3D = std::uint64_t;

struct CollisionHit3D {
    ColliderId3D collider = 0;
    std::size_t triangle = 0;
    pxVec3 position{0.0};
    pxVec3 normal{0.0, 1.0, 0.0};
    PhysicsMaterial3D material;
    double distance = 0.0;
};

struct Capsule3D {
    double radius = 0.3;
    double halfSegment = 0.5; // Half the distance between the sphere centers, measured along Y.
    PhysicsMaterial3D material;
    std::shared_ptr<const PhysicsMaterial3D> sharedMaterial{};
};

struct CapsuleMotion3D {
    pxVec3 position{0.0};
    pxVec3 velocity{0.0};
    std::optional<CollisionHit3D> firstHit;
    bool grounded = false;
};

/// Static, double-sided triangle colliders with continuous queries for a vertical capsule.
/// Coordinates and motion are in world units. Callers own dynamic actor state and fixed stepping.
class CollisionWorld3D {
public:
    PIXIE_RUNTIME_API CollisionWorld3D();
    PIXIE_RUNTIME_API ~CollisionWorld3D();
    CollisionWorld3D(const CollisionWorld3D&) = delete;
    CollisionWorld3D& operator=(const CollisionWorld3D&) = delete;

    /// Captures transformed triangles. An invalid mesh, pose, or material returns zero.
    PIXIE_RUNTIME_API ColliderId3D AddStaticMesh(const Mesh3D& mesh, const Transform3D& transform = {},
                                                PhysicsMaterial3D material = {});
    /// Replaces a collider's world geometry without changing its ID or material.
    PIXIE_RUNTIME_API bool UpdateStaticMesh(ColliderId3D collider, const Mesh3D& mesh, const Transform3D& transform);
    /// Assigns a reusable contact material without moving or rebuilding the collider.
    /// An empty reference restores the inline material. Edit shared values between queries.
    PIXIE_RUNTIME_API bool SetSharedMaterial(ColliderId3D collider, std::shared_ptr<const PhysicsMaterial3D> material);
    PIXIE_RUNTIME_API bool Remove(ColliderId3D collider);
    PIXIE_RUNTIME_API void Clear();

    /// Direction is normalized internally. Distance is in world units.
    PIXIE_RUNTIME_API std::optional<CollisionHit3D> Raycast(const Ray3D& ray, double maxDistance) const;
    PIXIE_RUNTIME_API std::optional<CollisionHit3D> Raycast(const Ray3D& ray, double maxDistance, ColliderId3D ignore) const;

    /// Sweep and slide. Velocity is in world units per second. A valid starting capsule
    /// may touch geometry. Solve pre-existing overlaps before teleporting into occupied space.
    PIXIE_RUNTIME_API CapsuleMotion3D MoveCapsule(pxVec3 position, const Capsule3D& capsule,
                                                pxVec3 velocity, double deltaSeconds) const;
    /// Excludes a moving actor's own collider, or the platform currently carrying it.
    PIXIE_RUNTIME_API CapsuleMotion3D MoveCapsule(pxVec3 position, const Capsule3D& capsule,
                                                pxVec3 velocity, double deltaSeconds, ColliderId3D ignore) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pixie
