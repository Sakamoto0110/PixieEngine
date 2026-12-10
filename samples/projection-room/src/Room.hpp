#pragma once

#include "pixie/render/3d/Mesh3D.hpp"
#include "pixie/render/3d/ParticleRenderer3D.hpp"
#include "pixie/runtime/AngularJoint3D.hpp"
#include "pixie/runtime/CharacterMotor3D.hpp"

#include <array>
#include <numbers>
#include <optional>
#include <random>
#include <string_view>
#include <vector>

namespace projection_room {

enum class Paint { Wall, Trim, Step, Deck, Lift, Ramp, Crate, SmallCrate, Control, Target, Deflector, Emitter, Glass };
enum class Action { LiftNorth, LiftSouth, TiltWest, TiltEast, Particles, ParticleLights };

struct Block {
    pixie::Transform3D transform;
    Paint paint;
    pixie::ColliderId3D collider;
};

struct Console {
    std::size_t block;
    Action action;
    std::string_view name;
};

struct ArmPose {
    pxVec3 shoulder;
    pxVec3 elbow;
    pxVec3 wrist;
    pxVec3 forward;
};

pxVec3 Forward(double yaw, double pitch = 0);
pxVec3 Right(double yaw);

inline constexpr double kShoulderYawLimit = 35.0 * std::numbers::pi / 180.0;
inline constexpr double kRifleMuzzle = 0.78;
inline constexpr unsigned kImpactSparkCount = 28;

class Room {
public:
    explicit Room(bool particleLights);
    bool IsValid() const;
    void Step(pxVec3 movement, double seconds);
    void SetFacing(double yaw);
    void AimArm(bool lampArm, pxVec3 direction);
    void TurnTowardAim(bool lampArm, double seconds);
    void AdjustLamp(double radians);
    void ToggleLamp() { lampOn_ = !lampOn_; }
    void ToggleParticleLights() { particleLights_ = !particleLights_; }
    void Interact();
    bool Click(const pixie::Ray3D& ray, bool nearbyOnly);
    void GrabOrDrop();
    void Fire();

    pxVec3 Position() const { return player_.position; }
    pxVec3 Eye() const { return player_.position + pxVec3(0, 0.66, 0); }
    double Facing() const { return facing_; }
    ArmPose Pose(bool lampArm, pxVec3 position) const;
    std::string_view Prompt() const;
    const std::vector<Block>& Blocks() const { return blocks_; }
    const std::vector<Console>& Consoles() const { return consoles_; }
    const std::vector<pixie::Particle3D>& Particles() const { return particles_; }
    const pixie::CollisionWorld3D& Collision() const { return collision_; }
    bool LampOn() const { return lampOn_; }
    bool ParticleLightsOn() const { return particleLights_; }
    bool EmittersOn() const { return emittersOn_; }
    bool ActionIsActive(Action action) const;
    bool IsHolding() const { return held_.has_value(); }
    unsigned Hits() const { return hits_; }
    unsigned Ricochets() const { return ricochets_; }

    static bool VerifySimulation();

private:
    struct Arm {
        pixie::AngularJoint3D yaw{-kShoulderYawLimit, kShoulderYawLimit, 16};
        pixie::AngularJoint3D pitch{-1.25, 1.25, 14};
        pixie::AngularJoint3D elbow{0, 1.70, 12};
        double worldYaw = 0;
        double worldPitch = 0;
    };
    struct Platform {
        std::size_t block;
        bool active = false;
        double lower;
        double upper;
        pixie::AngularJoint3D hinge{-0.23, 0.23, 0.80};
    };
    struct Crate {
        std::size_t block;
        bool portable;
        double fallSpeed = 0;
    };
    struct TimedParticle {
        pixie::Particle3D visual;
        pxVec3 velocity;
        float life;
        float maxLife;
        float opacity;
        float rise;
        float expansion;
        double streakSeconds = 0;
    };

    void Build();
    std::size_t AddBox(pxVec3 position, pxVec3 half, Paint paint);
    void AddConsole(pxVec3 position, Action action, std::string_view name);
    std::optional<std::size_t> NearbyConsole() const;
    void Activate(Action action);
    void UpdateArms(double seconds);
    void MovePlatforms(double seconds);
    bool MovePlatform(Platform& platform, const pixie::Transform3D& transform);
    void MoveCrates(double seconds);
    void MoveCrate(Crate& crate, pxVec3 velocity, double seconds);
    void AdvanceParticles(double seconds);
    void Burst(pxVec3 origin, pxVec3 direction, pxVec3f color, unsigned count, bool impact = false);
    void MuzzleSmoke(pxVec3 origin, pxVec3 direction);
    double Random();

    pixie::Mesh3D box_ = pixie::MakeBoxMesh3D({1, 1, 1});
    pixie::Mesh3D floor_ = pixie::MakePlaneMesh3D({10, 8});
    pixie::CollisionWorld3D collision_;
    std::shared_ptr<const pixie::PhysicsMaterial3D> glassSurface_ =
        std::make_shared<pixie::PhysicsMaterial3D>(pixie::PhysicsMaterial3D::Glass());
    std::vector<Block> blocks_;
    std::vector<Console> consoles_;
    std::vector<Crate> crates_;
    std::vector<Platform> platforms_;
    std::array<Arm, 2> arms_;
    pixie::CharacterMotor3D motor_{{0.26, 0.54, {0, 0}}, 14, 0.26};
    pixie::CharacterMotion3D player_{{0, 0.80002, 4.60}, 0, true};
    std::optional<std::size_t> held_;
    pxVec3 dragOffset_{0.0};
    std::size_t target_ = 0;
    std::size_t deflector_ = 0;
    unsigned hits_ = 0;
    unsigned ricochets_ = 0;
    double facing_ = 0;
    double spawnClock_ = 0;
    double shotCooldown_ = 0;
    bool lampOn_ = true;
    bool emittersOn_ = true;
    bool particleLights_;
    std::minstd_rand random_{42};
    std::vector<TimedParticle> effects_;
    std::vector<pixie::Particle3D> particles_;
};

inline constexpr std::array<pxVec3, 2> kEmitters{{{-1.90, 0.28, 1.50}, {2.75, 0.28, -4.70}}};

} // namespace projection_room
