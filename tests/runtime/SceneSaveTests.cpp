#include "Check.hpp"
#include "Process.hpp"
#include "pixie_capi.h"
#include "pixie/platform/Window.hpp"
#include "pixie/runtime/Scene.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

namespace fs = std::filesystem;
using pixie::packaging::Utf8;
using Session = std::unique_ptr<PixieSession, decltype(&pixie_session_destroy)>;
fs::path executable;

std::string LastError() {
    std::array<char, 1024> text{};
    pixie_last_error(text.data(), static_cast<int32_t>(text.size()));
    return text.data();
}

void Require(PixieResult result) {
    if (result != PIXIE_OK) throw std::runtime_error(LastError());
}

Session Open(const fs::path& folder) {
    PixieSession* session = nullptr;
    Require(pixie_session_open_project(96, 96, Utf8(folder).c_str(), &session));
    return Session(session, pixie_session_destroy);
}

PixieSceneEditToken Revision(PixieSession* session) {
    PixieSceneEditToken token{};
    Require(pixie_project_revision(session, &token));
    return token;
}

std::string Snapshot(PixieSession* session) {
    int32_t length = 0;
    Require(pixie_project_snapshot(session, nullptr, 0, &length));
    std::string snapshot(static_cast<std::size_t>(length) + 1, '\0');
    Require(pixie_project_snapshot(session, snapshot.data(), length + 1, &length));
    snapshot.resize(static_cast<std::size_t>(length));
    return snapshot;
}

std::string Read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("Failed to read " + Utf8(file));
    return {std::istreambuf_iterator<char>(in), {}};
}

void Write(const fs::path& file, const std::string& bytes) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << bytes;
    out.close();
    if (!out) throw std::runtime_error("Failed to write " + Utf8(file));
}

void Rename(PixieSession* session, const char* name) {
    std::uint32_t entity = 0;
    int32_t count = 0;
    Require(pixie_entities(session, &entity, 1, &count));
    CHECK(count == 1);
    Require(pixie_entity_set_name(session, entity, name));
}

struct Project {
    fs::path folder = fs::temp_directory_path() / ("pixie-save-" + std::to_string(pixie::NewSceneId()));
    fs::path scene = folder / "scenes/main.scene";
    fs::path backup = folder / "scenes/main.scene.v1-backup";

    Project() {
        if (!fs::create_directory(folder)) throw std::runtime_error("Test folder already exists");
        Require(pixie_project_create(Utf8(folder).c_str()));
    }

    ~Project() {
        std::error_code error;
        fs::remove_all(folder, error);
    }
};

void CheckConflict(PixieResult result) {
    CHECK(result == PIXIE_ERROR_IO);
    CHECK(LastError().find("scene save conflict") != std::string::npos);
}

void CheckPending(PixieSession* session, const std::string& pending, PixieSceneEditToken expected) {
    const auto current = Revision(session);
    CHECK(current.session_identity == expected.session_identity);
    CHECK(current.world_revision == expected.world_revision);
    CHECK(current.authored_revision == expected.authored_revision);
    CHECK(pixie_project_unsaved(session) == 1);
    CHECK(Snapshot(session) == pending);
}

void CheckStaleSave(int format) {
    Project project;
    auto writer = Open(project.folder);
    if (format == 2) {
        const auto token = Revision(writer.get());
        Require(pixie_project_convert_scene_v2(writer.get(), &token));
    }
    auto stale = Open(project.folder);
    int32_t version = 0;
    Require(pixie_project_scene_version(stale.get(), &version));
    CHECK(version == format);
    const auto baseline = Read(project.scene);
    Rename(stale.get(), "pending");
    const auto pending = Snapshot(stale.get());
    const auto revision = Revision(stale.get());

    Rename(writer.get(), "saved by the other session");
    Require(pixie_project_save(writer.get()));
    const auto accepted = Read(project.scene);
    CHECK(accepted.find("saved by the other session") != std::string::npos);
    for (int attempt = 0; attempt < 2; ++attempt) {
        CheckConflict(pixie_project_save(stale.get()));
        CHECK(Read(project.scene) == accepted);
        CheckPending(stale.get(), pending, revision);
    }

    // Simulate explicit recovery of the base version. Retrying must now preserve the pending edit.
    Write(project.scene, baseline);
    Require(pixie_project_save(stale.get()));
    CHECK(pixie_project_unsaved(stale.get()) == 0);
    CHECK(Read(project.scene) == pending);
    Rename(stale.get(), "another accepted save");
    Require(pixie_project_save(stale.get()));
    CHECK(Snapshot(Open(project.folder).get()).find("another accepted save") != std::string::npos);
}

TEST(StaleV1SavePreservesBothEditsAndCanRetryAfterRecovery) {
    CheckStaleSave(1);
}

