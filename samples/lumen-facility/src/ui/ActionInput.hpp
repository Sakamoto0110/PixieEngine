#pragma once

#include "pixie/platform/Input.hpp"

#include <bitset>
#include <span>
#include <string_view>

namespace pixie::gameui {

template<class Action>
struct KeyBinding {
    Action action;
    Key key;
    std::string_view label;
};

// One instance per owner of a gameplay input context. Bindings outlive this instance.
template<class Action>
class ActionInput {
public:
    explicit ActionInput(std::span<const KeyBinding<Action>> bindings) : bindings_(bindings) {}

    void BeginUpdate(const Input& input) {
        for (const auto& binding : bindings_) {
            if (input.WasReleased(binding.key) || !input.IsDown(binding.key))
                blocked_.reset(Index(binding.key));
        }
    }

    // Change contexts in the tick that handled the transition, before reading actions in the new context.
    void BlockHeld(const Input& input) {
        for (const auto& binding : bindings_)
            blocked_.set(Index(binding.key), input.IsDown(binding.key));
    }

    bool Down(const Input& input, Action action) const {
        for (const auto& binding : bindings_) {
            if (binding.action == action && !blocked_[Index(binding.key)] && input.IsDown(binding.key)) return true;
        }
        return false;
    }

    bool Pressed(const Input& input, Action action) const {
        for (const auto& binding : bindings_) {
            if (binding.action == action && !blocked_[Index(binding.key)] && input.WasPressed(binding.key)) return true;
        }
        return false;
    }

private:
    static std::size_t Index(Key key) { return static_cast<std::size_t>(key); }

    std::span<const KeyBinding<Action>> bindings_;
    std::bitset<Input::kKeyCount> blocked_;
};

} // namespace pixie::gameui
