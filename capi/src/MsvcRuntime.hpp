#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winver.h>
#endif

namespace pixie::sdk {

inline bool ValidMsvcFullVersion(std::int64_t version) noexcept {
    return version >= 190000000 && version < 200000000;
}

struct MsvcToolchain {
    std::int64_t fullVersion;
    std::int64_t stlVersion;
    std::int64_t stlUpdate;
};

inline bool CompatibleMsvcToolchain(MsvcToolchain producer, MsvcToolchain consumer) noexcept {
    return ValidMsvcFullVersion(producer.fullVersion) && ValidMsvcFullVersion(consumer.fullVersion) &&
        consumer.fullVersion >= producer.fullVersion && consumer.stlVersion == producer.stlVersion &&
        consumer.stlUpdate >= producer.stlUpdate;
}

#ifdef _WIN32
// MSVC 19.xx and its corresponding redistributable 14.xx share the minor/build numbers.
inline bool MsvcVersionBlockAtLeast(const void* block, std::int64_t compiler) {
    if (!block || !ValidMsvcFullVersion(compiler)) return false;
    void* value = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(block, L"\\", &value, &length) || length < sizeof(VS_FIXEDFILEINFO)) return false;
    const auto& version = *static_cast<const VS_FIXEDFILEINFO*>(value);
    if (version.dwSignature != VS_FFI_SIGNATURE || HIWORD(version.dwFileVersionMS) != 14) return false;
    const auto actual = static_cast<std::int64_t>(LOWORD(version.dwFileVersionMS)) * 100000 +
        HIWORD(version.dwFileVersionLS);
    return actual >= compiler % 10000000;
}
#endif

inline bool MsvcRuntimeAtLeast(const std::filesystem::path& path, std::int64_t compiler) {
#ifdef _WIN32
    if (!ValidMsvcFullVersion(compiler)) return false;
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size) return false;
    std::vector<BYTE> buffer(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, buffer.data())) return false;
    return MsvcVersionBlockAtLeast(buffer.data(), compiler);
#else
    (void)path;
    (void)compiler;
    return false;
#endif
}

inline bool LoadedMsvcRuntimeAtLeast(std::int64_t compiler, bool debug, std::string& diagnostic) {
#ifdef _WIN32
    static constexpr std::array releaseNames{L"msvcp140.dll", L"vcruntime140.dll", L"msvcp140_1.dll",
        L"msvcp140_2.dll", L"msvcp140_atomic_wait.dll", L"msvcp140_codecvt_ids.dll", L"vcruntime140_1.dll",
        L"vcruntime140_threads.dll", L"concrt140.dll"};
    static constexpr std::array debugNames{L"msvcp140d.dll", L"vcruntime140d.dll", L"msvcp140_1d.dll",
        L"msvcp140_2d.dll", L"msvcp140d_atomic_wait.dll", L"msvcp140d_codecvt_ids.dll", L"vcruntime140_1d.dll",
        L"vcruntime140_threadsd.dll", L"concrt140d.dll"};
    const auto& names = debug ? debugNames : releaseNames;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto module = GetModuleHandleW(names[i]);
        if (!module && i >= 2) continue; // Satellites need not be imported by every module.
        // Inspect the version resource of the loaded image, rather than a file that may have been updated on disk.
        const auto resource = module ? FindResourceW(module, MAKEINTRESOURCEW(VS_VERSION_INFO), MAKEINTRESOURCEW(16)) : nullptr;
        const auto data = resource ? LoadResource(module, resource) : nullptr;
        if (!data || !MsvcVersionBlockAtLeast(LockResource(data), compiler)) {
            diagnostic = "game module requires a compatible MSVC runtime at least as recent as its compiler; "
                "update the matching runtime and restart the host";
            return false;
        }
    }
    return true;
#else
    (void)compiler;
    (void)debug;
    diagnostic = "game module CRT admission requires Windows";
    return false;
#endif
}

} // namespace pixie::sdk
