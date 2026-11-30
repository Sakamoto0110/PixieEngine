#include "pixie/runtime/Hud.hpp"

#include "pixie/runtime/ScreenCanvas.hpp"
#include "pixie/runtime/World.hpp"

#include <algorithm>
#include <type_traits>
#include <utility>

namespace pixie {

namespace {

InputModifiers GameplayModifiers(const Input& gameplay, InputModifiers modifiers, const KeyEvent* change = nullptr) {
    const auto down = [&](Key key) {
        if (change && key == change->key && !change->Repeat()) return change->Pressed();
        return gameplay.IsDown(key);
    };
    const auto pick = [&](InputModifiers flag, Key left, Key right) {
        return HasModifier(modifiers, flag) && (down(left) || down(right)) ? flag : InputModifiers::None;
    };
    return pick(InputModifiers::Shift, Key::LeftShift, Key::RightShift)
        | pick(InputModifiers::Control, Key::LeftControl, Key::RightControl)
        | pick(InputModifiers::Alt, Key::LeftAlt, Key::RightAlt)
        | pick(InputModifiers::Super, Key::LeftSuper, Key::RightSuper)
        | (HasModifier(modifiers, InputModifiers::CapsLock) ? InputModifiers::CapsLock : InputModifiers::None)
        | (HasModifier(modifiers, InputModifiers::NumLock) ? InputModifiers::NumLock : InputModifiers::None);
}

} // namespace

pxRect HudLayout::Resolve(pxVec2 viewport) const {
    const double left = viewport.x * anchorMin.x + offsetMin.x;
    const double top = viewport.y * anchorMin.y + offsetMin.y;
    const double right = viewport.x * anchorMax.x + offsetMax.x;
    const double bottom = viewport.y * anchorMax.y + offsetMax.y;
    return {left, top, std::max(0.0, right - left), std::max(0.0, bottom - top)};
}

HudLayerId Hud::Add(HudLayer layer) {
    const auto mode = layer.input;
    layers_.push_back(std::move(layer));
    routesInput_ = routesInput_ || mode != HudInputMode::Display;
    return static_cast<HudLayerId>(layers_.size());
}

const HudLayer* Hud::Find(HudLayerId id) const {
    const auto index = static_cast<std::size_t>(id);
    return index != 0 && index <= layers_.size() ? &layers_[index - 1] : nullptr;
}

HudLayer* Hud::Find(HudLayerId id) {
    return const_cast<HudLayer*>(std::as_const(*this).Find(id));
}

bool Hud::SetVisible(HudLayerId id, bool visible) {
    auto* layer = Find(id);
    if (!layer) return false;
    layer->visible = visible;
    if (!visible && focused_ == id) focused_ = HudLayerId::None;
    return true;
}

bool Hud::SetFocus(HudLayerId id) {
    if (id != HudLayerId::None) {
        const auto* layer = Find(id);
        if (!layer || !layer->visible || layer->input == HudInputMode::Display || id < TopModal()) return false;
    }
    focused_ = id;
    return true;
}

HudLayerId Hud::TopModal() const {
    for (auto index = layers_.size(); index > 0; --index) {
        const auto& layer = layers_[index - 1];
        if (layer.visible && layer.input == HudInputMode::Modal) return static_cast<HudLayerId>(index);
    }
    return HudLayerId::None;
}

HudLayerId Hud::Focused() const {
    return std::max(focused_, TopModal());
}

void Hud::Draw(ScreenCanvas& screen) {
    const auto viewport = screen.Size();
    const auto count = layers_.size();
    for (std::size_t index = 0; index < count; ++index) {
        auto& layer = layers_[index];
        if (!layer.visible || !layer.draw) continue;
        layer.draw(screen, layer.layout.Resolve(viewport));
        screen.FlushLayer();
    }
}

bool Hud::UpdateModal() {
    const bool active = TopModal() != HudLayerId::None;
    const bool opened = active && !modalActive_;
    if (opened) gameplay_.ReleaseAll();
    modalActive_ = active;
    return opened;
}

void Hud::ContinueInput(const Hud& previous) {
    if (!previous.inputStarted_) return;
    gameplay_ = previous.gameplay_;
    gameplay_.EndUpdate();
    routesInput_ = true;
    inputStarted_ = true;
}

bool Hud::OfferPointer(const InputEvent& event, pxPoint position, pxVec2 viewport, HudLayerId modal) {
    const auto* button = std::get_if<MouseButtonEvent>(&event);
    HudLayerId* owner = button ? &pointerOwners_[static_cast<std::size_t>(button->button)] : nullptr;
    auto captured = HudLayerId::None;
    if (owner && button->Released()) captured = std::exchange(*owner, HudLayerId::None);
    if (std::holds_alternative<MouseMoveEvent>(event)) {
        captured = *std::max_element(pointerOwners_.begin(), pointerOwners_.end());
    }
    if (captured != HudLayerId::None) {
        auto* layer = Find(captured);
        if (captured >= modal && layer && layer->visible && layer->onInput) {
            layer->onInput(event, layer->layout.Resolve(viewport));
        }
        return true;
    }

    for (auto index = layers_.size(); index > 0; --index) {
        auto& layer = layers_[index - 1];
        if (!layer.visible || layer.input == HudInputMode::Display) continue;
        const auto id = static_cast<HudLayerId>(index);
        const auto bounds = layer.layout.Resolve(viewport);
        const bool blocks = id == modal;
        const bool handled = (blocks || bounds.Contains(position)) && layer.onInput && layer.onInput(event, bounds);
        if (handled || blocks) {
            if (owner && button->Pressed()) {
                *owner = id;
                if (!blocks) SetFocus(id);
            }
            return true;
        }
    }
    if (button && button->Pressed()) SetFocus(HudLayerId::None);
    return false;
}

bool Hud::OfferKeyboard(const InputEvent& event, pxVec2 viewport, HudLayerId modal) {
    const auto id = std::max(focused_, modal);
    auto* layer = Find(id);
    const bool handled = layer && layer->onInput && layer->onInput(event, layer->layout.Resolve(viewport));
    return handled || modal != HudLayerId::None;
}

void Hud::Forward(const InputEvent& event, bool consumed) {
    std::visit([&](const auto& value) {
        using Event = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<Event, KeyEvent>) {
            if (!consumed || value.Released()) {
                gameplay_.SetKey(static_cast<int>(value.key), value.action,
                                 GameplayModifiers(gameplay_, value.modifiers, &value), value.scanCode);
            }
        } else if constexpr (std::is_same_v<Event, MouseButtonEvent>) {
            gameplay_.SyncCursor(value.position);
            if (!consumed || value.Released()) {
                gameplay_.SetMouseButton(static_cast<int>(value.button), value.action,
                                         GameplayModifiers(gameplay_, value.modifiers));
            }
        } else if constexpr (std::is_same_v<Event, MouseMoveEvent>) {
            if (consumed) gameplay_.SyncCursor(value.position);
            else gameplay_.SetCursor(value.position, GameplayModifiers(gameplay_, value.modifiers));
        } else if constexpr (std::is_same_v<Event, MouseScrollEvent>) {
            gameplay_.SyncCursor(value.position);
            if (!consumed) gameplay_.AddScroll(value.offset, GameplayModifiers(gameplay_, value.modifiers));
        } else if constexpr (std::is_same_v<Event, TextInputEvent>) {
            if (!consumed) gameplay_.AddTextInput(value.codepoint);
        } else if constexpr (std::is_same_v<Event, InputFocusEvent>) {
            gameplay_.SetFocus(value.focused);
            if (!value.focused) {
                focused_ = HudLayerId::None;
                pointerOwners_.fill(HudLayerId::None);
            }
        } else if constexpr (std::is_same_v<Event, FramebufferResizeEvent>) {
            gameplay_.AddFramebufferResize(value.size);
        } else if constexpr (std::is_same_v<Event, JoystickConnectionEvent>) {
            gameplay_.AddJoystickConnection(value.joystick, value.connected);
        }
    }, event);
}

