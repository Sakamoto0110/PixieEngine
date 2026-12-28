#include "pixie/runtime/ProjectFile.hpp"
#include "SceneSave.hpp"

#include "pixie/runtime/ComponentTypes.hpp"
#include "pixie/runtime/Scene.hpp"
#include "pixie/runtime/Shape.hpp"
#include "pixie/runtime/Transform2D.hpp"
#include "pixie/runtime/World.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>
#include <vector>

namespace pixie {
namespace {

using Json = nlohmann::ordered_json;

std::string PathText(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

std::filesystem::path FromText(std::string_view text) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

OpenedProject Failed(std::string error) {
    OpenedProject opened;
    opened.ok = false;
    opened.error = std::move(error);
    return opened;
}

// The folder's own name, also for a path that ends with a separator.
std::string FolderName(const std::filesystem::path& folder) {
    std::error_code error;
    std::filesystem::path normal = std::filesystem::absolute(folder, error).lexically_normal();
    if (!normal.has_filename()) {
        normal = normal.parent_path();
    }
    return PathText(normal.filename());
}

char LowerAscii(char ch) {
    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch;
}

bool IsDeviceName(std::string_view part) {
    auto stem = part.substr(0, part.find('.'));
    const auto last = stem.find_last_not_of(' ');
    stem = last == std::string_view::npos ? std::string_view{} : stem.substr(0, last + 1);
    for (const std::string_view name : {"con", "prn", "aux", "nul", "conin$", "conout$"}) {
        if (std::ranges::equal(stem, name, {}, LowerAscii)) return true;
    }
    if (stem.size() <= 3) return false;
    const auto prefix = stem.substr(0, 3);
    const auto suffix = stem.substr(3);
    return (std::ranges::equal(prefix, std::string_view{"com"}, {}, LowerAscii) ||
            std::ranges::equal(prefix, std::string_view{"lpt"}, {}, LowerAscii)) &&
           ((suffix.size() == 1 && suffix.front() >= '1' && suffix.front() <= '9') ||
            suffix == "\xC2\xB9" || suffix == "\xC2\xB2" || suffix == "\xC2\xB3");
}

bool IsDestinationPath(std::string_view path) {
    if (!IsProjectRelativePath(path) || !path.ends_with(".scene") ||
        path.find_first_of("\"*<>?|") != std::string_view::npos ||
        std::ranges::any_of(path, [](unsigned char c) { return c < 32; })) return false;
    for (const auto& part : FromText(path)) {
        const std::string name = PathText(part);
        if (name.empty() || name.back() == '.' || name.back() == ' ') return false;
    }
    return true;
}

std::string FoldPath(std::string_view path) {
    std::string folded(path);
    for (char& c : folded) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return folded;
}

std::string ValidateDestinations(const ProjectFile& project, const std::filesystem::path& folder) {
    if (!IsDestinationPath(project.startScene)) return "World needs a project-relative .scene path";
    std::set<DestinationId> ids;
    std::set<std::string> paths{FoldPath(project.startScene)};
    std::vector<std::filesystem::path> seen{folder / FromText(project.startScene)};
    for (const auto& scene : project.independentScenes) {
        if (scene.id == kWorldDestination || !ids.insert(scene.id).second)
            return "independent destination IDs must be unique and nonzero";
        if (!IsProjectDestinationName(scene.name)) return "invalid independent destination name";
        if (!IsDestinationPath(scene.path) || !paths.insert(FoldPath(scene.path)).second)
            return "independent destinations need distinct project-relative .scene paths";
        const auto path = folder / FromText(scene.path);
        for (const auto& prior : seen) {
            std::error_code error;
            if (std::filesystem::equivalent(prior, path, error))
                return "independent destination paths identify the same file";
        }
        seen.push_back(path);
    }
    return {};
}

std::string ReadDestinations(const Json& document, OpenedProject& opened) {
    const auto catalog = document.find("independentScenes");
    if (catalog == document.end() || !catalog->is_array()) return "project version 2 requires an independentScenes array";
    for (const auto& entry : *catalog) {
        if (!entry.is_object() || entry.size() != 3 ||
            !entry.contains("id") || !entry["id"].is_string() ||
            !entry.contains("name") || !entry["name"].is_string() ||
            !entry.contains("path") || !entry["path"].is_string()) return "invalid independentScenes entry";
        const auto& hex = entry["id"].get_ref<const std::string&>();
        DestinationId id = kWorldDestination;
        if (hex.size() != 16 || hex.find_first_not_of("0123456789abcdef") != std::string::npos ||
            std::from_chars(hex.data(), hex.data() + hex.size(), id, 16).ec != std::errc{}) {
            return "independent destination IDs must be 16 lowercase hexadecimal digits";
        }
        opened.file.independentScenes.push_back({id, entry["name"].get<std::string>(), entry["path"].get<std::string>()});
    }
    return ValidateDestinations(opened.file, opened.folder);
}

std::mutex destinationCatalogMutex;

} // namespace

bool IsProjectDestinationName(std::string_view name) {
    if (name.empty() || name.size() > 1024 || name.find('\0') != std::string_view::npos ||
        name.find_first_not_of(" \t\r\n") == std::string_view::npos) return false;
    try {
        (void)Json(name).dump();
        return true;
    } catch (const Json::type_error&) {
        return false;
    }
}

const ProjectDestination* ProjectFile::FindDestination(DestinationId id) const {
    const auto found = std::ranges::find(independentScenes, id, &ProjectDestination::id);
    return found == independentScenes.end() ? nullptr : &*found;
}

std::filesystem::path OpenedProject::StartScenePath() const {
    return folder / FromText(file.startScene);
}

std::filesystem::path OpenedProject::DestinationPath(DestinationId id, std::string& problem) const {
    problem.clear();
    const auto* scene = file.FindDestination(id);
    if (id != kWorldDestination && !scene) {
        problem = std::format("unknown destination {:016x}", id);
        return {};
    }
    if (!file.HasIndependentDestinations()) return StartScenePath();
    const std::string& relative = scene ? scene->path : file.startScene;
    const auto payload = folder / FromText(relative);
    std::error_code ec;
    const auto root = std::filesystem::canonical(folder, ec);
    if (!ec) {
        const auto resolved = std::filesystem::weakly_canonical(payload, ec);
        if (!ec && std::ranges::mismatch(root, resolved).in1 == root.end() && resolved != root) return payload;
    }
    problem = std::format("destination {:016x} does not resolve inside the project: {}", id, relative);
    return {};
}

bool IsProjectRelativePath(std::string_view path) {
    if (path.empty() || path.front() == '/' || path.find('\\') != std::string_view::npos ||
        path.find(':') != std::string_view::npos) {
        return false;
    }
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = std::min(path.find('/', start), path.size());
        const std::string_view part = path.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") {
            return false;
        }
        start = end + 1;
    }
    return true;
}

