#include "Check.hpp"

#include "pixie/render/3d/Mesh3D.hpp"
#include "pixie/runtime/CameraFollow3D.hpp"
#include "pixie/runtime/CollisionWorld3D.hpp"

#include <cmath>

using namespace pixie;

TEST(Native3DCapsuleStopsAtATriangleWallAndSlidesAtHighSpeed) {
    CollisionWorld3D world;
    Transform3D transform;
    transform.position = {2, 1, 0};
    const auto wall = world.AddStaticMesh(MakeBoxMesh3D({0.25f, 1, 2}), transform, {0, 0});
    CHECK(wall != 0);
    const auto hit = world.Raycast({{0, 1, 0}, {2, 0, 0}}, 10);
    CHECK(hit && hit->collider == wall && std::abs(hit->distance - 1.75) < 1e-10 && hit->normal.x < -0.99);
    CHECK(!world.Raycast({{0, 1, 0}, {2, 0, 0}}, 1));

    const Capsule3D capsule{0.25, 0.4, {0, 0}};
    const auto motion = world.MoveCapsule({0, 0.8, 0}, capsule, {100, 0, 3}, 0.1);
    CHECK(motion.firstHit && motion.firstHit->collider == wall);
    CHECK(motion.position.x > 1.49 && motion.position.x < 1.5);
    CHECK(std::abs(motion.position.z - 0.3) < 1e-7 && std::abs(motion.velocity.x) < 1e-8);
    CHECK(!motion.grounded);
    CHECK(world.Remove(wall));
    CHECK(!world.Remove(wall));
    CHECK(world.MoveCapsule({0, 0.8, 0}, capsule, {100, 0, 3}, 0.1).position.x == 10);
}

TEST(Native3DPhysicsMaterialsChangeFrictionAndRestitutionAcrossTriangleSeams) {
    CollisionWorld3D world;
    const auto floor = MakePlaneMesh3D({20, 20});
    const Capsule3D capsule{0.25, 0.5, {1, 0}};
    CHECK(world.AddStaticMesh(floor, {}, {0, 0}) != 0);
    const auto sliding = world.MoveCapsule({-0.5, 2, 0}, capsule, {5, -10, 0}, 0.4);
    CHECK(sliding.grounded && sliding.position.y > 0.75 && sliding.position.y < 0.751);
    CHECK(std::abs(sliding.position.x - 1.5) < 1e-8 && std::abs(sliding.velocity.x - 5) < 1e-8);

    world.Clear();
    CHECK(world.AddStaticMesh(floor, {}, {1, 0.5}) != 0);
    const auto rough = world.MoveCapsule({-0.5, 2, 0}, capsule, {5, -10, 0}, 0.4);
    CHECK(rough.grounded && rough.firstHit && rough.firstHit->material.restitution == 0.5);
    CHECK(rough.position.y > 2 && std::abs(rough.velocity.y - 5) < 1e-8);
    CHECK(std::abs(rough.velocity.x) < 1e-8);
    CHECK(world.AddStaticMesh(floor, {}, {-1, 0}) == 0);
}

TEST(Native3DFollowUsesTheSharedHalfLifeAndKeepsAnOverheadPose) {
    Camera3D camera;
    CameraFollow3D follow;
    follow.smoothing.halfLifeSeconds = 0.2;
    camera.SetViewport({640, 480});
    CHECK(follow.Update(camera, {0, 0, 0}, 0));
    CHECK(follow.Update(camera, {10, 0, 0}, 0.2));
    CHECK(glm::length(camera.Position() - pxVec3(5, 8, 0)) < 1e-10);
    CHECK(follow.Update(camera, {10, 0, 0}, 0.2));
    CHECK(glm::length(camera.Position() - pxVec3(7.5, 8, 0)) < 1e-10);
    const auto ray = camera.ScreenRay({320, 240});
    CHECK(ray && glm::length(ray->direction - pxVec3(0, -1, 0)) < 1e-10);
    follow.Reset();
    CHECK(follow.Update(camera, {30, 0, 0}, 0));
    CHECK(camera.Position() == pxVec3(30, 8, 0));
}

TEST(Native3DSharedPhysicsMaterialUpdatesContactsWithoutReplacingGeometry) {
    CollisionWorld3D world;
    const auto plane = MakePlaneMesh3D({2, 2});
    Transform3D rightPose;
    rightPose.position = {5, 0, 0};
    const auto left = world.AddStaticMesh(plane, {}, {1, 0.1});
    const auto right = world.AddStaticMesh(plane, rightPose, {1, 0.2});
    auto surface = std::make_shared<PhysicsMaterial3D>(PhysicsMaterial3D{0, 0});
    CHECK(world.SetSharedMaterial(left, surface));
    CHECK(world.SetSharedMaterial(right, surface));
    CHECK(!world.SetSharedMaterial(0, surface));

    auto checkSurface = [&](double x, ColliderId3D id, double friction, double restitution) {
        const auto hit = world.Raycast({{x, 2, 0}, {0, -1, 0}}, 4);
        CHECK(hit && hit->collider == id && hit->material.friction == friction &&
              hit->material.restitution == restitution);
    };
    Capsule3D capsule{0.25, 0.5, {1, 0}};
    const auto slide = world.MoveCapsule({0, 2, 0}, capsule, {2, -10, 0}, 0.2);
    CHECK(slide.firstHit && slide.firstHit->collider == left && std::abs(slide.velocity.x - 2) < 1e-8);

    *surface = {1, 0.5};
    checkSurface(0, left, 1, 0.5);
    checkSurface(5, right, 1, 0.5);
    const auto bounce = world.MoveCapsule({5, 2, 0}, capsule, {2, -10, 0}, 0.2);
    CHECK(bounce.firstHit && bounce.firstHit->collider == right);
    CHECK(std::abs(bounce.velocity.x) < 1e-8 && std::abs(bounce.velocity.y - 5) < 1e-8);

    capsule.sharedMaterial = std::make_shared<PhysicsMaterial3D>(PhysicsMaterial3D{0, 0.8});
    const auto rebounce = world.MoveCapsule({0, 2, 0}, capsule, {2, -10, 0}, 0.2);
    CHECK(std::abs(rebounce.velocity.x - 2) < 1e-8 && std::abs(rebounce.velocity.y - 8) < 1e-8);
    rightPose.position.x = 7;
    CHECK(world.UpdateStaticMesh(right, plane, rightPose));
    CHECK(!world.SetSharedMaterial(right, std::make_shared<PhysicsMaterial3D>(PhysicsMaterial3D{-1, 0})));
    checkSurface(7, right, 1, 0.5);

    CHECK(world.SetSharedMaterial(left, {}));
    checkSurface(0, left, 1, 0.1);
    surface->restitution = 2;
    checkSurface(7, right, 1, 0.2);
}