TEST(StaleV2SavePreservesBothEditsAndCanRetryAfterRecovery) {
    CheckStaleSave(2);
}

TEST(CleanSaveDetectsChangedBytesEvenWithIdenticalLengthAndTimestamp) {
    Project project;
    auto session = Open(project.folder);
    const auto stamp = fs::last_write_time(project.scene);
    auto external = Read(project.scene);
    external.replace(external.find("\"shape\""), 7, "\"other\"");
    Write(project.scene, external);
    fs::last_write_time(project.scene, stamp);
    CHECK(pixie_project_unsaved(session.get()) == 0);
    CheckConflict(pixie_project_save(session.get()));
    CHECK(Read(project.scene) == external);
    CHECK(pixie_project_unsaved(session.get()) == 0);
}

TEST(ADeletedSceneIsNotRecreatedByAnOlderSession) {
    Project project;
    auto session = Open(project.folder);
    Rename(session.get(), "pending after deletion");
    const auto pending = Snapshot(session.get());
    const auto token = Revision(session.get());
    const auto original = Read(project.scene);
    CHECK(fs::remove(project.scene));
    CheckConflict(pixie_project_save(session.get()));
    CHECK(!fs::exists(project.scene));
    CheckPending(session.get(), pending, token);
    Write(project.scene, original);
    Require(pixie_project_save(session.get()));
    CHECK(Read(project.scene) == pending);
}

TEST(SaveAndConversionLeaveExistingStagingFilesIntact) {
    for (bool convert : {false, true}) {
        Project project;
        auto session = Open(project.folder);
        Rename(session.get(), "staged edit");
        const auto baseline = Read(project.scene);
        const auto pending = Snapshot(session.get());
        const auto token = Revision(session.get());
        const auto staging = project.folder / "scenes/main.scene.saving";
        Write(staging, "owned by another writer");
        CHECK((convert ? pixie_project_convert_scene_v2(session.get(), &token)
                       : pixie_project_save(session.get())) == PIXIE_ERROR_IO);
        CHECK(fs::exists(staging) && Read(staging) == "owned by another writer");
        CHECK(Read(project.scene) == baseline);
        CHECK(!fs::exists(project.backup));
        CheckPending(session.get(), pending, token);
    }
}

TEST(LegacyPlayResetAndSavePreserveAuthoredEditsAndTheDiskRevision) {
    Project project;
    auto session = Open(project.folder);
    Rename(session.get(), "before play");
    const auto pending = Snapshot(session.get());
    Require(pixie_session_play(session.get()));
    Rename(session.get(), "runtime only");
    Require(pixie_session_reset(session.get()));
    Require(pixie_project_save(session.get()));
    CHECK(Read(project.scene) == pending);
    Require(pixie_session_stop(session.get()));
    CHECK(Snapshot(session.get()) == pending);
    CHECK(pixie_project_unsaved(session.get()) == 0);

    Rename(session.get(), "unsaved edit");
    const auto next = Snapshot(session.get());
    Require(pixie_session_play(session.get()));
    Rename(session.get(), "second runtime change");
    Require(pixie_session_reset(session.get()));
    auto writer = Open(project.folder);
    Rename(writer.get(), "saved during play");
    Require(pixie_project_save(writer.get()));
    const auto accepted = Read(project.scene);
    CheckConflict(pixie_project_save(session.get()));
    Require(pixie_session_stop(session.get()));
    CHECK(Snapshot(session.get()) == next);
    CHECK(pixie_project_unsaved(session.get()) == 1);
    CheckConflict(pixie_project_save(session.get()));
    CHECK(Read(project.scene) == accepted);
}

TEST(RestoringASnapshotPreservesTheRevisionReadAtOpen) {
    Project project;
    auto writer = Open(project.folder);
    const auto original = Snapshot(writer.get());
    Rename(writer.get(), "current on disk");
    Require(pixie_project_save(writer.get()));
    auto restored = Open(project.folder);
    Require(pixie_project_restore(restored.get(), original.c_str()));
    Require(pixie_project_save(restored.get()));
    CHECK(Read(project.scene) == original);

    writer = Open(project.folder);
    Rename(writer.get(), "newer than open");
    Require(pixie_project_save(writer.get()));
    const auto accepted = Read(project.scene);
    Require(pixie_project_restore(restored.get(), accepted.c_str()));
    Rename(restored.get(), "new pending edit");
    const auto pending = Snapshot(restored.get());
    const auto token = Revision(restored.get());
    CheckConflict(pixie_project_save(restored.get()));
    CHECK(Read(project.scene) == accepted);
    CheckPending(restored.get(), pending, token);
}

