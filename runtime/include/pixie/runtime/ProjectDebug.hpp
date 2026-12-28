#pragma once

#ifdef PIXIE_DEVELOPMENT
#include "pixie/app/PlayerDebug.hpp"
#include "pixie/runtime/Export.hpp"
#include <memory>

namespace pixie {
namespace dev { class WorldCommands; }
class ProjectSession;

/// Local player controls. The session must outlive this adapter.
class ProjectDebug final : public PlayerDebug {
public:
    PIXIE_RUNTIME_API explicit ProjectDebug(ProjectSession& session);
    PIXIE_RUNTIME_API ~ProjectDebug() override;
    PIXIE_RUNTIME_API bool Execute(std::string_view line, std::string& output) override;
    PIXIE_RUNTIME_API std::string Help() const override;
    PIXIE_RUNTIME_API bool Paused() const override;
    PIXIE_RUNTIME_API double TimeScale() const override;

private:
    std::unique_ptr<dev::WorldCommands> commands_;
};
} // namespace pixie
#endif