const Input& Hud::RouteInput(const Input& input, pxVec2 viewport) {
    if (!routesInput_) return input;
    auto start = input.AtUpdateStart();
    if (!inputStarted_) {
        gameplay_ = std::move(start);
        inputStarted_ = true;
    } else {
        gameplay_.EndUpdate();
        gameplay_.SyncCursor(start.Cursor());
        gameplay_.ReleaseAbsentControls(start);
        for (std::size_t button = 0; button < pointerOwners_.size(); ++button) {
            if (!start.IsDown(static_cast<MouseButton>(button))) pointerOwners_[button] = HudLayerId::None;
        }
    }
    UpdateModal();
    for (const auto& event : input.Events()) {
        const auto modal = TopModal();
        const bool consumed = std::visit([&](const auto& value) {
            using Event = std::decay_t<decltype(value)>;
            if constexpr (requires { value.position; }) {
                return OfferPointer(event, value.position, viewport, modal);
            } else if constexpr (std::is_same_v<Event, KeyEvent> || std::is_same_v<Event, TextInputEvent>) {
                return OfferKeyboard(event, viewport, modal);
            } else {
                return false;
            }
        }, event);
        const bool opened = UpdateModal();
        Forward(event, consumed || opened);
    }
    gameplay_.SyncCursor(input.Cursor());
    return gameplay_;
}

Hud& GetHud(World& world) {
    auto& context = world.Registry().ctx();
    if (auto* hud = context.find<Hud>()) return *hud;
    return context.emplace<Hud>();
}

} // namespace pixie
