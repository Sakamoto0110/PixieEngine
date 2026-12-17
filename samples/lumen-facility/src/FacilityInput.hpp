#pragma once

#include "ui/ActionInput.hpp"

#include <array>
#include <string>

namespace pixie::facility {

enum class Control {
    Left, Right, Jump, Interact, Drop, Flashlight, Map, Close, MapUp, MapDown, Mute,
    Slot1, Slot2, Slot3, Slot4, Stop0, Stop1, Stop2, Stop3, Stop4,
};

inline constexpr std::array bindings{
    gameui::KeyBinding{Control::Left, Key::A, "A"},
    gameui::KeyBinding{Control::Left, Key::Left, "Left"},
    gameui::KeyBinding{Control::Right, Key::D, "D"},
    gameui::KeyBinding{Control::Right, Key::Right, "Right"},
    gameui::KeyBinding{Control::Jump, Key::Space, "Space"},
    gameui::KeyBinding{Control::Jump, Key::W, "W"},
    gameui::KeyBinding{Control::Jump, Key::Up, "Up"},
    gameui::KeyBinding{Control::Interact, Key::E, "E"},
    gameui::KeyBinding{Control::Drop, Key::Q, "Q"},
    gameui::KeyBinding{Control::Flashlight, Key::F, "F"},
    gameui::KeyBinding{Control::Map, Key::Tab, "Tab"},
    gameui::KeyBinding{Control::Close, Key::Escape, "Esc"},
    gameui::KeyBinding{Control::MapUp, Key::W, "W"},
    gameui::KeyBinding{Control::MapUp, Key::Up, "Up"},
    gameui::KeyBinding{Control::MapDown, Key::S, "S"},
    gameui::KeyBinding{Control::MapDown, Key::Down, "Down"},
    gameui::KeyBinding{Control::Mute, Key::M, "M"},
    gameui::KeyBinding{Control::Slot1, Key::Num3, "3"},
    gameui::KeyBinding{Control::Slot2, Key::Num4, "4"},
    gameui::KeyBinding{Control::Slot3, Key::Num5, "5"},
    gameui::KeyBinding{Control::Slot4, Key::Num6, "6"},
    gameui::KeyBinding{Control::Stop0, Key::Num0, "0"},
    gameui::KeyBinding{Control::Stop1, Key::Num1, "1"},
    gameui::KeyBinding{Control::Stop2, Key::Num2, "2"},
    gameui::KeyBinding{Control::Stop3, Key::Num3, "3"},
    gameui::KeyBinding{Control::Stop4, Key::Num4, "4"},
};

inline constexpr std::array hotbarControls{Control::Slot1, Control::Slot2, Control::Slot3, Control::Slot4};
inline constexpr std::array liftControls{Control::Stop0, Control::Stop1, Control::Stop2, Control::Stop3, Control::Stop4};

constexpr std::string_view KeyLabel(Control control) {
    for (const auto& binding : bindings)
        if (binding.action == control) return binding.label;
    return {};
}

inline std::string Prompt(Control control, std::string_view text) {
    return std::string(KeyLabel(control)) + "   " + std::string(text);
}

} // namespace pixie::facility