TEST(ConversionConflictCreatesNoBackupAndDoesNotInvalidateTheEditToken) {
    Project project;
    auto stale = Open(project.folder);
    auto writer = Open(project.folder);
    const auto baseline = Read(project.scene);
    Rename(stale.get(), "pending conversion");
    const auto pending = Snapshot(stale.get());
    const auto token = Revision(stale.get());
    Rename(writer.get(), "new v1");
    Require(pixie_project_save(writer.get()));
    const auto accepted = Read(project.scene);
    CheckConflict(pixie_project_convert_scene_v2(stale.get(), &token));
    CHECK(Read(project.scene) == accepted);
    CHECK(!fs::exists(project.backup));
    CHECK(!fs::exists(project.folder / "scenes/main.scene.converting"));
    CheckPending(stale.get(), pending, token);
    if (fs::exists(project.backup)) return;
    Write(project.scene, baseline);
    Require(pixie_project_convert_scene_v2(stale.get(), &token));
    CHECK(Read(project.backup) == baseline);
    CHECK(pixie_project_unsaved(stale.get()) == 0);
    Rename(stale.get(), "after conversion");
    Require(pixie_project_save(stale.get()));
    CHECK(Read(project.scene).find("after conversion") != std::string::npos);
    CHECK(Read(project.backup) == baseline);
}

using DestinationNames = std::map<std::uint64_t, std::string>;

DestinationNames Catalog(PixieSession* session) {
    DestinationNames names;
    int32_t count = 0;
    Require(pixie_project_destination_count(session, &count));
    for (int32_t i = 0; i < count; ++i) {
        std::array<char, 64> name{};
        std::uint64_t id = 0;
        int32_t length = 0;
        Require(pixie_project_destination_at(session, i, &id, name.data(), static_cast<int32_t>(name.size()), &length));
        CHECK(names.emplace(id, name.data()).second);
    }
    return names;
}

TEST(ReservedCatalogPreventsPreparingAnUnpublishedPayloadDirectory) {
    Project project;
    const auto catalog = project.folder / (project.folder.filename().string() + ".pixie");
    const auto scenes = project.folder / "scenes";
    fs::rename(scenes, project.folder / "payloads");
    auto text = Read(catalog);
    text.replace(text.find("scenes/main.scene"), 6, "payloads");
    Write(catalog, text);
    auto session = Open(project.folder);
    auto stage = catalog;
    stage += ".saving";
    Write(stage, "another writer's catalog");
    std::uint64_t other = 0;
    CHECK(pixie_project_destination_create(session.get(), "Blocked", &other) == PIXIE_ERROR_IO);
    CHECK(!fs::exists(scenes));
    CHECK(Read(catalog) == text && fs::exists(stage) && Read(stage) == "another writer's catalog");
    CHECK(fs::remove(stage));
    Require(pixie_project_destination_create(session.get(), "Allowed", &other));
    Require(pixie_project_destination_select(session.get(), other));
}

TEST(ReservedCatalogRefusesCreationAndRenameWithoutOrphaningPayloads) {
    Project project;
    auto session = Open(project.folder);
    std::uint64_t first = 0, other = 0;
    Require(pixie_project_destination_create(session.get(), "First", &first));
    const auto catalog = Catalog(session.get());
    const auto stage = project.folder / (project.folder.filename().string() + ".pixie.saving");
    Write(stage, "another writer's catalog");
    const auto files = [&] {
        std::map<fs::path, std::string> bytes;
        for (const auto& entry : fs::recursive_directory_iterator(project.folder))
            if (entry.is_regular_file()) bytes.emplace(entry.path(), Read(entry.path()));
        return bytes;
    };
    const auto before = files();
    CHECK(pixie_project_destination_create(session.get(), "Blocked", &other) == PIXIE_ERROR_IO);
    CHECK(files() == before && Catalog(session.get()) == catalog);
    CHECK(pixie_project_destination_rename(session.get(), first, "Blocked") == PIXIE_ERROR_IO);
    CHECK(files() == before && Catalog(session.get()) == catalog);
    CHECK(fs::remove(stage));
    Require(pixie_project_destination_rename(session.get(), first, "Renamed"));
    Require(pixie_project_destination_create(session.get(), "Added", &other));
    CHECK((Catalog(Open(project.folder).get()) == DestinationNames{{0, "World"}, {first, "Renamed"}, {other, "Added"}}));
}

