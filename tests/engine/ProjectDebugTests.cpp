#include "Check.hpp"
#include "DebugConsole.hpp"
#include "pixie/platform/Window.hpp"
#include "pixie/render/gl/GlLoader.hpp"
#include "pixie/runtime/ProjectDebug.hpp"
#include "pixie/runtime/ProjectFile.hpp"
#include "pixie/runtime/ProjectSession.hpp"
#include "pixie/runtime/Scene.hpp"
#include "pixie/runtime/SceneProject.hpp"
#ifdef PIXIE_DEV_CHANNEL
#include "pixie/dev/Dispatcher.hpp"
#endif

#include <nlohmann/json.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
constexpr pixie::FramebufferSize size{96, 64};

struct TemporaryFolder {
    const fs::path path = fs::temp_directory_path() / ("pixie-debug-" + std::to_string(pixie::NewSceneId()));

    TemporaryFolder() {
        if (!fs::create_directory(path)) throw std::runtime_error("Could not reserve a new test folder");
    }
    ~TemporaryFolder() {
        std::error_code error;
        fs::remove_all(path, error);
        CHECK(!error);
    }
};

std::string Bytes(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("Could not read test project");
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

struct Player {
    pixie::ProjectSession session{std::make_unique<pixie::SceneProject>(), {}};
    ~Player() { session.Stop(); }

    void Start(const fs::path& folder) {
        if (!session.OpenProject(folder) || !session.Start(size) || !session.Play())
            throw std::runtime_error("Could not start test player: " + session.Error());
    }
};

void WithPlayer(auto test) {
    try {
        pixie::Window window;
        if (!window.Create(size.width, size.height, "Player debug test", false))
            throw std::runtime_error("Could not create hidden test window");
        window.MakeCurrent();
        if (!pixie::LoadGl()) throw std::runtime_error("Could not load GL");

        TemporaryFolder folder;
        const auto project = pixie::CreateProjectFolder(folder.path);
        if (!project.ok) throw std::runtime_error(project.error);
        const auto descriptor = Bytes(project.path);
        const auto scene = Bytes(project.StartScenePath());
        {
            Player player;
            player.Start(folder.path);
            pixie::ProjectDebug debug(player.session);
            test(debug, player.session, folder.path);
            CHECK(!player.session.HasUnsavedChanges());
        }
        CHECK(Bytes(project.path) == descriptor);
        CHECK(Bytes(project.StartScenePath()) == scene);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Player debug test: %s\n", error.what());
        CHECK(false);
    }
}

Json Run(pixie::ProjectDebug& debug, const std::string& line) {
    std::string output;
    if (!debug.Execute(line, output)) throw std::runtime_error(line + ": " + output);
    return Json::parse(output);
}

void Refuse(pixie::ProjectDebug& debug, std::string_view line) {
    std::string output;
    if (debug.Execute(line, output)) throw std::runtime_error("Unexpectedly accepted: " + std::string(line));
    CHECK(!output.empty());
}

} // namespace

TEST(PlayerDebugEditsOnlyTheRunningScene) {
    WithPlayer([](pixie::ProjectDebug& debug, pixie::ProjectSession& session, const fs::path&) {
        const auto help = debug.Help();
        for (const auto* alias : {"spawn", "inspect", "destroy", "step", "time-scale"})
            CHECK(help.find(alias) != std::string::npos);

        const auto initial = Run(debug, "entities");
        const auto original = initial.at("entities").at(0).at("id").get<std::string>();
        const auto count = session.GetWorld().EntityCount();
        const auto id = Run(debug, "spawn probe").at("id").get<std::string>();
        CHECK(id.size() == 16 && id != original);
        CHECK(session.GetWorld().EntityCount() == count + 1);
        CHECK(Run(debug, "inspect " + id).at("name") == "probe");
        Run(debug, "add " + id + " Transform2D");
        const Json field{{"id", id}, {"field", "Transform2D.position"}};
        const auto position = Json::array({12, 34});
        auto update = field;
        update["value"] = position;
        Run(debug, "world.set " + update.dump());
        CHECK(Run(debug, "world.get " + field.dump()).at("value") == position);
        Run(debug, "set " + id + " Transform2D.position [13, 35]");
        CHECK(Run(debug, "get " + id + " Transform2D.position").at("value") == Json::array({13, 35}));
        Refuse(debug, "destroy " + id + " trailing");
        Refuse(debug, "rename " + id);
        Run(debug, "remove " + id + " Transform2D");
        CHECK(!Run(debug, "inspect " + id).at("components").contains("Transform2D"));
        Run(debug, "destroy " + id);
        CHECK(session.GetWorld().EntityCount() == count);
        Refuse(debug, "inspect " + id);

        Run(debug, "rename " + original + " temporary");
        CHECK(Run(debug, "inspect " + original).at("name") == "temporary");
        Run(debug, "spawn");
        Refuse(debug, "world.save");
        CHECK(!session.HasUnsavedChanges());
        CHECK(session.StopPlaying());
        CHECK(session.Play());
        CHECK(Run(debug, "entities") == initial);
    });
}

