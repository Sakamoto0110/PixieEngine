#include "pixie/runtime/CollisionWorld3D.hpp"

#include "pixie/render/3d/Mesh3D.hpp"

#include <algorithm>
#include <utility>
#include <limits>
#include <vector>

namespace pixie {
namespace {

constexpr double kSkin = 1e-5;
constexpr double kApproachTolerance = 1e-12;

struct Bounds {
    pxVec3 minimum{std::numeric_limits<double>::infinity()};
    pxVec3 maximum{-std::numeric_limits<double>::infinity()};

    void Include(pxVec3 point) {
        minimum = glm::min(minimum, point);
        maximum = glm::max(maximum, point);
    }

    bool Overlaps(const Bounds& other) const {
        return glm::all(glm::lessThanEqual(minimum, other.maximum)) &&
               glm::all(glm::greaterThanEqual(maximum, other.minimum));
    }
};

struct Triangle {
    pxVec3 a, b, c;
    pxVec3 normal;
    Bounds bounds;
};

struct Collider {
    ColliderId3D id;
    PhysicsMaterial3D material;
    std::shared_ptr<const PhysicsMaterial3D> sharedMaterial;
    std::vector<Triangle> triangles;
    Bounds bounds;
};

PhysicsMaterial3D ResolveMaterial(const PhysicsMaterial3D& local,
                                 const std::shared_ptr<const PhysicsMaterial3D>& shared) {
    return shared && shared->IsValid() ? *shared : local;
}

struct ClosestPair {
    pxVec3 capsulePoint;
    pxVec3 trianglePoint;
    double distance2;
};

ClosestPair Pair(pxVec3 axis, pxVec3 surface) {
    const auto separation = axis - surface;
    return {axis, surface, glm::dot(separation, separation)};
}

pxVec3 ClosestOnTriangle(pxVec3 point, const Triangle& triangle) {
    // Find the Voronoi region containing the closest point.
    const auto ab = triangle.b - triangle.a;
    const auto ac = triangle.c - triangle.a;
    const auto ap = point - triangle.a;
    const double d1 = glm::dot(ab, ap);
    const double d2 = glm::dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return triangle.a;

    const auto bp = point - triangle.b;
    const double d3 = glm::dot(ab, bp);
    const double d4 = glm::dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return triangle.b;

    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return triangle.a + ab * (d1 / (d1 - d3));

    const auto cp = point - triangle.c;
    const double d5 = glm::dot(ab, cp);
    const double d6 = glm::dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return triangle.c;

    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return triangle.a + ac * (d2 / (d2 - d6));

    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 >= d3 && d5 >= d6) {
        return triangle.b + (triangle.c - triangle.b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    }
    const double inverse = 1.0 / (va + vb + vc);
    return triangle.a + ab * (vb * inverse) + ac * (vc * inverse);
}

ClosestPair ClosestSegments(pxVec3 start, pxVec3 end, pxVec3 edgeStart, pxVec3 edgeEnd) {
    const auto axis = end - start;
    const auto edge = edgeEnd - edgeStart;
    const auto difference = start - edgeStart;
    const double a = glm::dot(axis, axis);
    const double e = glm::dot(edge, edge);
    const double f = glm::dot(edge, difference);
    if (a == 0) return Pair(start, edgeStart + edge * std::clamp(f / e, 0.0, 1.0));

    const double b = glm::dot(axis, edge);
    const double c = glm::dot(axis, difference);
    const double denominator = a * e - b * b;
    double axisFraction = denominator > 0 ? std::clamp((b * f - c * e) / denominator, 0.0, 1.0) : 0;
    const double edgeFraction = (b * axisFraction + f) / e;
    if (edgeFraction < 0) axisFraction = std::clamp(-c / a, 0.0, 1.0);
    if (edgeFraction > 1) axisFraction = std::clamp((b - c) / a, 0.0, 1.0);
    return Pair(start + axis * axisFraction, edgeStart + edge * std::clamp(edgeFraction, 0.0, 1.0));
}

std::optional<double> RayTriangle(pxVec3 origin, pxVec3 direction, double limit, const Triangle& triangle) {
    const auto ab = triangle.b - triangle.a;
    const auto ac = triangle.c - triangle.a;
    const auto cross = glm::cross(direction, ac);
    const double determinant = glm::dot(ab, cross);
    if (determinant == 0) return std::nullopt;
    const auto relative = origin - triangle.a;
    const auto second = glm::cross(relative, ab);
    const double u = glm::dot(relative, cross) / determinant;
    const double v = glm::dot(direction, second) / determinant;
    if (u < 0 || v < 0 || u + v > 1) return std::nullopt;
    const double time = glm::dot(ac, second) / determinant;
    return time >= 0 && time <= limit ? std::optional(time) : std::nullopt;
}

ClosestPair ClosestToCapsuleAxis(pxVec3 center, double halfSegment, const Triangle& triangle) {
    const pxVec3 top = center + pxVec3(0, halfSegment, 0);
    if (halfSegment == 0) return Pair(top, ClosestOnTriangle(top, triangle));

    const pxVec3 bottom = center - pxVec3(0, halfSegment, 0);
    if (const auto depth = RayTriangle(bottom, {0, 1, 0}, halfSegment * 2, triangle)) {
        const auto intersection = bottom + pxVec3(0, *depth, 0);
        return Pair(intersection, intersection);
    }
    auto closest = Pair(top, ClosestOnTriangle(top, triangle));
    const auto takeCloser = [&](const ClosestPair& pair) {
        if (pair.distance2 < closest.distance2) closest = pair;
    };
    takeCloser(Pair(bottom, ClosestOnTriangle(bottom, triangle)));
    takeCloser(ClosestSegments(bottom, top, triangle.a, triangle.b));
    takeCloser(ClosestSegments(bottom, top, triangle.b, triangle.c));
    takeCloser(ClosestSegments(bottom, top, triangle.c, triangle.a));
    return closest;
}

struct Impact {
    double fraction;
    pxVec3 point;
    pxVec3 normal;
};

std::optional<Impact> SweepTriangle(pxVec3 start, pxVec3 displacement, const Capsule3D& capsule,
                                    double limit, const Triangle& triangle) {
    const double radius = capsule.radius + kSkin;
    double fraction = 0;
    for (int iteration = 0; iteration < 32; ++iteration) {
        const auto center = start + displacement * fraction;
        const auto closest = ClosestToCapsuleAxis(center, capsule.halfSegment, triangle);
        const double distance = std::sqrt(closest.distance2);
        auto normal = triangle.normal;
        if (distance > kApproachTolerance) {
            normal = (closest.capsulePoint - closest.trianglePoint) / distance;
        } else if (glm::dot(center - triangle.a, normal) < 0) {
            normal = -normal;
        }
        const double approach = -glm::dot(displacement, normal);
        // Distance to one convex triangle cannot begin decreasing after it stops decreasing.
        if (approach <= kApproachTolerance) return std::nullopt;
        if (distance <= radius + kApproachTolerance) return Impact{fraction, closest.trianglePoint, normal};
        const double next = fraction + (distance - radius) / approach;
        if (next > limit) return std::nullopt;
        if (next <= fraction) return Impact{fraction, closest.trianglePoint, normal};
        if (iteration == 31) return Impact{fraction, closest.trianglePoint, normal};
        fraction = next;
    }
    return std::nullopt;
}

Bounds SweptBounds(pxVec3 start, pxVec3 end, pxVec3 extent) {
    return {glm::min(start, end) - extent, glm::max(start, end) + extent};
}

pxVec3 Respond(pxVec3 velocity, pxVec3 normal, PhysicsMaterial3D body, PhysicsMaterial3D surface) {
    const double speedIntoSurface = std::max(0.0, -glm::dot(velocity, normal));
    const double bounce = std::max(body.restitution, surface.restitution);
    const double friction = std::sqrt(body.friction) * std::sqrt(surface.friction);
    const auto tangent = velocity + normal * speedIntoSurface;
    const double tangentSpeed = glm::length(tangent);
    const double frictionImpulse = friction * (1 + bounce) * speedIntoSurface;
    const double tangentScale = tangentSpeed > 0 ? std::max(0.0, 1 - frictionImpulse / tangentSpeed) : 0.0;
    return tangent * tangentScale + normal * (bounce * speedIntoSurface);
}

} // namespace

struct CollisionWorld3D::Impl {
    std::vector<Collider> colliders;
    ColliderId3D next = 1;
};

CollisionWorld3D::CollisionWorld3D() : impl_(std::make_unique<Impl>()) {}
CollisionWorld3D::~CollisionWorld3D() = default;

namespace {

std::optional<Collider> MakeCollider(ColliderId3D id, const Mesh3D& mesh, const Transform3D& transform,
                                     PhysicsMaterial3D material) {
    if (!mesh.IsValid() || !transform.IsValid() || !material.IsValid()) return std::nullopt;
    const auto matrix = transform.Matrix();
    Collider collider{id, material, {}, {}, {}};
    collider.triangles.reserve(mesh.triangles.size());
    for (const auto& face : mesh.triangles) {
        const auto vertex = [&](std::uint32_t index) {
            return pxVec3(matrix * pxVec4(pxVec3(mesh.vertices[index].position), 1));
        };
        Triangle triangle{vertex(face.a), vertex(face.b), vertex(face.c), pxVec3(0), {}};
        const auto normal = glm::cross(triangle.b - triangle.a, triangle.c - triangle.a);
        const double length = glm::length(normal);
        if (!IsFinite3D(triangle.a) || !IsFinite3D(triangle.b) || !IsFinite3D(triangle.c) ||
            !std::isfinite(length) || length <= 0) return std::nullopt;
        triangle.normal = normal / length;
        triangle.bounds.Include(triangle.a);
        triangle.bounds.Include(triangle.b);
        triangle.bounds.Include(triangle.c);
        collider.bounds.Include(triangle.bounds.minimum);
        collider.bounds.Include(triangle.bounds.maximum);
        collider.triangles.push_back(triangle);
    }
    return collider;
}

} // namespace

ColliderId3D CollisionWorld3D::AddStaticMesh(const Mesh3D& mesh, const Transform3D& transform,
                                            PhysicsMaterial3D material) {
    if (impl_->next == 0) return 0;
    auto collider = MakeCollider(impl_->next, mesh, transform, material);
    if (!collider) return 0;
    impl_->colliders.push_back(std::move(*collider));
    return impl_->next++;
}

bool CollisionWorld3D::UpdateStaticMesh(ColliderId3D id, const Mesh3D& mesh, const Transform3D& transform) {
    const auto collider = std::find_if(impl_->colliders.begin(), impl_->colliders.end(),
        [id](const Collider& item) { return item.id == id; });
    if (collider == impl_->colliders.end()) return false;
    auto updated = MakeCollider(id, mesh, transform, collider->material);
    if (!updated) return false;
    updated->sharedMaterial = std::move(collider->sharedMaterial);
    *collider = std::move(*updated);
    return true;
}

bool CollisionWorld3D::SetSharedMaterial(ColliderId3D id, std::shared_ptr<const PhysicsMaterial3D> material) {
    if (material && !material->IsValid()) return false;
    const auto collider = std::find_if(impl_->colliders.begin(), impl_->colliders.end(),
        [id](const Collider& item) { return item.id == id; });
    if (collider == impl_->colliders.end()) return false;
    collider->sharedMaterial = std::move(material);
    return true;
}

bool CollisionWorld3D::Remove(ColliderId3D collider) {
    return std::erase_if(impl_->colliders, [collider](const Collider& item) { return item.id == collider; }) != 0;
}

void CollisionWorld3D::Clear() { impl_->colliders.clear(); }

std::optional<CollisionHit3D> CollisionWorld3D::Raycast(const Ray3D& ray, double maxDistance) const {
    return Raycast(ray, maxDistance, 0);
}

std::optional<CollisionHit3D> CollisionWorld3D::Raycast(const Ray3D& ray, double maxDistance, ColliderId3D ignore) const {
    const double directionLength = glm::length(ray.direction);
    if (!IsFinite3D(ray.origin) || !std::isfinite(directionLength) || directionLength <= 0 ||
        !std::isfinite(maxDistance) || maxDistance <= 0) return std::nullopt;
    const auto direction = ray.direction / directionLength;
    const auto bounds = SweptBounds(ray.origin, ray.origin + direction * maxDistance, pxVec3(0));
    std::optional<CollisionHit3D> result;
    for (const auto& collider : impl_->colliders) {
        if (collider.id == ignore || !bounds.Overlaps(collider.bounds)) continue;
        for (std::size_t index = 0; index < collider.triangles.size(); ++index) {
            const auto& triangle = collider.triangles[index];
            if (!bounds.Overlaps(triangle.bounds)) continue;
            const auto distance = RayTriangle(ray.origin, direction, maxDistance, triangle);
            if (!distance || (result && *distance >= result->distance)) continue;
            const auto normal = glm::dot(triangle.normal, direction) > 0 ? -triangle.normal : triangle.normal;
            result = CollisionHit3D{collider.id, index, ray.origin + direction * *distance, normal,
                                    ResolveMaterial(collider.material, collider.sharedMaterial), *distance};
            maxDistance = *distance;
        }
    }
    return result;
}

CapsuleMotion3D CollisionWorld3D::MoveCapsule(pxVec3 position, const Capsule3D& capsule,
                                              pxVec3 velocity, double deltaSeconds) const {
    return MoveCapsule(position, capsule, velocity, deltaSeconds, 0);
}

CapsuleMotion3D CollisionWorld3D::MoveCapsule(pxVec3 position, const Capsule3D& capsule,
                                              pxVec3 velocity, double deltaSeconds, ColliderId3D ignore) const {
    CapsuleMotion3D result{position, velocity, {}, false};
    const auto material = ResolveMaterial(capsule.material, capsule.sharedMaterial);
    if (!IsFinite3D(position) || !IsFinite3D(velocity) || !std::isfinite(deltaSeconds) || deltaSeconds <= 0 ||
        !std::isfinite(capsule.radius) || capsule.radius <= 0 || !std::isfinite(capsule.halfSegment) ||
        capsule.halfSegment < 0 || !material.IsValid()) return result;

    const pxVec3 extent = pxVec3(capsule.radius + kSkin) + pxVec3(0, capsule.halfSegment, 0);
    double remaining = deltaSeconds;
    for (int iteration = 0; iteration < 8 && remaining > 0; ++iteration) {
        const auto displacement = result.velocity * remaining;
        const auto endpoint = result.position + displacement;
        if (!IsFinite3D(endpoint) || glm::dot(displacement, displacement) < kApproachTolerance * kApproachTolerance) break;
        const auto bounds = SweptBounds(result.position, endpoint, extent);
        std::optional<CollisionHit3D> hit;
        double fraction = 1;
        for (const auto& collider : impl_->colliders) {
            if (collider.id == ignore || !bounds.Overlaps(collider.bounds)) continue;
            for (std::size_t index = 0; index < collider.triangles.size(); ++index) {
                const auto& triangle = collider.triangles[index];
                if (!bounds.Overlaps(triangle.bounds)) continue;
                const auto impact = SweepTriangle(result.position, displacement, capsule, fraction, triangle);
                if (!impact || (hit && impact->fraction >= fraction)) continue;
                fraction = impact->fraction;
                hit = CollisionHit3D{collider.id, index, impact->point, impact->normal,
                                     ResolveMaterial(collider.material, collider.sharedMaterial),
                                     glm::length(displacement) * fraction};
            }
        }
        result.position += displacement * fraction;
        if (!hit) break;

        if (!result.firstHit) result.firstHit = hit;
        result.grounded = result.grounded || hit->normal.y > 0.5;
        result.velocity = Respond(result.velocity, hit->normal, material, hit->material);
        remaining *= 1 - fraction;
    }
    return result;
}

} // namespace pixie
