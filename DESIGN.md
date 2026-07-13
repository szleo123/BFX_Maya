# BFX Maya Design and Codebase Guide

This document explains the current BFX Maya 0.6.6 implementation from the outside in. It is intended both as an architectural record and as an onboarding guide for a developer who has not read the code before.

## 1. Product definition

BFX Maya is an interactive brittle-fracture system for Maya 2025. Its defining operation is:

> Given a closed polygon solid and a point clicked on its visible surface, replace only a bounded neighborhood of that point with watertight fracture pieces, then let those pieces participate in Maya Bullet dynamics and remain eligible for later fracture.

This definition leads to five non-negotiable properties:

1. **Locality** — a click damages a tunable surface region, not the entire object.
2. **Visual fidelity** — preparation and collision acceleration must never replace the render mesh.
3. **Solid output** — every generated visible piece must be a closed, watertight volume.
4. **Recursive state** — a generated fragment can become the source of a later click.
5. **Interactive feedback** — aiming and parameter edits must remain responsive even when fracture itself requires heavier Boolean work.

The maintained target is Maya 2025 on Windows. The production path no longer contains CoACD, proxy-rendered fracture, legacy Maya ODE rigid bodies, or bounds-only debug fracture.

## 2. System overview

The plugin is deliberately split into four layers:

```mermaid
flowchart LR
    UI[PySide6 artist panel] --> PY[Python orchestration]
    VP[Viewport 2.0 click context] --> PY
    PY --> CMD[Maya C++ commands and nodes]
    CMD --> CORE[BFX Core]
    CORE --> MF[Manifold Boolean geometry]
    CMD --> GEO[Persistent Maya meshes]
    PY --> BULLET[Maya Bullet bodies and solver]
    PY --> SESSION[Scene registry and recursive state]
    GEO --> BULLET
```

| Layer | Language | Owns | Does not own |
| --- | --- | --- | --- |
| `core/` | C++17 | Mesh-independent fracture data, patterns, exact solid operations, connected-volume decomposition, collision LOD | Maya scene state, UI, Bullet nodes |
| `maya/` | C++17 + Maya API | Commands, dependency nodes, mesh import/export, Viewport 2.0 context, undoable DG changes | Artist workflow policy, Bullet orchestration |
| `scripts/bfx_interactive.py` | Python | Click transaction, recursive preparation, Bullet setup, session lifecycle, playback, display normalization | Exact fracture mathematics |
| `scripts/bfx_ui.py` | Python/PySide6 | Dockable UI, presets, settings persistence, live control updates | Geometry and physics algorithms |

This boundary is the central design decision. Expensive, correctness-sensitive geometry runs in native code. Maya's high-level Bullet and UI workflows remain in Python, where iteration is faster and Maya's own commands are readily available.

## 3. Repository map

```text
BFXPlugin/
├── CMakeLists.txt                 Project options and Manifold dependency
├── cmake/FindMaya.cmake           Maya SDK discovery and plugin suffix rules
├── core/
│   ├── include/bfx/               Maya-independent public data and algorithms
│   └── src/                       Core implementations
├── maya/
│   ├── BFXPlugin.mod.in           Maya module template
│   ├── include/bfx/maya/          Commands, nodes, and context declarations
│   └── src/                       Maya plugin implementations and registration
├── scripts/
│   ├── bfx_interactive.py         Workflow, session, recursive, and Bullet layer
│   ├── bfx_ui.py                  Dockable artist panel
│   └── *_smoke.py / benchmark.py  Mayapy integration and performance tests
├── tests/test_core.cpp            Native unit and geometry tests
└── media/                         README demonstrations and test asset
```

Important core files:

| File | Purpose |
| --- | --- |
| `core/include/bfx/FractureTypes.h` | IDs, proxy/pattern/compound records, request/result types, and fracture statistics. |
| `core/include/bfx/AssetCache.h` | Serializable preparation cache shared across the Maya node boundary. |
| `core/include/bfx/PatternFactory.h` | Grid, Voronoi, radial, and slice pattern creation. |
| `core/include/bfx/SourceMeshSnapshot.h` | Persistent source vertices, normals, faces, UV data, and source metadata. |
| `core/include/bfx/VisualSolid.h` | Durable closed-solid representation and Boolean/collision operations. |
| `core/include/bfx/SolidFracture.h` | Production local-damage fracture request and result. |
| `core/src/VisualSolid.cpp` | Manifold conversion, Boolean operations, connected components, and native spatial collision hulls. |
| `core/src/SolidFracture.cpp` | Damage-envelope construction, pattern clipping, shard grouping, and remainder extraction. |

