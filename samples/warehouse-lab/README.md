# Warehouse Lighting Lab

**Document ID:** SAMPLE-WAREHOUSE-LAB-README

**Schema version:** 1

**Kind:** reference

**Lifecycle:** current

**Subject:** Warehouse Lighting Lab controls, setup, and indirect lighting experiments

**Surface:** introduction

**Boundary:** global

**Authority role:** non-normative

**Mutation:** authored

**Indexing:** include

In PixieEditor, select a compatible local-development SDK built from this
Engine revision and open `Warehouse Lighting Lab.pixie`. Press **Play** to
build and load `WarehouseLab-module`. The SDK needs the Warehouse Lab's
world-view and indirect-lighting APIs.

To build the standalone game, set `$sdk` to the absolute path of that installed
SDK. Run these commands in PowerShell from the Engine root with the Visual
Studio developer environment loaded:

```powershell
$engine = (Get-Location).Path
cmake -S samples/warehouse-lab -B build-warehouse -G 'Ninja Multi-Config' `
    "-DPIXIE_SDK_ROOT=$sdk" -DPIXIE_SDK_PROFILE=local-development `
    -DCMAKE_CONFIGURATION_TYPES=Release "-DPIXIE_OUTPUT_ROOT=$engine/build-warehouse/bin"
cmake --build build-warehouse --config Release --target WarehouseLab
./build-warehouse/bin/Release/WarehouseLab.exe --project "$engine/samples/warehouse-lab/Warehouse Lighting Lab.pixie"
```

| Input | Action |
| --- | --- |
| W, A, S, D | Move |
| Mouse | Aim and look down at the articulated body |
| Left click | Capture the pointer and throw a sphere |
| Right click or Esc | Release the pointer |
| E | Use a door, shutter, switch, or the flashlight in reach |
| F | Toggle the flashlight after picking it up |
| F4 | Toggle GI debug settings |
| Up / Down | Select a GI setting in the debug menu |
| Left / Right | Change the selected setting |
| Esc | Close the debug menu or release the pointer |

Open the entrance door and look just right of center for the switch. The
workbench is behind the concrete partition to the left. The staircase on the
right leads to the loft shutter. Both ground-floor shutters also respond to
**E**. For a dark-room test, close the exterior openings, turn the pendants
off, and toggle the handheld beam.

Beyond the main hall, a 16-meter-wide court gives access to six lighting
labs in the side and rear wings. Each lab has a wooden door, an exterior
shutter, an independent switch, and two or three pendants. The switch by
the main entrance controls the four main pendants. Close a lab door to
measure spill into the court, or open its shutter and test daylight with
the pendants off. Inside, concrete baffles provide areas of direct shadow.
Shinigami sculptures in chalk, copper, and slate provide different diffuse
and specular responses. Room 1 pairs red and blue, Room 3 pairs red and
green, and Room 6 combines red, green, and blue. A `Room N` name prefix
assigns a pendant or switch to its circuit. Pendant names ending in
`red`, `green`, or `blue` select the corresponding light and lit fixture.

## Indirect lighting

Start in **Irradiance Probes** mode. The fixed HUD stays visible in Play
with the debug menu closed. Change modes with **F4**, then wait for
**Ready** before comparing a surface. For a color-bleed comparison,
switch on a lab and compare the back of a baffle with indirect lighting
off and on from the same viewpoint.

| Setting | Effect |
| --- | --- |
| Algorithm | Select irradiance probes, LPV, or RSM at runtime |
| `IndirectLightingEnabled` | Start or stop GI and its resolve pass |
| `IndirectIntensity` | Scale indirect diffuse energy in the image without rebuilding the cache |
| `BounceCount` | Set the probe path depth, LPV propagation length, or RSM gather passes |
| `ProbeResolution` | Set the square resolution of probe ray samples or light-space captures |
| `ProbeSpacing` | Set the world-space lattice spacing in meters, subject to grid size limits |
| `UpdateBudgetMs` | Target worker processing time per rendered frame |
| `VisibilityWeighting` | Weight resolve visibility, RSM occlusion, and LPV wall blocking |

