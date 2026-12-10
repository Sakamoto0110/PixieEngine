#pragma once

#include "pixie/app/Export.hpp"
#include "pixie/platform/Input.hpp"

#include <cstddef>
#include <optional>
#include <utility>

namespace pixie {

/// Uniform rows in a framebuffer-space viewport. The caller draws and clips the visible rows.
class ScrollList {
public:
    PIXIE_APP_API void SetLayout(pxPoint origin, pxVec2 size, double rowHeight, std::size_t rowCount);
    /// Consumes a batch once. Scroll and selection follow pointer event order.
    PIXIE_APP_API void Update(std::span<const InputEvent> events);
    PIXIE_APP_API std::optional<std::size_t> RowAt(pxPoint position) const;
    /// Returns the half-open range of rows intersecting the viewport.
    PIXIE_APP_API std::pair<std::size_t, std::size_t> VisibleRows() const;
    double Offset() const { return offset_; }
    std::optional<std::size_t> SelectedRow() const { return selected_; }

private:
    bool Contains(pxPoint position) const;
    void SetOffset(double offset);

    pxPoint origin_;
    pxVec2 size_{0.0};
    double rowHeight_ = 1.0;
    std::size_t rowCount_ = 0;
    double offset_ = 0.0;
    std::optional<std::size_t> selected_;
};

} // namespace pixie