Important Maya and Python files:

| File | Purpose |
| --- | --- |
| `maya/src/PluginMain.cpp` | Registers commands, nodes, click context, and deferred UI bootstrap. |
| `maya/src/BfxPrepareCmd.cpp` | Captures selected source geometry and creates a `bfxAsset`. |
| `maya/src/BfxFractureCmd.cpp` | Executes exact fracture and creates persistent Maya mesh pieces. |
| `maya/src/BfxClickContext.cpp` | Throttled hover hit testing and transient VP2 cursor drawing. |
| `maya/src/BfxAssetNode.cpp` | Prepared-source dependency node. |
| `maya/src/BfxFractureSetNode.cpp` | Per-session scene registry node. |
| `scripts/bfx_interactive.py` | Runtime coordinator and Bullet integration. Read this first for end-to-end workflow. |
| `scripts/bfx_ui.py` | UI construction and mapping from widgets to runtime options. |

`Geometry`, `ConvexClipper`, and the older convex `FractureSolver` remain useful core primitives and test coverage, but they are not the production visible-fracture path. The interactive path uses `SolidFracture` and Manifold.

## 4. Runtime lifecycle

### 4.1 Plugin load

`initializePlugin()` in `PluginMain.cpp` registers:

- commands: `bfxInfo`, `bfxPrepare`, `bfxFracture`, `bfxAssetInfo`, `bfxPreviewPattern`, and `bfxPreviewProxies`;
- context command: `bfxClickFractureContext`;
- dependency nodes: `bfxAsset` and `bfxFractureSet`.

It then schedules an idle callback that imports `bfx_interactive` and calls `bootstrap_plugin_ui()`. The idle boundary matters: Maya's main window and menu hierarchy are fully available by then. Bootstrap installs the **BFX** menu and opens the dockable panel. Plugin unload removes the UI and deregisters native types.

### 4.2 Preparation

Preparation is an inexpensive capture and indexing stage:

```mermaid
sequenceDiagram
    participant Artist
    participant UI
    participant Python
    participant Prepare as bfxPrepare
    participant Core
    participant Maya

    Artist->>UI: Prepare Selection + Arm
    UI->>Python: prepare_selection_for_click(options)
    Python->>Prepare: execute on selected polygon transform
    Prepare->>Maya: read object-space mesh and bounds
    Prepare->>Core: build pattern and triangle occupancy cache
    Core-->>Prepare: serialized AssetCache
    Prepare->>Maya: create bfxAsset and message connection
    Python->>Maya: enable viewport default material
    Python->>Maya: activate bfxClickFractureContext
```

`BfxPrepareCmd.cpp` performs these steps:

1. Resolve exactly one selected polygon transform and its visible mesh shape.
2. Read local bounds and source topology/statistics.
3. Serialize a `SourceMeshSnapshot` of the exact source mesh.
4. Generate the selected pattern deterministically from the UI parameters and seed.
5. Build a triangle-aware occupancy mask. Triangle/box SAT tests identify cells intersecting the surface; bidirectional ray tests help identify occupied volume. A bounds fallback exists only for sampling failure, not as replacement visible geometry.
6. Create a `bfxAsset` node, store cache and metadata, and connect the source transform's `message` attribute.

The source remains visually untouched. Preparation proxies and occupancy are planning data only.

### 4.3 Hover and live cursor

`BfxClickContext.cpp` owns the Maya tool context. Hover work is throttled to approximately 16 ms. It asks Python to raycast against prepared sources and valid generated pieces, then draws an orange circle and cross with `MUIDrawManager`.

The cursor is intentionally transient:

- it creates no transform, mesh, material, or selection;
- it creates no undo entry;
- its orientation follows the hit normal;
- its radius is queried from current UI settings on each redraw.

This is why changing `Impact radius` while armed updates both the marker and the next fracture without re-preparing the object.

### 4.4 Click transaction

Maya may invoke both click overloads for one physical click, so the context suppresses duplicates within 250 ms. It queues the actual transaction on Maya idle rather than editing the dependency graph or Bullet scene inside the mouse callback.

