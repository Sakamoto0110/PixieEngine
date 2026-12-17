#pragma once

#include <pixie/math/pxVec.hpp>

#include <cstddef>
#include <cstdint>

namespace pixie {

enum class GIAlgorithm3D { IrradianceProbes, LightPropagationVolume, ReflectiveShadowMap };

struct GISettings3D {
    GIAlgorithm3D algorithm = GIAlgorithm3D::IrradianceProbes;
    bool IndirectLightingEnabled = false;
    float IndirectIntensity = 1.0f;
    int BounceCount = 1;
    int ProbeResolution = 8;
    float ProbeSpacing = 1.5f;
    float UpdateBudgetMs = 2.0f;
    float VisibilityWeighting = 1.0f;
};

struct GIStatistics3D {
    double GIUpdateTimeMs = 0;
    double GIResolveTimeMs = 0;
    std::size_t ProbesUpdatedPerFrame = 0;
    std::size_t GIMemoryUsage = 0;
    double GIConvergenceTimeMs = 0;
    double GIVolumeUploadTimeMs = 0;
    std::size_t GIRaysTraced = 0;
    std::size_t GIVirtualPointLights = 0;
    float progress = 0;
    bool converged = false;
    bool resolveSampleAvailable = false;
    bool resolvedThisFrame = false;
    bool uploadedThisFrame = false;
};

struct GIRequest3D {
    GISettings3D settings;
    pxVec3f minimum{-10.0f};
    pxVec3f maximum{10.0f};
    // Advance after changing participating geometry or lights.
    std::uint64_t revision = 0;
    GIStatistics3D statistics;
};

struct GIVolume3D {
    unsigned texture = 0;
    pxVec3f origin{0};
    float spacing = 1;
    float intensity = 1;
    float visibility = 1;
    GIStatistics3D* statistics = nullptr;
};

} // namespace pixie
