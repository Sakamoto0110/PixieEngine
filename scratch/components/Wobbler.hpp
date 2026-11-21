#pragma once
#include "pixie/runtime/Behaviour.hpp"
namespace pixie { class ComponentTypes; }

// Throwaway: four scrubbed numbers, only to look at the inspector syntax.
struct Wobbler final : pixie::Behaviour {
    float amplitude = 24.0f;
    float frequency = 1.5f;
    float phase = 0.0f;
    int teeth = 7;
    static void Describe(pixie::ComponentTypes& types);
};