Irradiance Probes trace directions from each grid point, shade visible
surface hits, and sample a diffuse path for each additional bounce. LPV
injects light-space surface samples into six directional lobes and propagates
them through adjacent cells. RSM gathers light-space hits using their normal,
projected area, color, visibility, and distance, then uses the previous field
as the reflected source for additional gathers. These are bounded reference
implementations for comparison in the lab. See
[Dynamic Diffuse Global Illumination](https://jcgt.org/published/0008/02/01/),
[Cascaded Light Propagation Volumes](https://publikationen.bibliothek.kit.edu/1000026863),
and [Reflective Shadow Maps](https://users.soe.ucsc.edu/~pang/160/s13/proposal/mijallen/proposal/media/p203-dachsbacher.pdf#page=1).

The CPU worker updates a snapshot of authored triangle geometry and eligible
lights. The renderer publishes a completed volume and measures the additive
diffuse resolve on the GPU. Closing or opening a panel invalidates the cache
once the panel settles. Switching a circuit invalidates it immediately.
The flashlight, thrown balls, and animated character have direct lighting
and can receive diffuse GI. Their moving geometry or emission is excluded
from the snapshots. The pendants use their sampled poses for indirect
lighting while their direct lights keep swaying.
The debug menu holds the current pendant poses for image comparisons.

| HUD | Measurement |
| --- | --- |
| `GIUpdateTimeMs` | CPU time spent processing completed worker slices since the previous frame |
| `GIResolveTimeMs` | Last available GPU timestamp for the additive GI pass |
| `ProbesUpdatedPerFrame` | Completed probe or volume-cell updates, including successive transport passes |
| `GIMemoryUsage` | Participating CPU mesh payload, current GI work buffers, and uploaded volume, displayed in MiB |
| `GIConvergenceTimeMs` | Wall-clock time from invalidation to a completed volume, including frame pacing |
| `GIRaysTraced` | Geometry rays traced by the latest worker slices |
| `GIVirtualPointLights` | Surface samples captured as virtual point lights by LPV or RSM |
| `GIVolumeUploadTimeMs` | CPU submission time for the last completed volume upload |

The budget is checked between units of work. BVH construction is a single
worker job. Fine spacing, large bounce counts, and high resolution can
increase convergence time. The diffuse resolve covers opaque and
alpha-masked surfaces. Glass and frosted specimens keep their forward
material passes. Color bleed uses the average base color per source
material. Standalone **F3** also shows the registered metrics with
`--telemetry on`.

## Authoring

PixieEditor opens the 3D World in `scenes/main.scene`. The 189 placements use
independent reusable GLBs. Move the entrance door, windows, table,
flashlight, stairs, and pendants in the **StaticModel3D** Inspector. Play
rebuilds the collision and light poses from these authored transforms.
The flashlight and table have separate placement transforms.

`assets-source/create_props.py` writes the Blender GLB library, including
the wooden leaves with hinge pivots, separate window frames, both timber
textures, steel plates, concrete and dirt. Run it in Blender 5.3 with
`--background --factory-startup --python <script> -- <models directory>`.
An optional final path saves the reusable collections as a Blender file.
The scene layout is saved through the Editor.

The outdoor dirt slab is enlarged during play to exceed the camera's far
plane. The ground and loft use steel, and the rear workbench uses laminated
ash. Static spheres use polished metallic BRDF, clear tinted alpha blend,
and higher-roughness cloudy alpha blend. Polished spheres show light-source
reflections and the outdoor sky and earth tones. The indoor light volume
excludes the sky contribution. An open exterior leaf admits a shadowed sky
light at its aperture, alongside the directional sun. Each powered pendant
has an emissive rim and requests a shadow view. The direct renderer has
a 24-view capacity shared by the sun, flashlight, fixtures, and apertures.
