#pragma once

#include "pixie/runtime/Export.hpp"

#include <cstdint>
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
};

PIXIE_RUNTIME_API DestinationId ActiveDestination(const World& world);
PIXIE_RUNTIME_API DestinationTransition LatestDestinationTransition(const World& world);
// Call during a live opted-in simulation step, on the session owner thread.
PIXIE_RUNTIME_API DestinationRequest RequestDestination(World& world, DestinationId id);

} // namespace pixie
