#pragma once

#include "FacilityLayout.hpp"
#include "pixie/runtime/CollisionWorld2D.hpp"

#include <algorithm>
#include <optional>

namespace pixie::facility {

inline constexpr double stableFuel = .75;
inline constexpr double fuelLifeInSeconds = 720;
inline constexpr double relayWindowInSeconds = 27;
inline constexpr std::size_t requiredCells = 6;

struct CargoPlacement {
    Room room;
    BodyMotion2D motion;
};

struct Run {
    std::array<std::optional<CargoPlacement>, cargoNames.size()> placed;
    std::array<bool, cargoNames.size()> installed{};
    std::array<bool, rooms.size()> visited{};
    std::array<bool, keyNames.size()> keys{};
    std::array<bool, 2> relays{};
    std::array<std::optional<std::size_t>, 4> items;
    std::optional<std::size_t> hand;
    std::size_t selected = 0;
    double fuel = 0;
    double canister = 0;
    double relayWindow = 0;
    bool foundGenerator = false;
    bool startedGenerator = false;
    bool flashlight = false;
    bool beam = false;
    bool restored = false;
    bool muted = false;

    bool HasPower() const { return fuel > 0 || restored; }
    bool LiftOnline() const { return fuel > stableFuel || restored; }
    bool Unstable() const { return fuel > 0 && fuel <= stableFuel && !restored; }
    bool RelaysOnline() const { return relays[0] && relays[1]; }

    std::size_t Cells() const { return std::ranges::count(installed, true); }
    int LiftLimit() const { return std::min(highestFloor, 1 + static_cast<int>(Cells() / 2)); }
    bool ReachedFloor(int floor) const {
        return std::ranges::any_of(liftStops, [&](Room stop) {
            return Info(stop).floor >= floor && visited[Index(stop)];
        });
    }

    void Update(double time) {
        if (!restored) fuel = std::max(0.0, fuel - time / fuelLifeInSeconds);
        if (RelaysOnline()) return;
        relayWindow = std::max(0.0, relayWindow - time);
        relays[0] = relayWindow > 0;
    }

    bool ActivateRelay(std::size_t relay) {
        if (!HasPower() || RelaysOnline()) return false;
        if (relay == 0) {
            relays[0] = true;
            relayWindow = relayWindowInSeconds;
        } else if (relays[0]) {
            relays[1] = true;
            relayWindow = 0;
        } else {
            return false;
        }
        return true;
    }

    bool Refuel() {
        if (hand != 0 || canister <= 0 || restored) return false;
        const double transferred = std::min(1 - fuel, canister);
        canister -= transferred;
        fuel += transferred;
        startedGenerator = fuel > 0;
        return transferred > 0;
    }

    bool MountCell() {
        if (!hand || *hand == 0 || installed[*hand] || Cells() >= requiredCells) return false;
        installed[*hand] = true;
        placed[*hand].reset();
        hand.reset();
        return true;
    }
};

} // namespace pixie::facility
