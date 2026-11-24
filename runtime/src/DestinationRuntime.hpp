#pragma once

#include "pixie/runtime/ProjectDestination.hpp"

#include <string>

namespace pixie::detail {

struct DestinationRuntime {
    DestinationId active;
    DestinationTransitionStatus status = DestinationTransitionStatus::None;
    DestinationId requested = kWorldDestination;
    std::string diagnostic;
    bool acceptsRequests = false;
};

} // namespace pixie::detail