```mermaid
sequenceDiagram
    participant Context as VP2 context
    participant Python as bfx_interactive
    participant Fracture as bfxFracture
    participant Core as SolidFracture
    participant Maya
    participant Bullet

    Context->>Python: clicked hit point, normal, current controls
    Python->>Python: identify asset or recursive source
    Python->>Python: preserve inherited rigid-body velocity
    Python->>Fracture: exact source + impact request
    Fracture->>Core: fractureVisualSolid()
    Core-->>Fracture: shards + connected remainder islands
    Fracture->>Maya: create persistent watertight meshes
    Fracture-->>Python: output group and piece metadata
    Python->>Python: retire replaced source/body
    Python->>Bullet: create and configure new bodies
    Python->>Maya: register pieces and normalize display
```

The C++ command owns the undoable geometry/DG operation. Python adds Bullet only after the command has returned and its meshes are stable.

### 4.5 Playback and recursive fracture

Each generated piece stores enough BFX metadata to be rediscovered as a fracture target. When a generated piece is clicked:

1. Python validates or lazily creates a new source snapshot for that exact piece.
2. Linear and angular velocity are read from the old Bullet body.
3. The replaced body and any collision proxy parent are retired before new bodies enter the solver.
4. The piece is fractured through the same native `bfxFracture` command.
5. Child pieces inherit the previous motion and are registered with the current fracture set.

Lazy preparation avoids paying recursive setup cost for every shard when only a few will be clicked.

## 5. Geometry model

### 5.1 Coordinate spaces

The source snapshot and Manifold solid are stored in source object space. The click arrives in world space. `BfxFractureCmd.cpp` transforms the impact point, normal, and nominal radius into object space before calling the core. Output pieces receive local centroid pivots and are placed back under the fracture group in Maya space.

Uniform scale maps cleanly. Non-uniform scale necessarily approximates a single scalar impact radius; the command reports that condition. Before Bullet setup, Python bakes inherited fracture-group scale into generated geometry and records the determinant-based world-volume factor used for mass.

### 5.2 Visual solid

`VisualSolid` is the durable render-geometry abstraction. Its public mesh form is `SolidTriangleMesh`; internally, Manifold validates and represents the closed volume.

Core operations include:

- `makeVisualSolid()` from a triangle mesh;
- intersection, subtraction, and union;
- decomposition into connected volumes;
- serialization for recursive use;
- `collisionMesh(targetTriangles)` for physics-only support geometry.

Invalid, open, or non-manifold input is rejected with an actionable status. The system does not substitute a cube, voxel shell, or convex proxy for failed render geometry.

### 5.3 Damage envelope

The outer shape of an impact is not a pattern cell or an axis-aligned box. `SolidFracture.cpp` builds a rounded, surface-oriented envelope around the clicked point.

Conceptually:

```text
tangential radius = impact radius × surface spread
axial depth       = impact radius × depth/radius
```

The implementation samples 32 longitudes and 15 latitude rings. A seeded, multi-frequency boundary perturbation modifies the nominal ellipsoid according to `Boundary irregularity`. The envelope is rotated from its canonical +Z direction onto the clicked face normal and offset inward so the entry footprint lies on the visible surface.

This separation is important:

- the **envelope** determines where material is damaged;
- the **pattern** determines how that damaged material is subdivided.

It prevents the artificial cube-shaped holes produced by older occupancy-cell approaches.

### 5.4 Pattern subdivision

The prepared radial, Voronoi, grid, or slice cells are transformed into the local envelope frame. Each cell is intersected with the already-clipped damaged solid. Cells that fail broad phase or exact intersection are skipped. Surviving cell solids may be grouped and unioned, then decomposed into connected shards.

Because the final shard is `source ∩ damage envelope ∩ pattern cell`, the recognizable guide pattern can be strongly clipped on a thin, curved, or concave source.

### 5.5 Remainder and island detection

The aggregate remainder is:

```text
remainder = source − damage envelope
```

Subtracting a local volume can disconnect an object. The result is therefore decomposed into connected Manifold volumes before Maya mesh creation. Each `remainderIsland` gets:

- one closed visible mesh;
- one centroid pivot;
- one BFX piece record;
- one independent rigid body when physics is enabled.

This invariant prevents a single collider from spanning empty space between disconnected regions—the cause of earlier floating or implausibly linked parts.

### 5.6 Watertightness and conservation

