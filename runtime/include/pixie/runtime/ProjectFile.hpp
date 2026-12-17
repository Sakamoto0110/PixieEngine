#pragma once

#include "pixie/runtime/Export.hpp"
#include "pixie/runtime/ProjectDestination.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace pixie {

enum class SceneDimension;
// The project file's format name, the newest version this engine reads and writes, and its
// extension. A project is a folder holding one `<Name>.pixie` file and its scenes.
inline constexpr std::string_view kProjectFormat = "pixie-project";
inline constexpr int kLegacyProjectVersion = 1;
inline constexpr int kProjectVersion = 2;
inline constexpr std::string_view kProjectExtension = ".pixie";

// What a project file says. Paths are relative to the project's folder, with forward slashes, and
// never leave it: nothing in a project depends on the machine it is on, or on where the engine is.
struct ProjectDestination {
    DestinationId id;
    std::string name;
    std::string path;
};

struct ProjectFile {
    std::string name;
    std::string startScene = "scenes/main.scene";
    // Keys of the file that this engine does not know, as JSON text, written back unchanged.
    std::string extras;
    int version = kLegacyProjectVersion;
    std::vector<ProjectDestination> independentScenes;

    bool HasIndependentDestinations() const { return version == kProjectVersion; }
    PIXIE_RUNTIME_API const ProjectDestination* FindDestination(DestinationId id) const;
};

// A project found in a folder: its file's contents, the folder, and the file itself.
struct OpenedProject {
    bool ok = true;
    std::string error;
    ProjectFile file;
    std::filesystem::path folder;
    std::filesystem::path path;

    // The start scene's file.
    PIXIE_RUNTIME_API std::filesystem::path StartScenePath() const;
    // Empty on refusal. Legacy World keeps its existing path behavior.
    PIXIE_RUNTIME_API std::filesystem::path DestinationPath(DestinationId id, std::string& error) const;
};

// Reads the one `.pixie` file in `folder`. Fails when there is none, more than one, or it cannot be
// read; when its format or version is not this engine's; or when its start scene is not a relative
// path inside the folder.
PIXIE_RUNTIME_API OpenedProject OpenProjectFolder(const std::filesystem::path& folder);

// Writes a project file; returns what went wrong, or nothing.
PIXIE_RUNTIME_API std::string WriteProjectFile(const std::filesystem::path& path, const ProjectFile& project);

// Persists catalog edits and updates the in-memory catalog only on success.
PIXIE_RUNTIME_API bool IsProjectDestinationName(std::string_view name);
PIXIE_RUNTIME_API std::string CreateProjectDestination(OpenedProject& project, std::string_view name, DestinationId& id);
PIXIE_RUNTIME_API std::string CreateProjectDestination(OpenedProject& project, std::string_view name,
                                                      SceneDimension dimension, DestinationId& id);
PIXIE_RUNTIME_API std::string RenameProjectDestination(OpenedProject& project, DestinationId id, std::string_view name);

// Makes a new project in `folder`, which must be empty or not exist yet: the project takes the
// folder's name, and gets `<Name>.pixie` and `scenes/main.scene`, whose one entity is a shape at
// the origin. Returns the project as OpenProjectFolder would.
PIXIE_RUNTIME_API OpenedProject CreateProjectFolder(const std::filesystem::path& folder);
PIXIE_RUNTIME_API OpenedProject CreateProjectFolder(const std::filesystem::path& folder, SceneDimension dimension);

// True when `path` is relative, uses forward slashes, and has no "." or ".." part, so it stays
// inside the folder it is relative to.
PIXIE_RUNTIME_API bool IsProjectRelativePath(std::string_view path);
/// Checks a portable project-relative file reference with the given extension.
PIXIE_RUNTIME_API bool IsProjectAssetPath(std::string_view path, std::string_view suffix);

} // namespace pixie
