# Tested MSVC flags for native fixtures

**Document ID:** GLOBAL-TESTED-MSVC-FLAGS
**Schema version:** 1
**Kind:** guide
**Lifecycle:** current
**Subject:** Reusing tested C++ fixture flags by SDK profile and configuration
**Surface:** guide
**Boundary:** global
**Authority role:** non-normative
**Mutation:** authored
**Indexing:** include

Use the **normal authoring** build as the reference. The following flag sets
passed H01 on Windows x64, MSVC 19.52.37029, CRT 14.52.37029, Windows SDK
10.0.26100.0 and an AVX2/FMA/F16C CPU. Inherit them from CMake. Reuse the
matching set without repeating compatibility research.

## C++ flags

| Applies to | Tested flags |
|---|---|
| Both configurations | `/std:c++20 /EHsc /W4 /WX /arch:AVX2` |
| Release | `/O2 /Ob2 /DNDEBUG /MD` |
| Debug | `/Od /Ob0 /RTC1 /Zi /MDd` |

- For an optimized fixture, select Release.
  [/O2](https://learn.microsoft.com/en-us/cpp/build/reference/o1-o2-minimize-size-maximize-speed?view=msvc-170)
  implies `/Ob2`. CMake already emits both. For future custom flags, treat an
  equivalent request as a no-op with a warning.
- Keep [/RTC1](https://learn.microsoft.com/en-us/cpp/build/reference/rtc-run-time-error-checks?view=msvc-170)
  with unoptimized Debug. Match the host CRT.
- Keep the [target defaults](../cmake/PixieTargetDefaults.cmake) and SDK-provided
  definitions and forced includes. Requalify changes to the toolchain, target
  architecture or flag combination. No isolated speedup is implied.

## x64 CPU targets

For a standalone fixture targeting **AVX1**, replace `/arch:AVX2` with
[`/arch:AVX`](https://learn.microsoft.com/en-us/cpp/build/reference/arch-x64?view=msvc-170).
Use only one CPU target per compilation.

> **Without AVX.** Omit all `/arch` options, including inherited ones, to use
> the MSVC x64 SSE2 default. The owner built a consumer with AVX disabled
> entirely and ran it successfully on a machine without AVX.

An isolated eight-float addition test passed in Debug and Release with both
the default target and `/arch:AVX` on an AVX2-capable host using MSVC
19.52.37029. Release emitted `ADDPS` and `VADDPS`, respectively. The AVX1
case has no runtime result from an AVX1-only CPU.

The [G8 SDK](../cmake/sdk/PixieEngineConfig.cmake.in) propagates `/arch:AVX2`.
[SDK preparation](../cmake/sdk/PixieSdk.cmake) rejects `PIXIE_AVX2=OFF`.
Changing consumer flags alone leaves the prebuilt SDK's AVX2/FMA/F16C
requirements in place.

## Native SDK profiles

| Profile | PIXIE_DEVELOPMENT | PIXIE_DEV_CHANNEL | Debug | Release |
|---|---|---|---|---|
| `authoring` · normal | ON | OFF | Passed | Passed |
| `local-development` · dev | ON | ON | Control | Control |
| `shipping` · distribution | OFF | OFF | Rejected by G8 | Passed |

Both authoring profiles load game modules. Only dev exposes native automation.
Debug and Release do not switch the channel. Select the [profile](../CMakeLists.txt)
explicitly in a separate build tree. A fresh source tree defaults to dev.

## Evidence and limits

H01, 22–23 December 2026. Each public G8 combination marked **Passed** ran
42 [installed consumer checks](../tests/sdk-consumers/CMakeLists.txt) with
Ninja. This validates consumer compilation and execution.

As a separate control, the [native suites](../tests/CMakeLists.txt) at Engine
`75278fce` passed 487 cases per configuration with Ninja Multi-Config.
The same optimization flags applied. Those source targets also used
`/permissive- /utf-8`. The SDK capability difference is
[native automation](../capi/src/SdkIdentity.hpp). Editor build parity is
outside this reference.

H01 recorded module refusals with MSVC 19.52.37032 and CRT 14.52.37029.
That pairing remains outside this list.
