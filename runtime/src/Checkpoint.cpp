#include "pixie/runtime/Checkpoint.hpp"
#include "pixie/runtime/Scene.hpp"

#include <nlohmann/json.hpp>

#include <charconv>
#include <format>
#include <fstream>
#include <utility>

namespace pixie {
namespace {

using nlohmann::json;
constexpr auto kFormat = "pixie-checkpoint";
constexpr std::size_t kMaxFileBytes = 6 * kMaxCheckpointPayloadBytes + 512;

struct StagedCheckpoint {
    std::filesystem::path directory;
    ~StagedCheckpoint() {
        if (directory.empty()) return;
        std::error_code ignored;
        std::filesystem::remove(directory / "slot", ignored);
        std::filesystem::remove(directory, ignored);
    }
};

bool IsSlot(const std::filesystem::path& path) {
    return path.is_absolute() && path.has_filename() && path.filename() != "." && path.filename() != "..";
}

} // namespace

std::string WriteCheckpoint(const std::filesystem::path& path, const Checkpoint& checkpoint) {
    if (!IsSlot(path)) return "checkpoint needs an absolute slot path";
    if (checkpoint.payload.size() > kMaxCheckpointPayloadBytes) return "checkpoint payload exceeds 4 MiB";

    std::string text;
    try {
        text = json{{"format", kFormat}, {"version", 1},
            {"destination", std::format("{:016x}", checkpoint.destination)}, {"payload", checkpoint.payload}}.dump() + '\n';
    } catch (const json::exception&) {
        return "checkpoint payload is not valid UTF-8";
    }

    std::error_code error;
    StagedCheckpoint stage;
    for (;;) {
        auto candidate = path.parent_path() / std::format(".pixie-checkpoint-{:016x}", NewSceneId());
        if (std::filesystem::create_directory(candidate, error)) {
            stage.directory = std::move(candidate);
            break;
        }
        if (error) return "could not prepare checkpoint: " + error.message();
    }
    const auto staged = stage.directory / "slot";
    if (const auto report = SaveTextFile(text, staged); !report.ok) return report.error;
    std::filesystem::rename(staged, path, error);
    return error ? "could not replace checkpoint: " + error.message() : std::string{};
}

CheckpointReadResult ReadCheckpoint(const std::filesystem::path& path) {
    if (!IsSlot(path)) return {std::nullopt, "checkpoint needs an absolute slot path"};
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) {
        std::error_code error;
        if (!std::filesystem::exists(path, error) && !error) return {};
        return {std::nullopt, "could not open checkpoint"};
    }
    const auto length = input.tellg();
    if (length < 0 || length > static_cast<std::streamoff>(kMaxFileBytes))
        return {std::nullopt, "checkpoint file exceeds its size limit or is unreadable"};
    std::string text(static_cast<std::size_t>(length), '\0');
    if (!input.seekg(0) || !input.read(text.data(), static_cast<std::streamsize>(text.size())))
        return {std::nullopt, "could not read checkpoint"};

    try {
        const auto data = json::parse(text);
        const auto& version = data.at("version");
        if (data.at("format") != kFormat || !version.is_number_integer() || version != 1)
            return {std::nullopt, "unsupported checkpoint format or version"};
        const auto& id = data.at("destination").get_ref<const std::string&>();
        const auto& payload = data.at("payload").get_ref<const std::string&>();
        DestinationId destination;
        const auto end = id.data() + id.size();
        const auto parsed = std::from_chars(id.data(), end, destination, 16);
        if (id.size() != 16 || parsed.ec != std::errc{} || parsed.ptr != end || payload.size() > kMaxCheckpointPayloadBytes)
            return {std::nullopt, "invalid checkpoint destination or payload"};
        return {Checkpoint{destination, payload}, {}};
    } catch (const json::exception&) {
        return {std::nullopt, "invalid checkpoint document"};
    }
}

} // namespace pixie