bool IsProjectAssetPath(std::string_view path, std::string_view suffix) {
    if (path.size() <= suffix.size() || !IsProjectRelativePath(path) ||
        !std::ranges::equal(path.substr(path.size() - suffix.size()), suffix, {}, LowerAscii) ||
        path.find_first_of("<>\"|?*") != std::string_view::npos ||
        std::ranges::any_of(path, [](unsigned char ch) { return ch < 32 || ch == 127; })) {
        return false;
    }

    for (std::size_t start = 0; start < path.size();) {
        const auto end = std::min(path.find('/', start), path.size());
        const auto part = path.substr(start, end - start);
        if (part.back() == '.' || part.back() == ' ' || IsDeviceName(part) ||
            (end == path.size() && part.size() <= suffix.size())) {
            return false;
        }
        start = end + 1;
    }
    return true;
}

OpenedProject OpenProjectFolder(const std::filesystem::path& folder) {
    std::error_code error;
    if (!std::filesystem::is_directory(folder, error)) {
        return Failed(std::format("{} is not a folder", PathText(folder)));
    }
    std::vector<std::filesystem::path> found;
    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
        if (entry.is_regular_file(error) && PathText(entry.path().extension()) == kProjectExtension) {
            found.push_back(entry.path());
        }
    }
    if (error) {
        return Failed(std::format("could not list {}: {}", PathText(folder), error.message()));
    }
    if (found.empty()) {
        return Failed(std::format("{} holds no {} file, so it is not a project", PathText(folder), kProjectExtension));
    }
    if (found.size() > 1) {
        return Failed(std::format("{} holds more than one {} file", PathText(folder), kProjectExtension));
    }

    std::ifstream in(found[0], std::ios::binary);
    if (!in) {
        return Failed(std::format("could not open {}", PathText(found[0])));
    }
    std::ostringstream text;
    text << in.rdbuf();
    Json document;
    try {
        document = Json::parse(text.str());
    } catch (const Json::parse_error& e) {
        return Failed(std::format("{} is not valid JSON: {}", PathText(found[0]), e.what()));
    }
    if (!document.is_object() || !document.contains("format") || document["format"] != std::string(kProjectFormat)) {
        return Failed(std::format("{} is not a project file: its format is not \"{}\"", PathText(found[0]),
                                  kProjectFormat));
    }
    if (!document.contains("version") || !document["version"].is_number_integer() ||
        document["version"].get<std::int64_t>() < 1) {
        return Failed(std::format("{} has no valid version", PathText(found[0])));
    }
    if (document["version"].get<std::int64_t>() > kProjectVersion) {
        return Failed(std::format("{} was written by a newer engine (version {}; this one reads up to {})",
                                  PathText(found[0]), document["version"].get<std::int64_t>(), kProjectVersion));
    }

    OpenedProject opened;
    opened.folder = folder;
    opened.path = found[0];
    opened.file.version = document["version"].get<int>();
    opened.file.name = document.contains("name") && document["name"].is_string()
                           ? document["name"].get<std::string>()
                           : PathText(found[0].stem());
    if (document.contains("startScene")) {
        if (!document["startScene"].is_string() || !IsProjectRelativePath(document["startScene"].get<std::string>())) {
            return Failed(std::format("the start scene of {} must be a path inside the project's folder, with "
                                      "forward slashes",
                                      PathText(found[0])));
        }
        opened.file.startScene = document["startScene"].get<std::string>();
    }
    if (opened.file.HasIndependentDestinations()) {
        if (std::string problem = ReadDestinations(document, opened); !problem.empty()) {
            return Failed(std::format("{}: {}", PathText(opened.path), problem));
        }
    }
    Json extras = Json::object();
    for (auto it = document.begin(); it != document.end(); ++it) {
        if (it.key() != "format" && it.key() != "version" && it.key() != "name" && it.key() != "startScene" &&
            (!opened.file.HasIndependentDestinations() || it.key() != "independentScenes")) {
            extras[it.key()] = it.value();
        }
    }
    if (!extras.empty()) {
        opened.file.extras = extras.dump();
    }
    return opened;
}

