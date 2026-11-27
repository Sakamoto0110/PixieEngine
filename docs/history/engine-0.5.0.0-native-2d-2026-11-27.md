# PixieEngine 0.5.0.0 native 2D integration

**Lifecycle:** historical
**Roadmap source:** Direct owner request to reconcile the current Engine development checkout on 2026-11-27.
**Planning baseline:** `67adfd11180d8f4f1543dc1e03abcd011b496ec2`.
**Work IDs:** Direct integration work.
**Outcome:** Integrated independent playable destinations and their native 2D runtime and player features.
**Evidence:** Local Windows x64 producer and player checks listed below.
**Limitations:** Local Windows x64 Engine validation covers source builds and one installed authoring Release profile.

## Preserved roadmap

The owner requested integration of the active Engine work into the local main line. The scope covers independent destinations, sample-driven 2D capabilities, and the pending Engine setup documentation.

## Integrated changes

| Commit | Outcome |
| --- | --- |
| `97f59958d07e59f7ed31bf7194eca64b84498143` | Admit independent playable destinations in the runtime and C API. |
| `2ecfb0da45e82e658eed452053a625b59091590e` | Qualify destination routing and authored state restoration. |
| `c39311f2545e1b2c26ad9d44cd9ff621db2e1a3d` | Vendor miniaudio 0.11.26 and its license. |
| `4a0d510b24f0e948d0bcd3590236ff4250e74683` | Support revolute joints, character impacts, and bounded recovery from blocked movement. |
| `1030674ea7fc489960a7e6b6687aac4be605f154` | Add graph-based preloading, arrival markers, session WAV playback, polygon coverage, and native console controls. |
| `f9929378f59bd6f3e50ac570684f8f60d0216df7` | Exercise the features with the [Lumen Lab native player fixture](../../samples/scene-lab/README.md). |

The version rises to `0.5.0.0` under the pre-1.0 public API rule. The native C API declares revision 29. See the [product version policy](../development.md#product-version).

## Acceptance disposition

The producer tests use Windows 11 Pro x64, MSVC 19.51, AMD Ryzen 7 5700X, and AMD Radeon RX 580 2048SP. The native code and assets are pinned by the final fixture commit above.

| Check | Result |
| --- | --- |
| Native `ci` Release | 35/35 CTest cases passed. |
| Native `ci` Debug | 35/35 CTest cases passed. |
| Native `vs2026` Release | 34/34 CTest cases passed. The separate project-code invocation passed. |
| Native `vs2026` Debug | 34/34 CTest cases passed. The separate project-code invocation passed. |
| Native laboratory fixture | `scene-lab-route` exercises the playable route, explicitly preloaded transfers, state restoration, physics and lighting through DevChannel. |
| Installed authoring SDK Release | The installed consumer passed its 42 headless runtime checks. The package-built laboratory player started and opened its audio device. The vendored notice matched. |

The Visual Studio runs invoke the same `ProjectCodeTest.cmake` outside the CTest preset with a shorter scratch directory to stay within the nested MSBuild path limit.

The installed SDK catalog SHA-256 is `b5c1b44d97994a202610478bf29c8e460bcc76012b17ee76983664f4c35f9c49`.
Its authoring Release build ID is `dd66a5776b9aa3182bb9b518ecc7c791eea50777c41ab61e91ce30168385cb56`.

The implementation-stage preload mutation made the laboratory route observe on-demand loads and fail. The console mutations made the history reset and antialiasing checks fail. Restored sources pass the integrated matrix.
