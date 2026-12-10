#include "Room.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

namespace projection_room {
namespace {

using namespace pixie;

constexpr pxVec3 kUp(0, 1, 0);
constexpr pxVec3 kDown(0, -1, 0);
constexpr double kReach = 1.9;

double Approach(double value, double goal, double limit) {
    return value + std::clamp(goal - value, -limit, limit);
}

Capsule3D CrateCapsule(const Block& block) {
    const auto half = block.transform.scale;
    const double radius = std::hypot(half.x, half.z);
    return {radius, std::max(0.0, half.y - radius), {0.0, 0.0}};
}

bool NearSupport(const CollisionWorld3D& world, pxVec3 foot, ColliderId3D support, ColliderId3D own = 0) {
    const auto result = world.Raycast({foot + kUp * 0.09, kDown}, 0.18, own);
    return result && result->collider == support && result->normal.y > 0.5;
}

} // namespace

pxVec3 Forward(double yaw, double pitch) {
    const double level = std::cos(pitch);
    return {std::sin(yaw) * level, std::sin(pitch), -std::cos(yaw) * level};
}

pxVec3 Right(double yaw) { return {std::cos(yaw), 0, std::sin(yaw)}; }

Room::Room(bool particleLights) : particleLights_(particleLights) {
    Build();
    for (int index = 0; index < 80; ++index) AdvanceParticles(1.0 / 60);
}

std::size_t Room::AddBox(pxVec3 position, pxVec3 half, Paint paint) {
    Transform3D transform;
    transform.position = position;
    transform.scale = half;
    auto collider = collision_.AddStaticMesh(box_, transform, {0.45, 0});
    if (paint == Paint::Glass && !collision_.SetSharedMaterial(collider, glassSurface_)) {
        collision_.Remove(collider);
        collider = 0;
    }
    blocks_.push_back({transform, paint, collider});
    return blocks_.size() - 1;
}

void Room::AddConsole(pxVec3 position, Action action, std::string_view name) {
    const auto cap = AddBox(position, {0.22, 0.13, 0.22}, Paint::Control);
    AddBox(position - kUp * 0.47, {0.18, 0.34, 0.18}, Paint::Trim);
    consoles_.push_back({cap, action, name});
}

void Room::Build() {
    collision_.AddStaticMesh(floor_);
    AddBox({-10, 1.15, 0}, {0.20, 1.15, 8}, Paint::Wall);
    AddBox({10, 1.15, 0}, {0.20, 1.15, 8}, Paint::Wall);
    AddBox({0, 1.15, -8}, {10, 1.15, 0.20}, Paint::Wall);
    AddBox({0, 0.55, 8}, {10, 0.55, 0.20}, Paint::Wall);
    AddBox({-5.82, 1, -1.35}, {4.18, 1, 0.18}, Paint::Wall);
    AddBox({5.82, 1, -1.35}, {4.18, 1, 0.18}, Paint::Wall);
    AddBox({-1.80, 1.10, -1.35}, {0.11, 1.10, 0.27}, Paint::Trim);
    AddBox({1.80, 1.10, -1.35}, {0.11, 1.10, 0.27}, Paint::Trim);
    AddBox({-3.10, 2.43, -1.35}, {1.12, 0.43, 0.055}, Paint::Glass);
    AddBox({3.10, 2.43, -1.35}, {1.12, 0.43, 0.055}, Paint::Glass);

    // The staircase leads up from the north half into the west mezzanine.
    for (int step = 0; step < 8; ++step) {
        const double height = 0.18 * (step + 1);
        AddBox({-6.70, height * 0.5, -2.35 - 0.44 * step}, {1.16, height * 0.5, 0.22}, Paint::Step);
    }
    AddBox({-6.70, 1.31, -6.80}, {2.24, 0.13, 1.15}, Paint::Deck);

    platforms_.push_back({AddBox({6.60, 0.03, -4.65}, {1.24, 0.12, 1.24}, Paint::Lift), false, 0.03, 1.68});
    AddBox({6.60, 1.67, -6.88}, {1.75, 0.13, 1.0}, Paint::Deck);
    AddConsole({4.84, 0.81, -4.40}, Action::LiftNorth, "North lift");
    AddConsole({6.0, 2.61, -7.35}, Action::LiftNorth, "North lift");

    platforms_.push_back({AddBox({7.05, 0.03, 4.75}, {1.20, 0.12, 1.05}, Paint::Lift), false, 0.03, 1.25});
    AddBox({8.99, 1.24, 4.75}, {0.74, 0.13, 1.05}, Paint::Deck);
    AddConsole({6.5, 0.81, 6.42}, Action::LiftSouth, "South lift");
    AddConsole({9.27, 2.18, 5.18}, Action::LiftSouth, "South lift");

    platforms_.push_back({AddBox({-6.50, 0.13, 3.95}, {1.20, 0.085, 1.72}, Paint::Ramp), false, 0.0, 0.23});
    platforms_.push_back({AddBox({7.20, 0.13, -0.05}, {1.62, 0.085, 0.97}, Paint::Ramp), false, 0.0, -0.23});
    AddConsole({-4.72, 0.81, 4.61}, Action::TiltWest, "West tilt deck");
    AddConsole({5.01, 0.81, 0.54}, Action::TiltEast, "East tilt deck");

    AddBox({-3.1, 0.76, -3.36}, {0.62, 0.76, 0.56}, Paint::Crate);
    AddBox({3.30, 0.75, -6.25}, {0.56, 0.75, 0.68}, Paint::Crate);
    AddBox({-4.30, 0.94, 1.78}, {0.68, 0.94, 0.67}, Paint::Crate);
    crates_.push_back({AddBox({2.00, 0.71002, 4.20}, {0.48, 0.71, 0.48}, Paint::Crate), false});
    crates_.push_back({AddBox({-1.15, 0.30002, 5.25}, {0.20, 0.30, 0.20}, Paint::SmallCrate), true});
    crates_.push_back({AddBox({2.45, 0.30002, -3.40}, {0.20, 0.30, 0.20}, Paint::SmallCrate), true});

    for (const auto& emitter : kEmitters) {
        AddBox({emitter.x, 0.115, emitter.z}, {0.30, 0.115, 0.30}, Paint::Emitter);
    }
    AddConsole({-1.42, 0.81, 3.05}, Action::Particles, "Particle emitters");
    AddConsole({1.42, 0.81, 3.02}, Action::ParticleLights, "Particle lighting");
    AddConsole({3.45, 0.81, -4.45}, Action::Particles, "Particle emitters");
    AddBox({3.8, 0.48, 0.80}, {0.18, 0.48, 0.18}, Paint::Trim);
    target_ = AddBox({3.8, 1.34, 0.80}, {0.48, 0.40, 0.12}, Paint::Target);
    deflector_ = AddBox({1.12, 0.81, 1.43}, {0.45, 0.81, 0.45}, Paint::Deflector);
    auto& reflector = blocks_[deflector_];
    reflector.transform.rotation = glm::angleAxis(0.52, kUp);
    if (!collision_.UpdateStaticMesh(reflector.collider, box_, reflector.transform)) reflector.collider = 0;
}

bool Room::IsValid() const {
    return floor_.IsValid() && std::ranges::all_of(blocks_, [](const Block& block) { return block.collider != 0; });
}

void Room::SetFacing(double yaw) {
    if (std::isfinite(yaw)) facing_ = std::remainder(yaw, 2 * std::numbers::pi);
}

void Room::AimArm(bool lampArm, pxVec3 direction) {
    if (!IsFinite3D(direction) || glm::length(direction) <= 1e-6) return;
    auto& arm = arms_[lampArm ? 0 : 1];
    arm.worldYaw = std::atan2(direction.x, -direction.z);
    arm.worldPitch = std::atan2(direction.y, std::hypot(direction.x, direction.z));
}

void Room::TurnTowardAim(bool lampArm, double seconds) {
    const auto& arm = arms_[lampArm ? 0 : 1];
    const double relative = std::remainder(arm.worldYaw - facing_, 2 * std::numbers::pi);
    const double excess = relative - std::clamp(relative, -kShoulderYawLimit, kShoulderYawLimit);
    SetFacing(facing_ + std::clamp(excess, -4.5 * seconds, 4.5 * seconds));
}

void Room::AdjustLamp(double radians) {
    auto& arm = arms_[0];
    const auto relative = std::remainder(arm.worldYaw - facing_, 2 * std::numbers::pi);
    arm.yaw.SetTarget(relative + radians);
    arm.worldYaw = facing_ + arm.yaw.Target();
}

ArmPose Room::Pose(bool lampArm, pxVec3 position) const {
    const auto& arm = arms_[lampArm ? 0 : 1];
    const double side = lampArm ? -1.0 : 1.0;
    const auto shoulder = position + kUp * 0.40 + Right(facing_) * (0.30 * side);
    const auto direction = Forward(facing_ + arm.yaw.Angle(), arm.pitch.Angle());
    const auto upper = Forward(facing_ + arm.yaw.Angle(), arm.pitch.Angle() - arm.elbow.Angle());
    const auto elbow = shoulder + upper * 0.29;
    return {shoulder, elbow, elbow + direction * 0.28, direction};
}

void Room::UpdateArms(double seconds) {
    for (std::size_t index = 0; index < arms_.size(); ++index) {
        auto& arm = arms_[index];
        double yaw = std::remainder(arm.worldYaw - facing_, 2 * std::numbers::pi);
        double pitch = arm.worldPitch;
        double bend = index == 0 ? 0.22 : 0.12;
        if (index == 1 && held_) {
            const auto& crate = crates_[*held_];
            if (crate.portable) {
                yaw = 0.22;
                pitch = -0.18;
                bend = 0.64;
            } else {
                const auto direction = blocks_[crate.block].transform.position - Pose(false, player_.position).shoulder;
                yaw = std::remainder(std::atan2(direction.x, -direction.z) - facing_, 2 * std::numbers::pi);
                pitch = std::atan2(direction.y, std::hypot(direction.x, direction.z));
                bend = 0.25;
            }
        }
        arm.yaw.SetTarget(yaw);
        arm.pitch.SetTarget(pitch);
        arm.elbow.SetTarget(bend);
        arm.yaw.Step(seconds);
        arm.pitch.Step(seconds);
        arm.elbow.Step(seconds);
    }
}

std::optional<std::size_t> Room::NearbyConsole() const {
    double best = kReach;
    std::optional<std::size_t> result;
    for (std::size_t index = 0; index < consoles_.size(); ++index) {
        const auto position = blocks_[consoles_[index].block].transform.position;
        const auto displacement = position - player_.position;
        if (std::abs(displacement.y) > 0.85) continue;
        const double distance = glm::length(displacement);
        if (distance >= best || distance <= 0) continue;
        const auto hit = collision_.Raycast({player_.position, displacement}, distance + 0.01);
        if (!hit || hit->collider != blocks_[consoles_[index].block].collider) continue;
        best = distance;
        result = index;
    }
    return result;
}

std::string_view Room::Prompt() const {
    const auto console = NearbyConsole();
    return console ? consoles_[*console].name : std::string_view{};
}

void Room::Interact() {
    if (const auto index = NearbyConsole()) Activate(consoles_[*index].action);
}

bool Room::Click(const Ray3D& ray, bool nearbyOnly) {
    const auto hit = collision_.Raycast(ray, nearbyOnly ? 2.35 : 70.0);
    if (!hit) return false;
    for (const auto& console : consoles_) {
        if (blocks_[console.block].collider != hit->collider) continue;
        Activate(console.action);
        return true;
    }
    return false;
}

void Room::Activate(Action action) {
    switch (action) {
    case Action::Particles: emittersOn_ = !emittersOn_; break;
    case Action::ParticleLights: ToggleParticleLights(); break;
    default:
        auto& platform = platforms_[static_cast<std::size_t>(action)];
        platform.active = !platform.active;
        break;
    }
}

bool Room::ActionIsActive(Action action) const {
    if (action == Action::Particles) return emittersOn_;
    if (action == Action::ParticleLights) return particleLights_;
    return platforms_[static_cast<std::size_t>(action)].active;
}

bool Room::MovePlatform(Platform& platform, const Transform3D& transform) {
    auto& block = blocks_[platform.block];
    const auto inverse = glm::inverse(block.transform.Matrix());
    const auto matrix = transform.Matrix();
    const auto travel = [&](pxVec3 foot) { return pxVec3(matrix * inverse * pxVec4(foot, 1)) - foot; };

    auto actorPosition = player_.position;
    const double height = motor_.capsule.radius + motor_.capsule.halfSegment;
    if (NearSupport(collision_, player_.position - kUp * height, block.collider)) {
        const auto offset = travel(player_.position - kUp * height);
        const auto move = collision_.MoveCapsule(player_.position, motor_.capsule, offset, 1, block.collider);
        if (glm::length(move.position - (player_.position + offset)) > 0.003) return false;
        actorPosition = move.position;
    } else if (block.paint == Paint::Lift) {
        const auto local = player_.position - transform.position;
        if (std::abs(local.x) < transform.scale.x + motor_.capsule.radius &&
            std::abs(local.z) < transform.scale.z + motor_.capsule.radius &&
            std::abs(local.y) < transform.scale.y + height - 0.02) return false;
    }

    std::vector<std::pair<std::size_t, Transform3D>> riders;
    for (const auto& crate : crates_) {
        const auto& carried = blocks_[crate.block];
        const auto capsule = CrateCapsule(carried);
        const auto foot = carried.transform.position - kUp * (capsule.halfSegment + capsule.radius);
        if (!NearSupport(collision_, foot, block.collider, carried.collider)) continue;
        const auto offset = travel(foot);
        auto moved = carried.transform;
        moved.position += offset;
        // An ascending platform pushes from below. Resolve horizontal/ceiling obstruction before moving it.
        const auto sweep = collision_.MoveCapsule(carried.transform.position, capsule, offset, 1, carried.collider);
        if (glm::length(sweep.position - moved.position) > 0.004 && offset.y >= 0) return false;
        riders.emplace_back(crate.block, moved);
    }

    if (!collision_.UpdateStaticMesh(block.collider, box_, transform)) return false;
    block.transform = transform;
    player_.position = actorPosition;
    for (const auto& [index, moved] : riders) {
        auto& carried = blocks_[index];
        if (collision_.UpdateStaticMesh(carried.collider, box_, moved)) carried.transform = moved;
    }
    return true;
}

void Room::MovePlatforms(double seconds) {
    for (auto& platform : platforms_) {
        const auto& block = blocks_[platform.block];
        auto transform = block.transform;
        if (block.paint == Paint::Lift) {
            const double height = Approach(transform.position.y, platform.active ? platform.upper : platform.lower, 1.30 * seconds);
            if (height == transform.position.y) continue;
            transform.position.y = height;
            MovePlatform(platform, transform);
        } else {
            auto hinge = platform.hinge;
            hinge.SetTarget(platform.active ? platform.upper : platform.lower);
            hinge.Step(seconds);
            if (hinge.Angle() == platform.hinge.Angle()) continue;
            const auto axis = block.transform.scale.x < block.transform.scale.z ? pxVec3(1, 0, 0) : pxVec3(0, 0, 1);
            transform.rotation = glm::angleAxis(hinge.Angle(), axis);
            if (MovePlatform(platform, transform)) platform.hinge = hinge;
        }
    }
}

void Room::GrabOrDrop() {
    if (held_) {
        held_.reset();
        return;
    }
    double reach = 1.60;
    for (std::size_t index = 0; index < crates_.size(); ++index) {
        const auto& crate = crates_[index];
        const auto& block = blocks_[crate.block];
        const auto direction = block.transform.position - player_.position;
        const double distance = glm::length(direction);
        if (distance <= 0 || distance > reach || std::abs(direction.y) > 1.0) continue;
        const auto hit = collision_.Raycast({player_.position, direction}, distance + 0.01);
        if (!hit || hit->collider != block.collider) continue;
        reach = distance;
        held_ = index;
        dragOffset_ = direction;
    }
}

void Room::MoveCrate(Crate& crate, pxVec3 velocity, double seconds) {
    auto& block = blocks_[crate.block];
    auto transform = block.transform;
    const auto move = collision_.MoveCapsule(transform.position, CrateCapsule(block), velocity, seconds, block.collider);
    transform.position = move.position;
    if (move.grounded) crate.fallSpeed = 0;
    if (glm::length(transform.position - block.transform.position) > 1e-7 &&
        collision_.UpdateStaticMesh(block.collider, box_, transform)) block.transform = transform;
}

void Room::MoveCrates(double seconds) {
    for (std::size_t index = 0; index < crates_.size(); ++index) {
        auto& crate = crates_[index];
        const auto& block = blocks_[crate.block];
        if (held_ == index && crate.portable) {
            const auto arm = Pose(false, player_.position);
            const auto facing = Forward(facing_);
            const auto target = arm.wrist + facing * 0.44 + kUp * 0.04;
            const auto separation = target - block.transform.position;
            const double distance = glm::length(separation);
            if (distance > 0.001) MoveCrate(crate, separation * std::min(12.0, 5.0 / distance), seconds);
            crate.fallSpeed = 0;
        } else {
            pxVec3 velocity(0.0);
            if (held_ == index) {
                auto displacement = player_.position + dragOffset_ - block.transform.position;
                displacement.y = 0;
                const double distance = glm::length(displacement);
                if (distance > 2.8) held_.reset();
                else if (distance > 0.005) velocity = displacement * std::min(12.0, 4.0 / distance);
            }
            crate.fallSpeed = std::max(-9.0, crate.fallSpeed - 14 * seconds);
            velocity.y = crate.fallSpeed;
            MoveCrate(crate, velocity, seconds);
        }
    }
}

void Room::Step(pxVec3 movement, double seconds) {
    shotCooldown_ = std::max(0.0, shotCooldown_ - seconds);
    MovePlatforms(seconds);
    player_ = MoveCharacter3D(collision_, motor_, player_, movement, seconds);
    UpdateArms(seconds);
    MoveCrates(seconds);
    AdvanceParticles(seconds);
}

double Room::Random() {
    return std::generate_canonical<double, 24>(random_);
}

void Room::Burst(pxVec3 origin, pxVec3 direction, pxVec3f color, unsigned count, bool impact) {
    for (unsigned index = 0; index < count && effects_.size() < 280; ++index) {
        const pxVec3 spread(Random() - 0.5, Random() * 0.8, Random() - 0.5);
        const double speed = Random();
        const double lifetime = Random();
        const auto tangent = spread - direction * glm::dot(spread, direction);
        const auto velocity = impact
            ? direction * (3.8 + speed * 5.2) + tangent * 5.2
            : direction * (0.45 + speed * 1.6) + spread * 1.8;
        const auto life = static_cast<float>(impact ? 0.22 + lifetime * 0.34 : 0.27 + lifetime * 0.65);
        Particle3D visual;
        visual.position = origin + spread * (impact ? 0.07 : 0.14);
        const double size = Random();
        const double streakSeconds = impact ? 0.115 : 0.0;
        visual.color = {color, impact ? 0.98f : 0.82f};
        if (impact) visual.color.g += static_cast<float>(size) * 0.06f;
        visual.diameter = static_cast<float>(impact ? 0.026 + size * 0.019 : 0.08 + size * 0.07);
        visual.emission = impact ? 3.4f : 1.1f;
        visual.additive = true;
        visual.lightRadius = impact ? 2.25f : 1.65f;
        visual.lightIntensity = impact ? 0.9f : 0.48f;
        visual.streak = velocity * streakSeconds;
        effects_.push_back({visual, velocity, life, life, visual.color.a, -3.0f, 0.0f, streakSeconds});
    }
}

void Room::MuzzleSmoke(pxVec3 origin, pxVec3 direction) {
    for (int index = 0; index < 3 && effects_.size() < 280; ++index) {
        Particle3D visual;
        visual.position = origin + direction * (0.025 * index);
        visual.color = {0.61f, 0.66f, 0.70f, 0.20f};
        visual.diameter = 0.10f;
        const auto life = static_cast<float>(0.27 + 0.05 * index);
        const auto velocity = direction * (0.25 + 0.12 * index) + kUp * 0.16;
        effects_.push_back({visual, velocity, life, life, visual.color.a, 0.35f, 0.36f});
    }
}

void Room::AdvanceParticles(double seconds) {
    if (emittersOn_) {
        spawnClock_ += seconds;
        while (spawnClock_ >= 0.065) {
            spawnClock_ -= 0.065;
            Burst(kEmitters[0], kUp, {1.0f, 0.47f, 0.12f}, 4);
            Burst(kEmitters[1], kUp, {0.23f, 0.86f, 1.0f}, 3);
        }
    }
    particles_.clear();
    for (auto& effect : effects_) {
        effect.life -= static_cast<float>(seconds);
        if (effect.life <= 0) continue;
        effect.velocity.y += seconds * effect.rise;
        effect.visual.position += effect.velocity * seconds;
        if (effect.visual.position.y < 0.04) {
            effect.visual.position.y = 0.04;
            effect.velocity.y *= -0.22;
        }
        effect.visual.color.a = effect.opacity * effect.life / effect.maxLife;
        effect.visual.diameter += static_cast<float>(seconds) * effect.expansion;
        effect.visual.streak = effect.velocity * effect.streakSeconds;
        particles_.push_back(effect.visual);
    }
    std::erase_if(effects_, [](const TimedParticle& effect) { return effect.life <= 0; });
}

void Room::Fire() {
    if (held_ || shotCooldown_ > 0) return;
    shotCooldown_ = 0.18;
    const auto arm = Pose(false, player_.position);
    const auto muzzle = arm.wrist + arm.forward * kRifleMuzzle;
    const auto obstruction = collision_.Raycast({arm.shoulder, muzzle - arm.shoulder}, glm::length(muzzle - arm.shoulder));
    if (!obstruction) MuzzleSmoke(muzzle, arm.forward);

    auto direction = arm.forward;
    double remaining = 32.0;
    auto hit = obstruction ? obstruction : collision_.Raycast({muzzle, direction}, remaining);
    constexpr unsigned maxRicochets = 3;
    constexpr double clearance = 0.002;
    for (unsigned bounce = 0; hit; ++bounce) {
        const bool target = hit->collider == blocks_[target_].collider;
        if (target) ++hits_;
        Burst(hit->position + hit->normal * 0.035, hit->normal,
              {1.0f, 0.13f, 0.012f}, kImpactSparkCount, true);
        remaining -= hit->distance + clearance;
        if (hit->collider != blocks_[deflector_].collider || bounce == maxRicochets ||
            remaining <= clearance || glm::dot(direction, hit->normal) >= -1e-6) break;

        ++ricochets_;
        direction = glm::reflect(direction, hit->normal);
        const auto start = hit->position + hit->normal * clearance;
        hit = collision_.Raycast({start, direction}, remaining);
    }
}

} // namespace projection_room
