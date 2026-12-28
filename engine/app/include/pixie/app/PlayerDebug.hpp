#pragma once

#ifdef PIXIE_DEVELOPMENT
#include <string>
#include <string_view>

namespace pixie {

/// Local controls borrowed by RunWithDebug on the player thread.
class PlayerDebug {
public:
    virtual ~PlayerDebug() = default;
    /// Handles a complete command line and returns its success and display text.
    virtual bool Execute(std::string_view line, std::string& output) = 0;
    virtual std::string Help() const = 0;
    virtual bool Paused() const = 0;
    /// A finite positive multiplier for simulation time. The fixed step stays constant.
    virtual double TimeScale() const = 0;
};

} // namespace pixie
#endif
