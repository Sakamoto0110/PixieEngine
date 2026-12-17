#include "Room.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

namespace projection_room {

bool Room::VerifySimulation() {
    constexpr double dt = 1.0 / 60.0;
    const auto simulate = [](Room& room, int steps, pxVec3 movement = pxVec3(0.0)) {
        for (int step = 0; step < steps; ++step) room.Step(movement, dt);
    };
    const auto stand = [](Room& room, pxVec3 position) {
        room.player_ = {position, 0, true};
    };
    const auto click = [](Room& room, std::size_t console) {
        const auto position = room.blocks_[room.consoles_[console].block].transform.position;
        return room.Click({position + pxVec3(0, 5, 0), {0, -1, 0}}, false);
    };

    Room corridor(true);
    if (!corridor.IsValid()) return false;
    simulate(corridor, 160, {0, 0, -3.4});
    const bool door = corridor.Position().z < -3 && std::abs(corridor.Position().x) < 0.03;
    stand(corridor, {4.0, 0.80002, 1});
    simulate(corridor, 90, {0, 0, -3.4});
    const bool wall = corridor.Position().z > -1.0;

    Room stairs(true);
    stand(stairs, {-6.7, 0.80002, -1.84});
    simulate(stairs, 116, {0, 0, -2.55});
    const auto top = stairs.Position();
    const bool climbed = stairs.Position().y > 2.18 && stairs.Position().z < -5.65 && stairs.player_.grounded;
    simulate(stairs, 113, {0, 0, 2.55});
    const bool descended = stairs.Position().y < 0.84 && stairs.Position().z > -2.0;

    Room mechanisms(true);
    stand(mechanisms, {4.9, 0.80002, -3.50});
    mechanisms.Interact();
    const auto& lift = mechanisms.blocks_[mechanisms.platforms_[0].block];
    stand(mechanisms, lift.transform.position + pxVec3(0, lift.transform.scale.y + 0.80002, 0));
    simulate(mechanisms, 95);
    const bool raised = lift.transform.position.y > 1.65 && mechanisms.Position().y > 2.58;
    const bool clickDown = click(mechanisms, 0);
    simulate(mechanisms, 100);
    const bool lowered = clickDown && lift.transform.position.y < 0.04 && mechanisms.Position().y < 1.0;
    const bool secondLift = click(mechanisms, 2);
    const bool ramps = click(mechanisms, 4) && click(mechanisms, 5);
    simulate(mechanisms, 80);
    const auto& ramp = mechanisms.blocks_[mechanisms.platforms_[2].block];
    const auto ground = mechanisms.Collision().Raycast({{-6.5, 2, 2.70}, {0, -1, 0}}, 3);
    const bool mechanical = secondLift && ramps && mechanisms.platforms_[2].hinge.Angle() > 0.20 &&
        mechanisms.platforms_[3].hinge.Angle() < -0.20 &&
        mechanisms.blocks_[mechanisms.platforms_[1].block].transform.position.y > 1.22 &&
        ground && ground->collider == ramp.collider && ground->position.y > 0.40;

    Room cargo(true);
    stand(cargo, {2.0, 0.80002, 5.55});
    cargo.GrabOrDrop();
    const auto& heavy = cargo.blocks_[cargo.crates_[0].block];
    simulate(cargo, 32, {0, 0, 1.4});
    const bool dragged = cargo.held_ == 0 && heavy.transform.position.z > 4.75 && heavy.transform.position.y < 0.74;
    cargo.GrabOrDrop();
    stand(cargo, {0, 0.80002, 4.60});
    cargo.GrabOrDrop();
    simulate(cargo, 60);
    const auto& small = cargo.blocks_[cargo.crates_[1].block];
    const bool pickedUp = cargo.held_ == 1 && small.transform.position.y > 0.80;
    cargo.GrabOrDrop();
    simulate(cargo, 65);
    const bool dropped = !cargo.held_ && std::abs(small.transform.position.y - 0.3) < 0.02;

    Room effects(true);
    effects.AimArm(true, Forward(3.10, 0.55));
    simulate(effects, 40);
    const bool independent = std::abs(effects.arms_[0].yaw.Angle() - kShoulderYawLimit) < 1e-9 &&
        std::abs(effects.arms_[1].yaw.Angle()) < 1e-9;
    effects.SetFacing(0.76);
    const auto target = effects.blocks_[effects.target_].transform.position;
    for (int step = 0; step < 50; ++step) {
        effects.AimArm(false, target - effects.Pose(false, effects.Position()).wrist);
        effects.Step(pxVec3(0), dt);
    }
    const auto beforeShot = effects.effects_.size();
    effects.Fire();
    const auto afterShot = effects.effects_.size();
    const auto muzzle = effects.Pose(false, effects.Position());
    const auto expectedMuzzle = muzzle.wrist + muzzle.forward * kRifleMuzzle;
    const auto smoke = std::count_if(effects.effects_.begin() + static_cast<std::ptrdiff_t>(beforeShot),
        effects.effects_.end(), [&](const TimedParticle& effect) {
            return !effect.visual.additive && effect.visual.emission == 0 && effect.visual.lightRadius == 0 &&
                effect.visual.streak == pxVec3(0) &&
                glm::length(effect.visual.position - expectedMuzzle) < 0.06;
        });
    effects.Fire();
    const bool singleShot = effects.Hits() == 1 && effects.effects_.size() == afterShot;
    simulate(effects, 13);
    effects.Fire();
    const bool hitscan = singleShot && smoke == 3 && effects.Hits() == 2;
    Room bounce(true);
    const auto plate = bounce.blocks_[bounce.deflector_].transform.position;
    for (int step = 0; step < 50; ++step) {
        bounce.AimArm(false, plate - bounce.Pose(false, bounce.Position()).wrist);
        bounce.Step(pxVec3(0), dt);
    }
    const auto beforeBounce = bounce.effects_.size();
    bounce.Fire();
    const auto impactSparks = std::count_if(bounce.effects_.begin() + static_cast<std::ptrdiff_t>(beforeBounce),
        bounce.effects_.end(), [](const TimedParticle& effect) {
            const auto color = effect.visual.color;
            return effect.visual.additive && effect.visual.emission >= 3 && effect.visual.lightRadius > 0 &&
                effect.visual.lightIntensity > 0 && glm::length(effect.visual.streak) > 0.18 &&
                glm::dot(effect.visual.streak, effect.velocity) > 0 &&
                color.r > color.g && color.g > color.b * 4 && color.g < 0.25f;
        });
    const bool ricochet = bounce.Ricochets() == 1 && impactSparks == 2 * kImpactSparkCount;
    const bool switchedLight = click(effects, 7) && !effects.ParticleLightsOn();
    const bool switchedEmitter = click(effects, 6) && !effects.EmittersOn();
    simulate(effects, 100);
    const bool particles = switchedLight && switchedEmitter && effects.Particles().empty() &&
        click(effects, 8) && effects.EmittersOn();

    std::cout << "Door " << door << ", wall " << wall << ", climb " << climbed << ", descend " << descended
              << ", lift ride " << raised << ", lift button " << lowered << ", moving colliders " << mechanical
              << ", drag " << dragged << ", pickup " << pickedUp << ", drop " << dropped
              << ", independent joints " << independent << ", hitscan " << hitscan
              << ", ricochet " << ricochet << ", particle switches " << particles << '\n';
    if (!climbed || !descended) {
        std::cout << "Stair climb reached y=" << top.y << ", z=" << top.z << ". Final position " << stairs.Position().x << ", " << stairs.Position().y
                  << ", " << stairs.Position().z << '\n';
    }
    return door && wall && climbed && descended && raised && lowered && mechanical && dragged &&
        pickedUp && dropped && independent && hitscan && ricochet && particles;
}

} // namespace projection_room
