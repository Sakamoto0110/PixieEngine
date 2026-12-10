#pragma once

#include "pixie/runtime/RigidBody2D.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace pixie::lumen {

inline constexpr std::size_t kRoomCount = 8;
inline constexpr std::size_t kHotbarSlots = 4;
inline constexpr std::size_t kSmallItemStyles = 2;

struct CellPlacement {
    std::size_t room;
    BodyMotion2D motion;
};

struct SmallItem {
    std::uint64_t id;
    std::size_t style;
};

struct Progress {
    std::optional<std::uint64_t> carriedCell;
    std::array<std::optional<std::uint64_t>, 2> installedCells;
    std::array<std::optional<SmallItem>, kHotbarSlots> hotbar;
    std::size_t selectedSlot = 0;
    bool flashlightRequested = false;
    bool coreOn = false;
    std::map<std::uint64_t, CellPlacement> placedCells;
    bool accessOpen = false;
    bool powerOn = false;
    std::optional<BodyMotion2D> crate;
    std::optional<BodyMotion2D> pendulum;
    bool muted = false;
    bool crateOnPlate = false;
    std::size_t departed = 0;
};

struct LabCheckpoint {
    Progress progress;
    pxPoint playerPosition;
    double facing = 1;
    bool entryOpened = false;
};

std::string EncodeCheckpoint(const LabCheckpoint& checkpoint);
std::optional<LabCheckpoint> DecodeCheckpoint(std::string_view payload);

} // namespace pixie::lumen