All production shards and remainder islands are produced as closed Manifold solids. The core compares output volume with source volume and emits a warning if relative conservation error exceeds `1e-5`.

The system does not assign, replace, or override Maya shading groups. UV and shading metadata may be captured with a source snapshot for provenance and future extension, but generated geometry is intentionally left to Maya's ordinary shading workflow. Interactive arming enables viewport **Use Default Material** to avoid missing-shader green display without mutating object materials.

## 6. Collision and physics design

### 6.1 Render/collision separation

A fracture piece has two possible representations:

```mermaid
flowchart TD
    PIECE[Watertight fracture piece]
    PIECE --> VIS[Exact visible Maya mesh]
    PIECE --> COL[Physics-only collision representation]
    COL --> HULL[Detached shard: convex hull]
    COL --> COMP[Concave remainder: spatial support-hull compound]
```

The visible mesh always remains the exact Boolean output. Collision meshes are hidden helpers and may be aggressively simplified because they never render.

### 6.2 Detached shards

Ordinary impact shards use Maya Bullet's convex-hull collider. Fracture cells are generally compact, so this is fast and stable. A convex collider is also the native shape Bullet handles most efficiently.

### 6.3 Concave remainder

After several impacts, a remainder can be strongly concave. One convex hull would fill every crater and either overlap detached shards at frame one or prevent them from leaving. Feeding the entire dense render mesh into Maya's compound generation was accurate but slow.

`VisualSolid::collisionMesh(1024)` instead builds a native bounded collision LOD:

1. Select a 3–8 cell spatial resolution along the longest dimension, with other axes scaled by extent.
2. Bucket exact source triangles by centroid.
3. For each occupied bucket, retain support points in 14 fixed directions: the coordinate axes and cube diagonals.
4. Build a Manifold convex hull from those support points.
5. Append the resulting disconnected closed support shells into one hidden proxy mesh.

The algorithm is linear in source triangle count and bounded by target complexity. It preserves concavity at grid scale without running Maya `polyReduce` and without touching the visible mesh. The safe output cap is 8,192 collision triangles.

Python gives this helper to Maya Bullet as an Auto-Compound/HACD collider. “HACD” here is Maya Bullet's collider enum/name; BFX does not invoke the removed CoACD dependency.

### 6.4 Body configuration

`bfx_interactive.py` creates and configures bodies after geometry creation:

| Object | Bullet role | Collision shape |
| --- | --- | --- |
| Detached shard | Active rigid body | Convex hull |
| Connected remainder island | Active rigid body | Hidden native spatial-hull Auto-Compound |
| Ground | Passive rigid body | Thick box |

Mass is calculated as:

```text
mass = max(watertight object-space volume × baked world-volume scale × density, 1e-6)
```

Collision margins scale with the smallest piece extent and are clamped to `1e-5 … 0.002`. The Bullet scene enables split impulse and increased solver iterations. BFX uses a thick static ground box rather than an infinitely thin plane.

### 6.5 Collision filtering and retirement

BFX uses explicit groups:

| Group | Bit |
| --- | ---: |
| Environment | 1 |
| Remainder | 2 |
| Shard | 4 |

The all-piece collision mask is `7`, allowing ground, remainder, and shards to interact. Replaced source bodies are disabled and retired before children are created. This avoids stale hidden colliders pushing new pieces apart during the first simulation frames.

Inherited linear/angular velocity is copied during recursive fracture. Optional impact impulse and upward bias are applied afterward. Both default near zero because solver-driven separation and gravity give the most natural result.

## 7. Maya scene model

### 7.1 `bfxAsset`

`bfxAsset` is a dependency node representing a prepared source. Its fixed attributes store versioning, preparation state/counts, serialized core data, and a message connection to the source transform. Dynamic metadata records source topology, bounds, preparation backend, occupancy method, snapshot size, and diagnostic statistics.

The node does not compute geometry through Maya's dependency graph. It is a durable data/relationship record consumed by commands and Python orchestration.

### 7.2 `bfxFractureSet`

`bfxFractureSet` is a scene registry for one interactive session. It tracks:

- prepared assets;
- active and retired pieces;
- fracture output groups;
- last fracture and impact;
- markers, physics helpers, and previews;
- active counts, settings, expectations, and warnings.

Message arrays are used instead of name conventions wherever possible, so renaming Maya objects does not break ownership.

