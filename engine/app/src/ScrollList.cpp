#include "pixie/app/ScrollList.hpp"

#include <algorithm>
#include <cmath>

namespace pixie {

void ScrollList::SetLayout(pxPoint origin, pxVec2 size, double rowHeight, std::size_t rowCount) {
    origin_ = origin;
    size_ = size;
    rowHeight_ = rowHeight;
    rowCount_ = rowCount;
    if (!std::isfinite(size.x) || !std::isfinite(size.y) || size.x <= 0 || size.y <= 0 ||
        !std::isfinite(rowHeight) || rowHeight <= 0 ||
        !std::isfinite(rowHeight * static_cast<double>(rowCount))) {
        size_ = pxVec2(0.0);
        rowHeight_ = 1.0;
        rowCount_ = 0;
    }
    if (selected_ && *selected_ >= rowCount_) selected_.reset();
    SetOffset(offset_);
}

bool ScrollList::Contains(pxPoint position) const {
    const auto local = position - origin_;
    return local.x >= 0 && local.y >= 0 && local.x < size_.x && local.y < size_.y;
}

void ScrollList::SetOffset(double offset) {
    const auto contentHeight = rowHeight_ * static_cast<double>(rowCount_);
    offset_ = std::clamp(offset, 0.0, std::max(0.0, contentHeight - size_.y));
}

std::optional<std::size_t> ScrollList::RowAt(pxPoint position) const {
    if (!Contains(position)) return std::nullopt;
    const double row = (position.y - origin_.y + offset_) / rowHeight_;
    if (row >= static_cast<double>(rowCount_)) return std::nullopt;
    return static_cast<std::size_t>(row);
}

std::pair<std::size_t, std::size_t> ScrollList::VisibleRows() const {
    const double first = offset_ / rowHeight_;
    const double end = std::ceil((offset_ + size_.y) / rowHeight_);
    const auto limit = [&](double row) {
        return row < static_cast<double>(rowCount_) ? static_cast<std::size_t>(row) : rowCount_;
    };
    return {limit(first), limit(end)};
}

void ScrollList::Update(std::span<const InputEvent> events) {
    for (const auto& event : events) {
        if (const auto* scroll = std::get_if<MouseScrollEvent>(&event)) {
            if (Contains(scroll->position) && std::isfinite(scroll->offset.y)) {
                SetOffset(offset_ - scroll->offset.y * rowHeight_);
            }
        } else if (const auto* button = std::get_if<MouseButtonEvent>(&event)) {
            if (button->button == MouseButton::Left && button->Pressed() && Contains(button->position)) {
                selected_ = RowAt(button->position);
            }
        }
    }
}

} // namespace pixie
