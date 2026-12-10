#pragma once

#include "pixie/runtime/ProjectDestination.hpp"

#include <array>
#include <cstddef>
#include <string_view>

namespace pixie::facility {

inline constexpr int lowestFloor = -1;
inline constexpr int highestFloor = 4;
inline constexpr double floorY = 326;
inline constexpr double playerY = floorY - 24;
inline constexpr double roomWidth = 960;
inline constexpr double liftX = 754;
inline constexpr double bankX = 619;
inline constexpr double interactionReach = 36;

enum class Room : std::size_t {
    Infirmary, Reception, Records, Security, Utility, Generator, FuelDepot, PumpRoom,
    Diagnostics, Observation, ColdStorage, Robotics, Workshop, TestRig, RelayHub,
    SignalRoom, Bypass, ControlLobby, ControlCenter, ServiceCrossing,
    BasementStairs, FirstStairs, SecondStairs, ThirdStairs, FourthStairs,
};

struct RoomInfo {
    std::string_view name;
    int floor;
    int x;
    int z;
};

inline constexpr std::array rooms{
    RoomInfo{"Infirmary", 0, -1, 0}, RoomInfo{"Reception", 0, 0, 0},
    RoomInfo{"Records", 0, 0, -1}, RoomInfo{"Security", 0, 1, 0},
    RoomInfo{"Utility Hall", -1, 0, 0}, RoomInfo{"Generator", -1, 0, -1},
    RoomInfo{"Fuel Depot", -1, 1, 0}, RoomInfo{"Pump Room", -1, -1, 0},
    RoomInfo{"Diagnostics", 1, 0, 0}, RoomInfo{"Observation", 1, 0, -1},
    RoomInfo{"Cold Storage", 1, 1, 0}, RoomInfo{"Robotics", 2, 0, 0},
    RoomInfo{"Workshop", 2, 1, 0}, RoomInfo{"Test Rig", 2, 0, -1},
    RoomInfo{"Relay Hub", 3, 0, 0}, RoomInfo{"Signal Room", 3, 0, -1},
    RoomInfo{"Bypass", 3, 1, 0}, RoomInfo{"Control Lobby", 4, 0, 0},
    RoomInfo{"Control Center", 4, 0, -1}, RoomInfo{"Service Crossing", 3, 1, -1},
    RoomInfo{"Stairwell -1 / 0", -1, 0, 0}, RoomInfo{"Stairwell 0 / 1", 0, 0, 0},
    RoomInfo{"Stairwell 1 / 2", 1, 0, 0}, RoomInfo{"Stairwell 2 / 3", 2, 0, 0},
    RoomInfo{"Stairwell 3 / 4", 3, 0, 0},
};

constexpr std::size_t Index(Room room) { return static_cast<std::size_t>(room); }
constexpr const RoomInfo& Info(Room room) { return rooms[Index(room)]; }
constexpr DestinationId Destination(Room room) {
    return room == Room::Infirmary ? kWorldDestination : 0x4100000000000000ULL + Index(room);
}

inline constexpr std::array liftStops{
    Room::Reception, Room::Diagnostics, Room::Robotics, Room::RelayHub, Room::ControlLobby,
};

enum class Direction { West, East, North, South, Up, Down };
enum class Lock { Free, Power, PumpKey, LabPass, ControlKey, ReachedFloor };

struct Link {
    Room from;
    Room to;
    Direction direction;
    Lock lock = Lock::Free;
};

inline constexpr std::array links{
    Link{Room::Infirmary, Room::Reception, Direction::East},
    Link{Room::Reception, Room::Records, Direction::North, Lock::Power},
    Link{Room::Reception, Room::Security, Direction::East, Lock::Power},
    Link{Room::Reception, Room::Utility, Direction::Down},
    Link{Room::Utility, Room::Generator, Direction::North},
    Link{Room::Utility, Room::FuelDepot, Direction::East},
    Link{Room::Utility, Room::PumpRoom, Direction::West, Lock::PumpKey},
    Link{Room::Diagnostics, Room::Observation, Direction::North, Lock::Power},
    Link{Room::Diagnostics, Room::ColdStorage, Direction::East, Lock::Power},
    Link{Room::Robotics, Room::Workshop, Direction::East, Lock::LabPass},
    Link{Room::Robotics, Room::TestRig, Direction::North, Lock::Power},
    Link{Room::RelayHub, Room::SignalRoom, Direction::North, Lock::Power},
    Link{Room::RelayHub, Room::Bypass, Direction::East},
    Link{Room::Bypass, Room::ServiceCrossing, Direction::North},
    Link{Room::ServiceCrossing, Room::SignalRoom, Direction::West},
    Link{Room::ControlLobby, Room::ControlCenter, Direction::North, Lock::ControlKey},
    Link{Room::Reception, Room::Diagnostics, Direction::Up, Lock::ReachedFloor},
    Link{Room::Diagnostics, Room::Robotics, Direction::Up, Lock::ReachedFloor},
    Link{Room::Robotics, Room::RelayHub, Direction::Up, Lock::ReachedFloor},
    Link{Room::RelayHub, Room::ControlLobby, Direction::Up, Lock::ReachedFloor},
};

struct StairInfo {
    Room room;
    Room lower;
    Room upper;
    std::size_t link;
};

inline constexpr std::array stairwells{
    StairInfo{Room::BasementStairs, Room::Utility, Room::Reception, 3},
    StairInfo{Room::FirstStairs, Room::Reception, Room::Diagnostics, 16},
    StairInfo{Room::SecondStairs, Room::Diagnostics, Room::Robotics, 17},
    StairInfo{Room::ThirdStairs, Room::Robotics, Room::RelayHub, 18},
    StairInfo{Room::FourthStairs, Room::RelayHub, Room::ControlLobby, 19},
};

constexpr bool IsStairwell(Room room) { return Index(room) >= Index(Room::BasementStairs); }

static_assert([] {
    for (const auto& stairs : stairwells) {
        const auto& link = links[stairs.link];
        const bool up = link.direction == Direction::Up;
        if (link.direction != Direction::Down && !up) return false;
        if (stairs.lower != (up ? link.from : link.to) || stairs.upper != (up ? link.to : link.from)) return false;
        if (Info(stairs.upper).floor != Info(stairs.lower).floor + 1) return false;
    }
    return true;
}());

constexpr Direction Opposite(Direction side) {
    switch (side) {
    case Direction::West: return Direction::East;
    case Direction::East: return Direction::West;
    case Direction::North: return Direction::South;
    case Direction::South: return Direction::North;
    case Direction::Up: return Direction::Down;
    case Direction::Down: return Direction::Up;
    }
    return side;
}

constexpr bool Vertical(Direction side) { return side == Direction::Up || side == Direction::Down; }
constexpr double PortalX(Direction side) {
    switch (side) {
    case Direction::West: return 76;
    case Direction::East: return 884;
    case Direction::North: return 339;
    case Direction::South: return 501;
    case Direction::Up: return 209;
    case Direction::Down: return 143;
    }
    return 0;
}

inline constexpr std::array<std::string_view, 6> directionLabels{"W", "E", "N", "S", "UP", "DN"};
inline constexpr std::array<std::string_view, 6> floorLabels{"-1", "0", "1", "2", "3", "4"};
inline constexpr std::array<std::string_view, 3> keyNames{"Pump Key", "Lab Pass", "Control Key"};
inline constexpr std::array<std::string_view, 7> cargoNames{
    "Fuel canister", "Power Cell A", "Power Cell B", "Power Cell C",
    "Power Cell D", "Power Cell E", "Power Cell F",
};
inline constexpr const char* font = "fonts/inter-regular.ttf";
inline constexpr const char* ambience = "audio/ambience.wav";
inline constexpr const char* buttonSound = "audio/button.wav";
inline constexpr const char* powerSound = "audio/power.wav";
inline constexpr const char* doorSound = "audio/shutter.wav";
inline constexpr const char* pickupSound = "audio/pickup.wav";

} // namespace pixie::facility
