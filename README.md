# BFX Maya

Interactive, local, recursive brittle fracture for Autodesk Maya.

**Maya 2025 · Windows · C++17 · Manifold Boolean geometry · Maya Bullet · PySide6**

<p align="center">
  <img src="media/hero_demo.webp" alt="BFX Maya interactive brittle fracture demonstration" width="100%">
</p>

BFX Maya turns a closed polygon mesh into an interactive fracture object. The artist points at the visible surface, sees the impact footprint in real time, and clicks to remove only the local damaged volume. The generated watertight fragments become Bullet rigid bodies and can be fractured again while preserving their physical state.

The project began as a modernization of an older implementation inspired by the brittle-fracture method described in `fractureSG2013.pdf`. Its production pipeline is now deliberately independent of the legacy architecture: exact render geometry, lightweight collision geometry, recursive scene state, and artist interaction are separate systems.

[Read the code and architecture guide](DESIGN.md)

## Plugin Features

### Local damage instead of whole-object shattering

The fracture is bounded by a surface-oriented damage envelope. `Impact radius`, `Fracture depth / radius`, `Surface spread`, and `Boundary irregularity` shape that envelope; the selected radial, Voronoi, grid, or slice pattern subdivides only the damaged region.

| Intact | Prepared and armed |
| --- | --- |
| <img src="media/workflow_01_intact.png" alt="Intact Stanford Bunny in Maya" width="100%"> | <img src="media/workflow_02_prepared.png" alt="Prepared Stanford Bunny with live BFX tool" width="100%"> |
| **Locally fractured** | **Bullet simulation** |
| <img src="media/workflow_03_fractured.png" alt="Locally fractured Stanford Bunny" width="100%"> | <img src="media/workflow_04_simulated.png" alt="Fracture pieces moving under Bullet physics" width="100%"> |

### Interactive tools

| Live impact cursor | Recursive fracture | Concave-source handling |
| --- | --- | --- |
| <img src="media/live_cursor.webp" alt="Live impact cursor following a torus surface" width="100%"> | <img src="media/recursive_fracture.webp" alt="Repeated recursive fracture on a cylinder" width="100%"> | <img src="media/torus.webp" alt="Interactive fracture on a concave torus" width="100%"> |
| The transient Viewport 2.0 marker follows the surface normal and updates immediately when the radius changes. | Detached fragments and connected remainder islands remain valid fracture targets. | A torus remains visually exact while its physics representation uses bounded collision support shells. |

| Patterned impacts | Tunable damage scale | Settled rigid bodies |
| --- | --- | --- |
| <img src="media/pattern.png" alt="Multiple patterned impacts on the Stanford Bunny" width="100%"> | <img src="media/radius.png" alt="Different local impact sizes on the Stanford Bunny" width="100%"> | <img src="media/physics_settled.png" alt="Fracture debris settled under Bullet physics" width="100%"> |

### What the current pipeline delivers

- Persistent, watertight visible shards produced by Manifold Boolean operations.
- Local surface-aligned fracture on convex, concave, and topologically complex closed meshes.
- Recursive clicking with inherited linear and angular velocity.
- Connected-island decomposition so disconnected geometry never shares one rigid body.
- Maya Bullet gravity, mutual collision, ground contact, mass, friction, restitution, and authored impact impulse.
- Separate render and collision representations: collision acceleration never replaces or coarsens the visible mesh.
- Fast triangle-aware preparation and native collision LOD generation for dense remainders.
- A dockable artist UI, automatic menu installation, live settings, session inspection, cleanup, and playback utilities.

The dense Stanford Bunny was also used during development as a stress case. A 140,776-face remainder produced a roughly 1,312-face native collision representation in 17–27 ms; a rigid-body click improved from roughly 5.4 seconds to 2.4–3.4 seconds on the development machine. These figures describe one machine and scene, not a guaranteed benchmark.

## User Guide

### 1. Prepare a source

1. Create or import a **closed, manifold polygon mesh** that represents a solid object.
2. Select its transform.
3. Open **BFX > Open Interactive Fracture** if the panel is not already visible.
4. Choose a workflow preset or adjust the preparation controls.
5. Click **Prepare Selection + Arm**.

Preparation captures the exact source surface and builds a lightweight occupancy cache used to guide fracture. It does not voxelize, convexify, or replace the visible object. BFX also enables **Shading > Use Default Material** in the active viewport when arming, avoiding Maya's green missing-material display without changing scene materials.

### 2. Aim and fracture

Move the pointer over the prepared mesh. The orange wireframe cursor shows the current entry footprint and follows the hit normal. Change `Impact radius` while the tool is armed and the cursor and next fracture update immediately—preparation is not repeated.

Click to fracture. Press Maya's Play button to let detached shards and remainder islands move under Bullet. Click any valid generated piece to fracture it recursively.

### 3. Choose a pattern

The pattern controls the internal subdivision of the rounded damage volume; it does not define the outer hole. Use **Preview Pattern** when you want to inspect it independently.

| Pattern | Character |
| --- | --- |
| **Radial** | Deterministically jittered sectors radiating from the impact. A strong default for interactive brittle damage. |
| **Voronoi** | Seeded, impact-biased cells: typically smaller fragments near the center and larger ones near the boundary. |
| **Grid** | Regular axis-aligned cells, useful for controlled tests or stylized destruction. |
| **Slice** | Directional slab-like cuts controlled by the slice angle. |

On a thin or curved surface, clipping removes much of each guide cell, so the final visible pieces can make the original pattern less obvious.