static std::string PublishProjectFile(const std::filesystem::path& path, const ProjectFile& project,
                                      detail::PendingWrite& pending) {
    if (!IsProjectRelativePath(project.startScene)) {
        return std::format("the start scene, \"{}\", is not a path inside the project's folder", project.startScene);
    }
    if (project.version != kLegacyProjectVersion && !project.HasIndependentDestinations()) return "invalid project version";
    if (project.HasIndependentDestinations()) {
        if (auto problem = ValidateDestinations(project, path.parent_path()); !problem.empty()) return problem;
    } else if (!project.independentScenes.empty()) {
        return "independent destinations require project version 2";
    }
    Json document = Json::object();
    document["format"] = std::string(kProjectFormat);
    document["version"] = project.version;
    document["name"] = project.name;
    document["startScene"] = project.startScene;
    if (project.HasIndependentDestinations()) {
        Json catalog = Json::array();
        for (const auto& scene : project.independentScenes) {
            catalog.push_back({{"id", std::format("{:016x}", scene.id)}, {"name", scene.name}, {"path", scene.path}});
        }
        document["independentScenes"] = std::move(catalog);
    }
    if (!project.extras.empty()) {
        const Json extras = Json::parse(project.extras, nullptr, false);
        if (extras.is_object()) {
            for (auto it = extras.begin(); it != extras.end(); ++it) {
                if (!document.contains(it.key())) {
                    document[it.key()] = it.value();
                }
            }
        }
    }
    const std::string text = document.dump(2, ' ', false, Json::error_handler_t::replace) + "\n";
    if (auto result = pending.Write(text); !result.ok) return result.error;
    return pending.Publish(path).error;
}

std::string WriteProjectFile(const std::filesystem::path& path, const ProjectFile& project) {
    detail::PendingWrite pending(path);
    if (auto result = pending.Reserve(); !result.ok) return result.error;
    return PublishProjectFile(path, project, pending);
}

std::string CreateProjectDestination(OpenedProject& project, std::string_view name, DestinationId& id) {
    return CreateProjectDestination(project, name, SceneDimension::Legacy, id);
}

