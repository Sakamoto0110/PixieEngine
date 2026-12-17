#pragma once

#include "pixie/runtime/ProjectDestination.hpp"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace pixie {

inline constexpr std::size_t kMaxCheckpointPayloadBytes = 4 * 1024 * 1024;

struct Checkpoint {
    DestinationId destination = kWorldDestination;
    std::string payload; // Game-owned, versioned UTF-8 data.
};

struct CheckpointReadResult {
    std::optional<Checkpoint> value;
    std::string error; // Empty with no value when the slot has never been saved.
};

/// Atomically replaces an absolute slot path in an existing directory. Returns an empty string on success.
PIXIE_RUNTIME_API std::string WriteCheckpoint(const std::filesystem::path& path, const Checkpoint& checkpoint);
PIXIE_RUNTIME_API CheckpointReadResult ReadCheckpoint(const std::filesystem::path& path);

/// Queues a fresh destination World, including when it is already active. Call during the live
/// simulation step of an independent project. A failed load leaves the original World published.
PIXIE_RUNTIME_API DestinationRequest RequestCheckpoint(World& world, Checkpoint checkpoint);

/// Borrows the saved game payload during Project::Build of the restore candidate.
PIXIE_RUNTIME_API std::optional<std::string_view> CheckpointPayload(const World& world);

} // namespace pixie
