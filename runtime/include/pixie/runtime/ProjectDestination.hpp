#pragma once

#include "pixie/runtime/Export.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace pixie {

class World;

using DestinationId = std::uint64_t;
inline constexpr DestinationId kWorldDestination = 0;

enum class DestinationRequest { Queued, Busy, AlreadyActive, Unavailable };
enum class DestinationTransitionStatus { None, Pending, Completed, Refused };

struct DestinationTransition {
    DestinationTransitionStatus status = DestinationTransitionStatus::None;
    DestinationId requested = kWorldDestination;
    // Borrowed from this World until the next request or storage replacement.
    std::string_view diagnostic;
    std::uint64_t arrival = 0; // Project-owned arrival marker. Zero leaves the normal spawn in place.
};

PIXIE_RUNTIME_API DestinationId ActiveDestination(const World& world);
PIXIE_RUNTIME_API DestinationTransition LatestDestinationTransition(const World& world);
// Call during a live opted-in simulation step, on the session owner thread.
PIXIE_RUNTIME_API DestinationRequest RequestDestination(World& world, DestinationId id);
PIXIE_RUNTIME_API DestinationRequest RequestDestination(World& world, DestinationId id, std::uint64_t arrival);

/// Replaces the game data for a pending ordinary destination request during a live step.
/// The destination can borrow the last supplied data during its Project::Build.
PIXIE_RUNTIME_API bool SetDestinationHandoff(World& world, std::string payload);
PIXIE_RUNTIME_API std::optional<std::string_view> DestinationHandoff(const World& world);

// Declare outgoing scene connections from Project::Build. An explicit empty list
// disables preloading for this World. Projects that omit it keep catalog neighbors.
PIXIE_RUNTIME_API void SetDestinationPreloadTargets(World& world, std::span<const DestinationId> targets);

} // namespace pixie
