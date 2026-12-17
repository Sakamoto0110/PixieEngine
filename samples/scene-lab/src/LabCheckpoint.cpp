#include "LabCheckpoint.hpp"

#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <set>
#include <sstream>
#include <utility>

namespace pixie::lumen {
namespace {

constexpr auto kFormat = "lumen-lab";
constexpr int kVersion = 1;
constexpr std::size_t kMaxCells = 64;

bool ValidScalar(double value) { return std::isfinite(value) && std::abs(value) <= 1e6; }

void WriteMotion(std::ostream& out, const BodyMotion2D& motion) {
    out << motion.position.x << ' ' << motion.position.y << ' ' << motion.rotation << ' '
        << motion.velocity.x << ' ' << motion.velocity.y << ' ' << motion.angularVelocity << ' ' << motion.awake << '\n';
}

bool ReadMotion(std::istream& in, BodyMotion2D& motion) {
    return (in >> motion.position.x >> motion.position.y >> motion.rotation >> motion.velocity.x >>
            motion.velocity.y >> motion.angularVelocity >> motion.awake) &&
        ValidScalar(motion.position.x) && ValidScalar(motion.position.y) && ValidScalar(motion.rotation) &&
        ValidScalar(motion.velocity.x) && ValidScalar(motion.velocity.y) && ValidScalar(motion.angularVelocity);
}

void WriteOptionalMotion(std::ostream& out, const std::optional<BodyMotion2D>& motion) {
    out << motion.has_value() << '\n';
    if (motion) WriteMotion(out, *motion);
}

bool ReadOptionalMotion(std::istream& in, std::optional<BodyMotion2D>& motion) {
    bool present;
    if (!(in >> present)) return false;
    return !present || ReadMotion(in, motion.emplace());
}

bool ReadId(std::istream& in, std::uint64_t& id) {
    // A save ID is unsigned. Standard unsigned extraction also accepts a leading minus.
    in >> std::ws;
    const auto first = in.peek();
    return first >= '0' && first <= '9' && static_cast<bool>(in >> id);
}

} // namespace

std::string EncodeCheckpoint(const LabCheckpoint& checkpoint) {
    const auto& progress = checkpoint.progress;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    out << kFormat << ' ' << kVersion << '\n';
    out << checkpoint.playerPosition.x << ' ' << checkpoint.playerPosition.y << ' '
        << checkpoint.facing << ' ' << checkpoint.entryOpened << '\n';
    out << progress.selectedSlot << ' ' << progress.flashlightRequested << ' ' << progress.coreOn << ' '
        << progress.accessOpen << ' ' << progress.powerOn << ' ' << progress.muted << ' '
        << progress.crateOnPlate << ' ' << progress.departed << '\n';
    out << progress.carriedCell.value_or(0);
    for (const auto& id : progress.installedCells) out << ' ' << id.value_or(0);
    out << '\n';
    for (const auto& item : progress.hotbar) out << (item ? item->id : 0) << ' ' << (item ? item->style : 0) << '\n';
    WriteOptionalMotion(out, progress.crate);
    WriteOptionalMotion(out, progress.pendulum);
    out << progress.placedCells.size() << '\n';
    for (const auto& [id, cell] : progress.placedCells) {
        out << id << ' ' << cell.room << ' ';
        WriteMotion(out, cell.motion);
    }
    return std::move(out).str();
}

std::optional<LabCheckpoint> DecodeCheckpoint(std::string_view payload) {
    std::istringstream in{std::string(payload)};
    in.imbue(std::locale::classic());
    std::string format;
    int version;
    LabCheckpoint checkpoint;
    auto& progress = checkpoint.progress;
    if (!(in >> format >> version) || format != kFormat || version != kVersion ||
        !(in >> checkpoint.playerPosition.x >> checkpoint.playerPosition.y >> checkpoint.facing >> checkpoint.entryOpened) ||
        !ValidScalar(checkpoint.playerPosition.x) || !ValidScalar(checkpoint.playerPosition.y) ||
        (checkpoint.facing != -1 && checkpoint.facing != 1)) return std::nullopt;

    if (!(in >> progress.selectedSlot >> progress.flashlightRequested >> progress.coreOn >> progress.accessOpen >>
          progress.powerOn >> progress.muted >> progress.crateOnPlate >> progress.departed) ||
        progress.selectedSlot >= kHotbarSlots || progress.departed >= kRoomCount) return std::nullopt;

    std::set<std::uint64_t> ids;
    const auto readCell = [&](std::optional<std::uint64_t>& cell) {
        std::uint64_t id;
        if (!ReadId(in, id) || (id && !ids.insert(id).second)) return false;
        if (id) cell = id;
        return true;
    };
    if (!readCell(progress.carriedCell)) return std::nullopt;
    for (auto& cell : progress.installedCells)
        if (!readCell(cell)) return std::nullopt;
    for (auto& item : progress.hotbar) {
        SmallItem decoded;
        if (!ReadId(in, decoded.id) || !(in >> decoded.style) || decoded.style >= kSmallItemStyles ||
            (decoded.id && !ids.insert(decoded.id).second)) return std::nullopt;
        if (decoded.id) item = decoded;
    }
    if (!ReadOptionalMotion(in, progress.crate) || !ReadOptionalMotion(in, progress.pendulum) ||
        (progress.crateOnPlate && !progress.crate)) return std::nullopt;

    std::size_t count;
    if (!(in >> count) || count > kMaxCells) return std::nullopt;
    for (std::size_t i = 0; i < count; ++i) {
        std::uint64_t id;
        CellPlacement placement;
        if (!ReadId(in, id) || !id || !ids.insert(id).second || !(in >> placement.room) ||
            placement.room >= kRoomCount || !ReadMotion(in, placement.motion)) return std::nullopt;
        progress.placedCells.emplace(id, placement);
    }
    in >> std::ws;
    return in.eof() ? std::optional{std::move(checkpoint)} : std::nullopt;
}

} // namespace pixie::lumen