### 7.3 Output hierarchy

A typical session resembles:

```text
bfxFractureSet1                 # registry node
bfxAsset1                       # original prepared source
bfxFracture1                    # fracture output transform
├── bfxPiece1                   # watertight transform + mesh
├── bfxPiece2
└── ...
hidden collision helper(s)      # only for concave remainder physics
bulletSolver1
bfxGround                       # optional passive body
```

Each output piece stores impact/fracture metadata, volume, source relationship, piece role, and recursive-state links. Fracture groups store aggregate statistics and the original request.

## 8. Command and context API

| Native type | Role |
| --- | --- |
| `bfxInfo` | Reports plugin/build information. |
| `bfxPrepare` | Captures one selected polygon solid and creates a `bfxAsset`. |
| `bfxFracture` | Fractures a prepared source at an explicit point/normal and creates output meshes. |
| `bfxAssetInfo` | Reports prepared asset data and diagnostics. |
| `bfxPreviewPattern` | Creates an inspection preview of the selected fracture pattern. |
| `bfxPreviewProxies` | Creates preparation/collision proxy diagnostics. |
| `bfxClickFractureContext` | VP2 hover/click tool with live impact marker. |
| `bfxAsset` | Prepared-source dependency node, type ID `0x0013B001`. |
| `bfxFractureSet` | Runtime registry dependency node, type ID `0x0013B002`. |

The artist UI should normally be preferred over calling native commands directly because `bfx_interactive.py` adds recursive state, Bullet bodies, source retirement, display cleanup, and session registration around the geometry command.

## 9. Python orchestration

`ClickFractureOptions` is the central runtime configuration object. It carries preparation, pattern, envelope, display, recursive, Bullet, ground, and playback options between the panel and the click transaction.

High-value entry points in `bfx_interactive.py`:

| Function | Responsibility |
| --- | --- |
| `bootstrap_plugin_ui()` | Install menu and show the singleton panel after plugin load. |
| `prepare_selection_for_click()` | Prepare selected mesh, create/update session, enable default material, and arm context. |
| `fracture_asset_at_point()` | Complete one geometry + recursive + Bullet transaction. |
| `prepare_generated_pieces()` | Eagerly prepare generated pieces when that optional mode is enabled. |
| `create_active_rigid_bodies()` | Create/configure Bullet bodies for new pieces. |
| `create_fracture_set()` | Create the persistent scene registry. |
| `enable_default_material_in_viewport()` | Set a viewport display option without assigning scene materials. |

Other helper groups manage raycasting, source validation, inherited velocity, collision proxy parenting, body retirement, ground/solver creation, display normalization, selection, reset/advance playback, and session cleanup.

The Python file is intentionally a coordinator. New geometry algorithms belong in `core/`; only Maya workflow and Bullet policy belong here.

## 10. UI design

`bfx_ui.py` builds a singleton dockable PySide6 panel. Settings are persisted with `QSettings`; `SETTINGS_VERSION` invalidates incompatible stored layouts or values. A refresh timer updates session status without blocking interaction.

The four tabs mirror runtime responsibilities:

1. **Prepare** — pattern, cell/proxy resolution, sites/sectors, angle, seed, and preview.
2. **Fracture** — envelope, piece cap, density, separation, alignment, visual and recursive policy.
3. **Physics** — bodies, ground, gravity, impulse, friction, restitution, playback, and solver controls.
4. **Session** — counts, validation, selection, playback helpers, and cleanup.

Presets are ordinary option bundles, not separate algorithms:

| Preset | Intended use |
| --- | --- |
| Realtime | Radial, modest piece count, small local radius, responsive iteration. |
| Quality | Voronoi with denser planning controls and a broader impact. |
| Large Destruction | More radial sectors, larger radius, and authored impulse. |

Controls update the armed context live. They should not trigger preparation unless they alter preparation data; envelope settings such as radius are intentionally click-time values.

## 11. Undo, ownership, and failure behavior

Native geometry commands implement Maya undo/redo. `bfxFracture` deletes its output and restores source visibility/selection on undo. Python-created Bullet/session helpers are ownership-linked and are removed by session cleanup or retired when their source is replaced.

The implementation prefers explicit failure over visual substitution:

- zero or multiple selected source meshes: reject preparation;
- open or non-manifold source: reject exact fracture;
- invalid recursive target or missing snapshot: report a user-facing warning;
- failed core cache parse: report asset corruption/version problem;
- Boolean conservation drift: retain result but surface a diagnostic warning;
- raycast miss: do not fracture a nearest or unrelated object.

Display cleanup removes selection and display-color overrides from generated meshes and hides Bullet helper shapes. No material assignment is performed.

## 12. Performance model

Preparation and click have intentionally different cost profiles.

### Preparation cost

Preparation reads the mesh once, builds a bounded pattern/occupancy cache, serializes the source, and creates one asset node. It is usually fast even for dense models because it does not create final fragments.

### Click cost

Click time grows with:

- source triangle count;
- number and complexity of pattern cells intersecting the envelope;
- Boolean intersections/unions and connected-component decomposition;
- number and density of output Maya meshes;
- Bullet body and collision helper construction.

A smaller impact commonly finishes faster because it touches fewer triangles and cells. The rigid-body path is slower than geometry-only fracture because it also creates bodies, constraints/settings, and collision LOD.

### Interactive safeguards

- Hover hit testing is throttled to ~16 ms.
- The cursor uses transient VP2 drawing.
- Heavy click work is deferred to Maya idle.
- Pattern broad phase skips cells that cannot intersect.
- Recursive preparation is lazy by default.
- Dense concave remainders use native bounded collision LOD rather than Maya mesh reduction.
- Collision LOD is generated only when rigid bodies are requested.

Maya scene changes still run on its main thread. Boolean fracture is therefore synchronous from the artist's perspective; there is no background worker or progressive result in 0.6.6.

## 13. Testing and validation

`tests/test_core.cpp` covers Maya-independent behavior including geometry utilities, clipping, cache serialization, pattern determinism, solid Boolean fracture, rounded envelopes, connected output, and collision LOD validity.

When Maya is enabled, CMake registers ten tests:

| Test | Coverage |
| --- | --- |
| `bfx_core_tests` | Native core unit and geometry behavior. |
| `bfx_maya_smoke` | Plugin load and basic solid-fracture command path. |
| `bfx_maya_bullet_smoke` | Bullet body creation, retirement, contact, and stability. |
| `bfx_maya_impact_envelope` | Local envelope geometry, including concave/torus behavior. |
| `bfx_maya_ui_smoke` | PySide6 schema and offscreen panel creation. |
| `bfx_maya_artist_workflow` | Prepare, arm, click, recursive session, and utilities. |
| `bfx_maya_demo` | Demonstration-scene generation. |
| `bfx_maya_benchmark` | Base fracture performance path. |
| `bfx_maya_visual_benchmark` | Exact visual output performance. |
| `bfx_maya_interactive_benchmark` | Rigid-body interactive path and threshold. |

Run all configured tests with:

```powershell
ctest --test-dir build --output-on-failure
```

The most valuable manual regression is: prepare a closed sphere or torus, change radius while armed, click several separate locations, recursively click one remainder, then play frames 1–30 and inspect for stale colliders, initial explosion, tunneling, disconnected-body motion, and visible proxy substitution.

## 14. Build and packaging

The root CMake project exposes:

| Option | Default | Meaning |
| --- | ---: | --- |
| `BFX_BUILD_TESTS` | `ON` | Build/register native and available Mayapy tests. |
| `BFX_BUILD_MAYA_PLUGIN` | `OFF` | Build the Maya plugin target. |
| `BFX_ENABLE_MANIFOLD` | `ON` | Enable persistent Manifold visual-solid geometry. |

Manifold 3.4.1 is fetched, configured as a minimal static dependency, and embedded in `BFXMaya.mll`. Python/JavaScript bindings, cross sections, parallel support, downloads, and Manifold's own tests are disabled for this target.

`cmake/FindMaya.cmake` discovers headers and libraries from `MAYA_LOCATION`, constructs `Maya::Maya`, and supplies the Windows `.mll` export rules. `maya/BFXPlugin.mod.in` generates a versioned module:

```text
+ MAYAVERSION:2025 BFXPlugin 0.6.6 .
plug-ins: plug-ins/2025/0.6.6
scripts: scripts
```

Installation places the `.mll`, Python runtime files, and generated module descriptor under the selected Maya module prefix.

## 15. Extending the project

### Add a fracture pattern