std::string CreateProjectDestination(OpenedProject& project, std::string_view name,
                                     SceneDimension dimension, DestinationId& id) {
    if (!IsProjectDestinationName(name)) return "invalid independent destination name";
    const std::scoped_lock lock(destinationCatalogMutex);
    // Reserve before rereading the catalog so another process cannot publish in between.
    detail::PendingWrite catalog(project.path);
    if (auto result = catalog.Reserve(); !result.ok) return result.error;
    auto updated = OpenProjectFolder(project.folder);
    if (!updated.ok) return updated.error;
    if (updated.path != project.path || updated.file.startScene != project.file.startScene)
        return "project catalog changed; reopen the project before editing its destinations";
    if (!updated.file.HasIndependentDestinations() &&
        Json::parse(updated.file.extras, nullptr, false).contains("independentScenes")) {
        return "legacy independentScenes metadata conflicts with the version 2 catalog";
    }
    updated.file.version = kProjectVersion;
    DestinationId nextId = NewSceneId();
    while (updated.file.FindDestination(nextId)) nextId = NewSceneId();
    updated.file.independentScenes.push_back({nextId, std::string(name), std::format("scenes/independent-{:016x}.scene", nextId)});

    std::string error;
    const auto path = updated.DestinationPath(nextId, error);
    if (path.empty()) return error;
    std::error_code ec;
    if (std::filesystem::exists(path, ec) || ec) return "could not reserve the new independent scene path";
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return std::format("could not create the independent scene directory: {}", ec.message());
    if (auto problem = ValidateDestinations(updated.file, updated.folder); !problem.empty()) return problem;
    std::string text = R"({"format":"pixie-scene","version":2,"sceneScopes":[],"entities":[]})" "\n";
    if (dimension != SceneDimension::Legacy) {
        text = SceneTextWithDimension(text, dimension, error);
        if (text.empty()) return error;
    }
    const auto saved = SaveTextFile(text, path);
    if (!saved.ok) return saved.error;
    if (auto problem = PublishProjectFile(updated.path, updated.file, catalog); !problem.empty()) {
        std::filesystem::remove(path, ec);
        if (ec) problem += std::format("; could not remove the unpublished scene: {}", ec.message());
        return problem;
    }
    project.file = std::move(updated.file);
    id = nextId;
    return {};
}

std::string RenameProjectDestination(OpenedProject& project, DestinationId id, std::string_view name) {
    if (id == kWorldDestination || !IsProjectDestinationName(name)) return "invalid independent destination or name";
    const std::scoped_lock lock(destinationCatalogMutex);
    // Reserve before rereading the catalog so another process cannot publish in between.
    detail::PendingWrite catalog(project.path);
    if (auto result = catalog.Reserve(); !result.ok) return result.error;
    auto updated = OpenProjectFolder(project.folder);
    if (!updated.ok) return updated.error;
    if (updated.path != project.path || updated.file.startScene != project.file.startScene)
        return "project catalog changed; reopen the project before editing its destinations";
    auto& scenes = updated.file.independentScenes;
    const auto found = std::ranges::find(scenes, id, &ProjectDestination::id);
    if (found == scenes.end()) return std::format("unknown destination {:016x}", id);
    found->name = name;
    if (auto problem = PublishProjectFile(updated.path, updated.file, catalog); !problem.empty()) return problem;
    project.file = std::move(updated.file);
    return {};
}

OpenedProject CreateProjectFolder(const std::filesystem::path& folder) {
    return CreateProjectFolder(folder, SceneDimension::Legacy);
}

OpenedProject CreateProjectFolder(const std::filesystem::path& folder, SceneDimension dimension) {
    const std::string name = FolderName(folder);
    if (name.empty()) {
        return Failed(std::format("{} has no name to give the project", PathText(folder)));
    }
    std::error_code error;
    if (std::filesystem::exists(folder, error)) {
        if (!std::filesystem::is_directory(folder, error)) {
            return Failed(std::format("{} is a file, not a folder", PathText(folder)));
        }
        if (!std::filesystem::is_empty(folder, error)) {
            return Failed(std::format("{} is not empty; a new project needs an empty or new folder", PathText(folder)));
        }
    }
    if (!std::filesystem::create_directories(folder / "scenes", error) && error) {
        return Failed(std::format("could not create {}: {}", PathText(folder), error.message()));
    }

    ProjectFile project;
    project.name = name;

    // The start scene: one shape at the origin, so the view shows something and there is something
    // to select.
    ComponentTypes types;
    DescribeRuntimeComponents(types);
    World world(1);
    if (dimension != SceneDimension::ThreeD) {
        Entity shape = world.Create("shape");
        shape.Add<Transform2D>();
        shape.Add<Shape>(Shape{ShapeKind::Circle, pxVec2(40.0, 40.0), pxColorRgba(110, 170, 255)});
        AddToScene(shape);
    }
    auto scene = WriteScene(world, types);
    if (dimension != SceneDimension::Legacy) {
        std::string problem;
        scene = SceneTextWithDimension(scene, dimension, problem);
        if (scene.empty()) return Failed(std::move(problem));
    }
    if (const SceneReport saved = SaveTextFile(scene, folder / FromText(project.startScene)); !saved.ok) {
        return Failed(saved.error);
    }
    const std::filesystem::path path = folder / FromText(name + std::string(kProjectExtension));
    if (std::string written = WriteProjectFile(path, project); !written.empty()) {
        return Failed(std::move(written));
    }
    return OpenProjectFolder(folder);
}

} // namespace pixie
