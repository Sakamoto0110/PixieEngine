#include "ShapesApp.hpp"

#include "pixie/app/Run.hpp"
#include "pixie/app/RunOptions.hpp"

#include <array>

int main(int argc, char** argv) {
    pixie::RunConfig config;
    config.title = "shapes | P toggle perspective";
    int count = 10000;
    int seed = 1;
    double tilt = 0.0;
    const std::array options = {
        pixie::RunOption{"--count", "<n>", "number of shapes, 0 to 1000000 (default 10000)",
                       [&count](std::string_view v) { return pixie::ParseCount(v, count, 0, 1000000); }},
        pixie::RunOption{"--seed", "<n>", "random seed for the shapes (default 1)",
                       [&seed](std::string_view v) { return pixie::ParseCount(v, seed, 0, 1 << 30); }},
        pixie::RunOption{"--tilt", "<degrees>", "top-down perspective tilt, 0 to 60 (default 0)",
                       [&tilt](std::string_view v) {
                           return pixie::ParseNumber(v, tilt) && tilt >= 0.0 && tilt <= pixie::Camera2D::kMaxTiltDegrees;
                       }},
    };
    if (!pixie::ParseRunOptions(argc, argv, "shapes", config, options)) {
        return 2;
    }
    ShapesApp app(count, static_cast<std::uint32_t>(seed), tilt);
    return pixie::Run(app, config);
}