1. Add the pattern kind and options in `core/include/bfx/PatternFactory.h` and related types.
2. Implement deterministic cell generation in the core.
3. Extend `BfxPrepareCmd.cpp` parsing and asset serialization.
4. Add UI choice and fields in `bfx_ui.py`, then map them into `ClickFractureOptions`.
5. Add native determinism/volume tests and a Mayapy visual smoke test.

The new cells should subdivide the damage envelope; they should not redefine the source or outer damage boundary.

### Add a fracture control

Classify it first:

- **Preparation-time control**: store it in the asset cache and require re-preparation.
- **Click-time control**: put it in `ClickFractureOptions`, query it live from the context, pass it through `bfxFracture`, and do not rebuild the asset.
- **Physics-only control**: implement it in Python/Bullet and expose an Apply action if it should affect existing bodies.

Increment `SETTINGS_VERSION` if persisted UI semantics become incompatible.

### Change the damage algorithm

Work in `SolidFracture.cpp` and keep the following invariants:

- source and output are valid closed solids;
- output pieces are connected components;
- remainder is computed from the same envelope used for damaged material;
- volume is conserved within tolerance;
- collision generation remains separate.

### Change collision approximation

Work behind `VisualSolid::collisionMesh()` and preserve the exact visible mesh. Validate every emitted support shell as closed, maintain a strict complexity cap, and extend both native and Bullet smoke tests. Avoid Maya modeling commands in the click path.

### Add another Maya version

Update the maintained module version matrix, compile with that Maya release's supported compiler, run the full Mayapy suite against its SDK/runtime, and package the `.mll` in the corresponding `plug-ins/<maya>/<bfx-version>` path. Merely changing `MAYAVERSION` is not sufficient validation.

## 16. Known limitations

- Maintained and packaged only for Maya 2025 on Windows.
- Sources must be closed, manifold polygon solids; open sheets require solidification before preparation.
- The workflow targets static polygon meshes, not live deforming/skinned geometry.
- Very dense sources and large, high-cell-count impacts can block Maya while synchronous Booleans and mesh creation complete.
- Non-uniform transforms make a world-space scalar impact radius approximate in object space.
- Materials are intentionally not propagated or assigned to generated faces. Viewport default material is enabled during interactive arming.
- Bullet uses convex/compound approximations rather than exact concave render meshes; very thin, tiny, or extremely fast pieces may still tunnel.
- There is no background fracture worker, GPU Boolean implementation, cross-platform package, or multi-Maya-version release matrix.

## 17. Design rationale and historical boundary

Several earlier approaches were removed after direct Maya testing:

- **Proxy-rendered fracture** made spheres, cylinders, and arbitrary models visibly turn into cubes or coarse convex pieces. Current proxies are collision/planning data only.
- **CoACD in the click path** introduced long pauses and crashes and still conflated collision decomposition with visible fracture. It is no longer a dependency.
- **One rigid body for disconnected remainder geometry** allowed a collider to bridge empty space and leave islands floating. Connected Manifold volumes now become separate pieces.
- **A single convex remainder hull** filled impact cavities and caused initial solver explosions or penetration. Native spatial support hulls retain local concavity.
- **Scene-node impact markers** polluted selection, undo, and shading state. The marker is now transient VP2 drawing.
- **Automatic material assignment** interacted unpredictably with Maya's shading state. BFX now assigns none and uses viewport default-material display while armed.

The result is a smaller conceptual system: one exact visible fracture pipeline, one Maya Bullet integration, one recursive session model, and one artist-facing panel.

## 18. Terminology

| Term | Meaning in BFX |
| --- | --- |
| **Source** | The currently intact solid being fractured; it may be the original mesh or a generated piece. |
| **Asset** | A `bfxAsset` preparation record connected to a source. |
| **Damage envelope** | Rounded surface-oriented solid that bounds one local impact. |
| **Pattern cell** | A radial/Voronoi/grid/slice subdivision clipped inside the envelope. |
| **Shard** | A detached connected solid produced inside the damaged volume. |
| **Remainder** | `source − damage envelope` before connected decomposition. |
| **Remainder island** | One connected solid component of the remainder. |
| **Visual solid** | Exact watertight geometry used to create the visible Maya mesh. |
| **Collision LOD/proxy** | Hidden approximate physics geometry that never replaces the visual solid. |
| **Retired piece/body** | Replaced recursive source disabled and retained only for session history/undo ownership. |

For a user-oriented introduction and installation instructions, return to [README.md](README.md).