### 4. Shape the damage

The most important controls are in the **Fracture** tab:

| Control | Effect |
| --- | --- |
| `Impact radius` | Nominal size of the local damage region. |
| `Fracture depth / radius` | How deeply the impact penetrates relative to its radius. |
| `Surface spread` | Tangential footprint across the clicked surface. |
| `Boundary irregularity` | Seeded variation that breaks up an artificial perfect ellipsoid. |
| `Maximum pieces` | Caps the number of generated pieces; `0` means unlimited. |
| `Density` | Converts watertight piece volume into Bullet mass. |
| `Initial shard separation` | Adds a small authored gap. Keep near zero for natural fracture. |

`Align pattern to clicked face` should normally remain enabled. `Replace/hide fractured source` and `Retire replaced rigid body` are important for correct recursive sessions.

### 5. Tune the physics

The **Physics** tab controls whether new pieces become active rigid bodies and whether BFX creates a passive ground and gravity. It also exposes:

- impact impulse and upward bias;
- friction and restitution;
- ground size and height;
- gravity strength;
- playback range, step, and solver tolerance.

Detached shards use Bullet convex-hull colliders. A strongly concave remainder uses a hidden native spatial-hull Auto-Compound collider. Both drive the original watertight visible geometry. Mass is derived from each piece's solid volume and `Density`.

Keep `Initial shard separation` and `Impact impulse` near zero for gravity-led behavior. Increase impulse only when an explosive art-directed result is intended.

### 6. Manage a session

The **Session** tab reports active and retired pieces, physics helpers, the most recent fracture, and validation warnings. It also provides commands to select active pieces, select the last fracture, reset or advance playback, and clear generated session data.

### Interface reference

<img src="media/bfx_ui.png" alt="BFX Interactive Fracture 0.6.6 interface" width="520">

The panel has four tabs:

- **Prepare** — pattern selection, occupancy resolution, seed, and previews.
- **Fracture** — local damage geometry, piece limits, density, visuals, and recursive behavior.
- **Physics** — Bullet bodies, ground, gravity, material response, impulse, and playback.
- **Session** — state inspection, selection helpers, validation, and cleanup.

### Input and performance guidance

- Use a closed, consistently oriented, manifold polygon solid. Open or non-manifold meshes are rejected rather than silently approximated.
- Apply or bake extreme transforms when practical. Non-uniform scale is supported with documented approximations, but ordinary baked transforms are easier to reason about.
- Click cost grows with visible triangle count, the number of Boolean cells that intersect the impact, and Bullet setup. A smaller impact often clips fewer triangles and finishes faster.
- Preparation is intentionally inexpensive. The more substantial work occurs on click because BFX creates exact, durable output geometry at that moment.
- Very small, fast pieces can still tunnel in a discrete rigid-body simulation. Use sensible scene scale, modest impulse, and adequate solver steps.
- BFX intentionally assigns no shaders. Generated meshes participate in Maya's normal shading workflow; arming enables viewport default material for a predictable interactive display.

## How to install

### Supported target

- Autodesk Maya 2025
- Windows 64-bit
- A Maya-compatible Microsoft Visual C++ toolchain when building from source

Additional Maya versions and cross-platform packages are not currently maintained.

### Install a prebuilt module

Copy the complete BFX module into your Maya modules directory. The installed layout is:

```text
Documents/maya/modules/BFXPlugin/
├── BFXPlugin.mod
├── plug-ins/
│   └── 2025/
│       └── 0.6.6/
│           └── BFXMaya.mll
└── scripts/
    ├── bfx_interactive.py
    └── bfx_ui.py
```

Then:

1. Start Maya 2025.
2. Open **Windows > Settings/Preferences > Plug-in Manager**.
3. Find and load `BFXMaya.mll`; enable **Auto load** if desired.
4. The dockable panel and **BFX** menu are installed automatically.

If Maya was already running when the module was copied, restart Maya so it rescans module paths.

### Build and install from source

The first CMake configure downloads and statically embeds [Manifold](https://github.com/elalish/manifold) 3.4.1. Maya headers and libraries are read from `MAYA_LOCATION`.

Run the following from a **Visual Studio 2022 x64 Native Tools Command Prompt** (PowerShell syntax shown):

```powershell
cmake -S . -B build -G "NMake Makefiles" `
  -DCMAKE_BUILD_TYPE=Release `
  -DBFX_BUILD_TESTS=ON `
  -DBFX_BUILD_MAYA_PLUGIN=ON `
  -DMAYA_LOCATION="C:/Program Files/Autodesk/Maya2025"

cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build `
  --prefix "$env:USERPROFILE/Documents/maya/modules/BFXPlugin"
```

The test suite contains native core tests and Mayapy smoke, workflow, Bullet, UI, geometry, and performance tests. See [DESIGN.md](DESIGN.md#testing-and-validation) for the full test map.

### Verify the installation

After loading the plugin:

1. Confirm that **BFX** appears in Maya's main menu.
2. Confirm that **BFX Interactive Fracture 0.6.6** opens.
3. Create a polygon cube, select it, and click **Prepare Selection + Arm**.
4. Hover to see the live cursor, click once, then press Play.

If the plugin is not listed, check that `BFXPlugin.mod` is directly inside the installed module root and that its `plug-ins` and `scripts` paths still point to the copied directories.

---

The Stanford Bunny shown in the project media is used as a standard geometry stress case. The included `media/bunny.obj` has no embedded provenance or redistribution license; verify the original asset terms before redistributing it outside this project.
