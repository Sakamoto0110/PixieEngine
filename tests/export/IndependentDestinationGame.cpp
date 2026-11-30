#include "pixie/core/Log.hpp"
#include "pixie/runtime/PlayerExit.hpp"
#include "pixie/runtime/Project.hpp"
#include "pixie/runtime/ProjectDestination.hpp"
#include "pixie/runtime/Shape.hpp"
#include "pixie/runtime/Transform2D.hpp"
#include "pixie/runtime/World.hpp"

#include <filesystem>
#include <stdexcept>

namespace pixie {
namespace {

constexpr DestinationId kA = 0xa0;
constexpr DestinationId kB = 0xb0;
constexpr DestinationId kOptional = 0xc0;
constexpr DestinationId kUnknown = 0xd0;

// Deliberate game-owned progress. Each factory-created Project and World is independent.
unsigned stage = 0;

void Require(bool condition, const char* diagnostic) {
    if (!condition) throw std::runtime_error(diagnostic);
}

Entity Actor(World& world) {
    const auto shapes = world.Registry().view<const Shape>();
    Require(shapes.size() == 1, "the player can see more than one destination's actor");
    return world.Wrap(*shapes.begin());
}

void Queue(World& world, DestinationId id) {
    const auto before = ActiveDestination(world);
    Require(RequestDestination(world, id) == DestinationRequest::Queued, "destination request was not queued");
    Require(ActiveDestination(world) == before, "destination was published on the callback stack");
}

void Arrived(World& world, DestinationId expected) {
    const auto result = LatestDestinationTransition(world);
    Require(ActiveDestination(world) == expected && result.status == DestinationTransitionStatus::Completed &&
            result.requested == expected && world.Steps() == 0 && world.Elapsed() == 0,
            "destination did not commit with a fresh clock");
}

class RouteGame final : public Project {
public:
    std::string_view Name() const override { return "Independent destination export"; }
    void Build(World& world, Camera2D&) override {
        Require(!built_, "destination reused the prior Project instance");
        built_ = true;
        Require(RequestDestination(world, kA) == DestinationRequest::Unavailable, "candidate Build queued a request");
    }
    void BeforeStep(World& world, Camera2D&, const Input&) override {
        switch (stage++) {
        case 0:
            Require(ActiveDestination(world) == kWorldDestination, "Play did not start in World");
            Actor(world).Get<Transform2D>().position.x = 22;
            Queue(world, kA);
            break;
        case 1:
            Arrived(world, kA);
            Actor(world).Get<Transform2D>().position.x = 15;
            Queue(world, kUnknown);
            break;
        case 2: {
            const auto refusal = LatestDestinationTransition(world);
            Require(ActiveDestination(world) == kA && refusal.status == DestinationTransitionStatus::Refused &&
                    refusal.requested == kUnknown && refusal.diagnostic.find("unknown destination") != std::string_view::npos &&
                    world.Steps() == 1 && Actor(world).Get<Transform2D>().position.x == 15,
                    "unknown destination did not preserve the current clock and actor");
            LogInfo("independent export: unknown destination refused in A");
            Queue(world, kB);
            break;
        }
        case 3:
            Arrived(world, kB);
            if (std::filesystem::is_regular_file("try-invalid")) {
                Actor(world).Get<Transform2D>().position.x = 17;
                Queue(world, kOptional);
            } else {
                ++stage;
                Queue(world, kWorldDestination);
            }
            break;
        case 4: {
            const auto result = LatestDestinationTransition(world);
            Require(ActiveDestination(world) == kB && result.status == DestinationTransitionStatus::Refused &&
                    result.requested == kOptional && !result.diagnostic.empty() &&
                    world.Steps() == 1 && Actor(world).Get<Transform2D>().position.x == 17,
                    "invalid destination did not preserve the live state in B");
            LogInfo("independent export: invalid payload refused in B");
            Queue(world, kWorldDestination);
            break;
        }
        case 5:
            Arrived(world, kWorldDestination);
            Require(Actor(world).Get<Transform2D>().position == pxPoint(0, 0), "World did not reload from its saved payload");
            LogInfo("independent export: World route and saved-state return passed");
            RequestPlayerExit(world);
            break;
        default:
            break;
        }
    }

private:
    bool built_ = false;
};

} // namespace

std::unique_ptr<Project> CreateProject() {
    return std::make_unique<RouteGame>();
}

} // namespace pixie
