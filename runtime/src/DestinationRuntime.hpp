#pragma once

#include "pixie/runtime/ProjectDestination.hpp"

#include <optional>
#include <string>
#include <vector>

namespace pixie::detail {

struct DestinationRuntime {
    DestinationId active;
    DestinationTransitionStatus status = DestinationTransitionStatus::None;
    DestinationId requested = kWorldDestination;
    std::string diagnostic;
    bool acceptsRequests = false;
    std::uint64_t arrival = 0;
    std::optional<std::vector<DestinationId>> preloadTargets;
    std::optional<std::string> payload;
    bool restoringCheckpoint = false;
};

} // namespace pixie::detail
