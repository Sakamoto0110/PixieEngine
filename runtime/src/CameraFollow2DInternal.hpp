#pragma once

#include "pixie/runtime/Entity.hpp"

#include <pixie/pxPoint.hpp>

#include <optional>

namespace pixie::detail {

void AdvanceCameraFollows2D(World& world, double deltaSeconds);
std::optional<pxPoint> CameraFollowCenter2D(const World& world, entt::entity camera);

} // namespace pixie::detail
