#pragma once

#include "pixie/platform/Input.hpp"

#include <algorithm>
#include <span>
#include <variant>

namespace pixie {

// Multiple keys or mouse buttons can name the same game-defined action.
template<class Action>
struct ActionBinding {
    Action action;
    std::variant<Key, MouseButton> control;
};

template<class Action>
class ActionInput {
public:
    // The binding storage must outlive the map. Use the input provided to the
    // current gameplay update so HUD capture applies to action queries too.
    explicit ActionInput(std::span<const ActionBinding<Action>> bindings) : bindings_(bindings) {}

    bool IsDown(const Input& input, Action action) const {
        return Matches(action, [&input](auto control) { return input.IsDown(control); });
    }
    bool WasPressed(const Input& input, Action action) const {
        return Matches(action, [&input](auto control) { return input.WasPressed(control); });
    }
    bool WasReleased(const Input& input, Action action) const {
        return Matches(action, [&input](auto control) { return input.WasReleased(control); });
    }

private:
    template<class Predicate>
    bool Matches(Action action, Predicate predicate) const {
        return std::ranges::any_of(bindings_, [&](const ActionBinding<Action>& binding) {
            return binding.action == action && std::visit(predicate, binding.control);
        });
    }

    std::span<const ActionBinding<Action>> bindings_;
};

} // namespace pixie
