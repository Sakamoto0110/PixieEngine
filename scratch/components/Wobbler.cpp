#include "Wobbler.hpp"
#include "pixie/runtime/ComponentTypes.hpp"

void Wobbler::Describe(pixie::ComponentTypes& types) {
    types.Add<Wobbler>("Wobbler")
        .Source("src/components/Wobbler.cpp")
        .Field<&Wobbler::amplitude>("amplitude")
        .Tooltip("How far the wobble swings from rest, in world units. Nobody knows why.")
        .Help("Bigger numbers make the owner nervous.")
        .Range(0.0, 500.0)
        .Scrub(0.5)
        .Field<&Wobbler::frequency>("frequency")
        .Label("wobbles per second")
        .Tooltip("How often it wobbles; above 10 it starts to hum.")
        .Unit(" Hz")
        .Range(0.0, 30.0, 0.05)
        .Scrub(0.01)
        .Field<&Wobbler::phase>("phase")
        .Tooltip("Where in the wobble it starts, so two wobblers can disagree.")
        .Degrees()
        .Range(0.0, 360.0)
        .Scrub(1.0)
        .Field<&Wobbler::teeth>("teeth")
        .Tooltip("Count of little bumps on the wobble. Seven is traditional.")
        .Range(1.0, 64.0, 1.0)
        .Scrub(0.1, pixie::ScrubAxis::Vertical);
}