TEST(PlayerDebugPagesLargeScenesWithoutDroppingNames) {
    WithPlayer([](pixie::ProjectDebug& debug, pixie::ProjectSession&, const fs::path&) {
        for (int i = 0; i < 21; ++i) Run(debug, "spawn " + std::to_string(i));
        const std::string name(300, 'a');
        const auto id = Run(debug, "spawn " + name).at("id").get<std::string>();
        CHECK(Run(debug, "inspect " + id).at("name") == name);
        const auto all = Run(debug, "world.entities");
        const auto first = Run(debug, "entities");
        CHECK(first.at("next_offset") == 20);
        const auto last = Run(debug, "entities 20");
        CHECK(last.at("next_offset").is_null());
        auto combined = first.at("entities");
        for (const auto& entity : last.at("entities")) combined.push_back(entity);
        CHECK(combined == all.at("entities"));
        Refuse(debug, "entities -1");
        Refuse(debug, "entities 0 0");
        Refuse(debug, "entities 0 257");
    });
}

TEST(PlayerDebugControlsTheSessionAndRejectsInvalidOrAutomatedInput) {
    WithPlayer([](pixie::ProjectDebug& debug, pixie::ProjectSession& session, const fs::path&) {
        pixie::DebugConsole console(true, 0);
        console.SetPlayerDebug(debug);
        CHECK(console.Execute("pause"));
        CHECK(debug.Paused() && session.IsPaused());
        const auto start = session.GetWorld().Steps();
        session.Advance(0.2);
        CHECK(session.GetWorld().Steps() == start);
        Run(debug, "step");
        Run(debug, "step 3");
        CHECK(session.GetWorld().Steps() == start + 4);
        CHECK(session.IsPaused());
        Run(debug, "time-scale 0.5");
        CHECK(debug.TimeScale() == 0.5 && session.TimeScale() == 0.5);

        const auto before = Run(debug, "stats");
        for (const auto* line : {"step -1", "step 1x", "step 10001", "time-scale 9", "time-scale nan",
                                 "inspect bad-id", "rename", "add", "world.create {", "world.create []",
                                 "world.hello", "world.prepare_capture", R"(world.capture {"name":"probe"})",
                                 R"(world.key {"key":65,"down":true})", R"(world.advance {"seconds":0.1})",
                                 R"(world.trigger_post {"kind":"key","code":65,"edge":"press"})",
                                 "world.stop", "world.reset", "game.dev.describe", "world.export"})
            Refuse(debug, line);
        CHECK(Run(debug, "stats") == before);
        CHECK(console.Execute("resume"));
        CHECK(!debug.Paused() && !session.IsPaused());
        session.Advance(0.2);
        CHECK(session.GetWorld().Steps() > start + 4);
    });
}

#ifdef PIXIE_DEV_CHANNEL
TEST(PlayerDebugAndDevOpsAgreeOnTheSameScene) {
    WithPlayer([](pixie::ProjectDebug& debug, pixie::ProjectSession&, const fs::path& folder) {
        Player other;
        other.Start(folder);
        pixie::dev::WorldDispatcher dispatcher(other.session);
        int sequence = 0;
        auto rpc = [&](const char* method, Json params = Json::object()) {
            const Json request{{"jsonrpc", "2.0"}, {"id", ++sequence}, {"method", method}, {"params", params}};
            const auto reply = Json::parse(dispatcher.Dispatch(request.dump()));
            if (!reply.contains("result")) throw std::runtime_error(reply.dump());
            return reply.at("result").at("value");
        };
        rpc("world.hello");
        const auto initial = rpc("world.entities");
        CHECK(Run(debug, "world.entities") == initial);
        CHECK(Run(debug, "entities") == rpc("world.entities", {{"limit", 20}}));
        const auto id = initial.at("entities").at(0).at("id").get<std::string>();
        Run(debug, "rename " + id + " probe");
        rpc("world.rename", {{"id", id}, {"name", "probe"}});
        CHECK(Run(debug, "inspect " + id) == rpc("world.entity", {{"id", id}}));
        Run(debug, "pause");
        rpc("world.pause");
        Run(debug, "step 3");
        rpc("world.step", {{"count", 3}});
        Run(debug, "time-scale 0.5");
        rpc("world.time_scale", {{"value", 0.5}});
        CHECK(Run(debug, "stats") == rpc("world.stats"));
        CHECK(rpc("world.key", {{"key", 65}, {"down", true}}).at("queued_for_step") == true);
        Refuse(debug, R"(world.key {"key":65,"down":true})");
    });
}
#endif
