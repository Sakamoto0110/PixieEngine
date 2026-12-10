#pragma once

#include "pixie/platform/Input.hpp"
#include "pixie/runtime/ScreenCanvas.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <variant>

namespace pixie::gameui {

struct Style {
    std::string_view font;
    pxColorRgba fill;
    pxColorRgba normal;
    pxColorRgba dim;
    pxColorRgba accent;
};

inline void Fill(ScreenCanvas& screen, pxRect bounds, pxColorRgba color) {
    if (bounds.width > 0 && bounds.height > 0)
        screen.Rect({bounds.x, bounds.y}, {bounds.width, bounds.height}, color);
}

inline void Frame(ScreenCanvas& screen, pxRect bounds, pxColorRgba edge, pxColorRgba fill) {
    Fill(screen, bounds, edge);
    Fill(screen, {bounds.x + 1, bounds.y + 1, bounds.width - 2, bounds.height - 2}, fill);
}

inline void CenterText(ScreenCanvas& screen, std::string_view value, pxPoint center, const TextStyle& style) {
    const auto size = screen.MeasureText(value, style);
    screen.Text(value, {center.x - size.x * .5, center.y - size.y * .5}, style);
}

inline void Bar(ScreenCanvas& screen, pxRect bounds, double fraction, pxColorRgba track, pxColorRgba fill) {
    Fill(screen, bounds, track);
    bounds.width *= std::clamp(fraction, 0.0, 1.0);
    Fill(screen, bounds, fill);
}

template<std::size_t Count>
std::array<pxRect, Count> CenteredRow(pxRect area, double maximumWidth, double gap) {
    static_assert(Count > 0);
    gap = std::min(gap, area.width / (2 * Count));
    const double width = std::min(maximumWidth, (area.width - gap * (Count - 1)) / Count);
    const double offset = (area.width - width * Count - gap * (Count - 1)) * .5;
    std::array<pxRect, Count> cells;
    for (std::size_t i = 0; i < Count; ++i)
        cells[i] = {area.x + offset + i * (width + gap), area.y, width, area.height};
    return cells;
}

struct Slot {
    std::string_view key;
    std::string_view title;
    std::optional<pxColorRgba> marker;
    bool selected = false;
};

template<std::size_t Count>
void DrawSlots(ScreenCanvas& screen, pxRect area, const std::array<Slot, Count>& slots, const Style& style) {
    const auto bounds = CenteredRow<Count>(area, 38, 6);
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const auto& rect = bounds[i];
        const auto& slot = slots[i];
        Frame(screen, rect, slot.selected ? style.accent : style.dim, style.fill);
        screen.Text(slot.key, {rect.x + 5, rect.y + 3}, {style.font, 11, style.dim});
        if (slot.marker) Fill(screen, {rect.x + 13, rect.y + 17, 17, 10}, *slot.marker);
        if (slot.selected && !slot.title.empty())
            CenterText(screen, slot.title, {area.x + area.width * .5, area.y - 11}, {style.font, 13, style.normal});
    }
}

struct Button {
    pxRect bounds;
    std::string_view label;
    bool enabled = true;
    bool selected = false;
};

inline void DrawButton(ScreenCanvas& screen, const Button& button, const Style& style) {
    const auto& bounds = button.bounds;
    const auto color = button.selected ? style.accent : button.enabled ? style.normal : style.dim;
    Frame(screen, bounds, color, style.fill);
    const double textSize = std::min({21.0, bounds.width * .6, bounds.height * .6});
    if (textSize >= 9)
        CenterText(screen, button.label, {bounds.x + bounds.width * .5, bounds.y + bounds.height * .5},
            {style.font, textSize, color});
}

inline std::optional<std::size_t> PressedButton(const Input& input, std::span<const Button> buttons) {
    for (const auto& event : input.Events()) {
        const auto* press = std::get_if<MouseButtonEvent>(&event);
        if (!press || press->button != MouseButton::Left || !press->Pressed()) continue;
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            const auto& button = buttons[i];
            if (button.enabled && button.bounds.Contains(press->position)) return i;
        }
    }
    return std::nullopt;
}

} // namespace pixie::gameui