TEST(SequentialCatalogEditsFromStaleSessionsPreserveUnrelatedEntries) {
    Project project;
    auto writer = Open(project.folder);
    std::uint64_t first = 0, second = 0, third = 0;
    Require(pixie_project_destination_create(writer.get(), "First", &first));
    Require(pixie_project_destination_create(writer.get(), "Second", &second));
    auto stale = Open(project.folder);
    Require(pixie_project_destination_rename(writer.get(), first, "Renamed first"));
    Require(pixie_project_destination_create(stale.get(), "Third", &third));
    Require(pixie_project_destination_rename(writer.get(), second, "Renamed second"));
    auto reopened = Open(project.folder);
    const DestinationNames expected{{0, "World"}, {first, "Renamed first"}, {second, "Renamed second"}, {third, "Third"}};
    CHECK(Catalog(reopened.get()) == expected);
    for (auto id : {first, second, third}) Require(pixie_project_destination_select(reopened.get(), id));
}

TEST(DestinationSwitchAndPlayKeepTheSavedBaseOfTheEditedScene) {
    Project project;
    auto stale = Open(project.folder);
    std::uint64_t id = 0;
    Require(pixie_project_destination_create(stale.get(), "Second", &id));
    auto writer = Open(project.folder);
    Require(pixie_project_destination_select(stale.get(), id));
    Require(pixie_project_destination_select(writer.get(), id));
    std::uint32_t entity = 0;
    Require(pixie_entity_create(stale.get(), "local scene", &entity));
    Require(pixie_entity_create(writer.get(), "external scene", &entity));
    Require(pixie_project_save(writer.get()));
    const auto accepted = Snapshot(writer.get());
    const auto originalWorld = Read(project.scene);
    Require(pixie_session_play(stale.get()));
    Require(pixie_session_stop(stale.get()));
    const auto pending = Snapshot(stale.get());
    const auto token = Revision(stale.get());
    CHECK(pending.find("local scene") != std::string::npos);
    CheckConflict(pixie_project_save(stale.get()));
    CHECK(pixie_project_destination_select(stale.get(), 0) == PIXIE_ERROR_ARGUMENT);
    CheckPending(stale.get(), pending, token);
    CHECK(Read(project.scene) == originalWorld);
    Require(pixie_project_destination_select(writer.get(), 0));
    Require(pixie_project_destination_select(writer.get(), id));
    CHECK(Snapshot(writer.get()) == accepted);
}

constexpr int kConflict = 2;

void WaitFor(const fs::path& path) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!fs::exists(path)) {
        if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error("Timeout waiting for " + Utf8(path));
        std::this_thread::yield();
    }
}

int RaceSave(PixieSession* session, bool convert) {
    const auto token = Revision(session);
    const auto result = convert ? pixie_project_convert_scene_v2(session, &token) : pixie_project_save(session);
    if (result == PIXIE_OK) return 0;
    CheckConflict(result);
    CHECK(pixie_project_unsaved(session) == 1);
    return kConflict;
}

void CheckCompetingProcesses(bool convert) {
    Project project;
    const auto original = Read(project.scene);
    auto session = Open(project.folder);
    Rename(session.get(), "parent edit");
    auto child = std::async(std::launch::async, [&] {
        return pixie::packaging::RunProcess(executable, {"--writer", Utf8(project.folder)});
    });
    WaitFor(project.folder / "ready");
    Write(project.folder / "start", "");
    const auto parentResult = RaceSave(session.get(), convert);
    const auto childResult = child.get();
    CHECK((parentResult == 0 && childResult == kConflict) || (parentResult == kConflict && childResult == 0));
    const auto saved = Read(project.scene);
    CHECK(saved.find(parentResult == 0 ? "parent edit" : "child edit") != std::string::npos);
    CHECK(saved.find(parentResult == 0 ? "child edit" : "parent edit") == std::string::npos);
    if (convert && parentResult == 0) {
        CHECK(fs::exists(project.backup) && Read(project.backup) == original);
    } else {
        CHECK(!fs::exists(project.backup));
    }
    CHECK(!fs::exists(project.folder / "scenes/main.scene.saving"));
    CHECK(!fs::exists(project.folder / "scenes/main.scene.converting"));
}

TEST(OnlyOneProcessCanCommitFromTheSameRevision) {
    CheckCompetingProcesses(false);
}

TEST(ConversionAndSaveCompeteForTheSameRevisionAcrossProcesses) {
    CheckCompetingProcesses(true);
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        pixie::Window window;
        if (!window.Create(96, 96, "Scene save tests", false)) return 1;
        window.MakeCurrent();
        if (argc == 3 && fs::path(argv[1]) == "--writer") {
            const fs::path folder(argv[2]);
            auto session = Open(folder);
            Rename(session.get(), "child edit");
            Write(folder / "ready", "");
            WaitFor(folder / "start");
            const auto result = RaceSave(session.get(), false);
            return check::Registry::Get().failures == 0 ? result : 1;
        }
        if (argc != 1) return 1;
        executable = fs::absolute(argv[0]);
        return check::RunAll();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Scene save test failed: %s\n", error.what());
        return 1;
    }
}
