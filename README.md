# BFX Maya

Authors: Yilin Li and Linda Zhu

## Remake Status

This repository contains the modern BFX brittle-fracture core and Maya plugin.
The obsolete prototype backend, viewer, OBJ-export wrapper, and submodule have
been removed; `core/`, `maya/`, `scripts/`, and `tests/` are the supported code.

BFX 0.4 introduces a persistent visual-solid architecture. Valid closed source
meshes are fractured with Manifold 3.4.1 Boolean operations; every shard and
remainder remains an exact, watertight render solid that can be fractured
again. CoACD and occupancy hulls are collision/preparation data only and are
never promoted into visible geometry. Invalid or open inputs currently fall
back to the legacy proxy solver with an explicit warning; a volumetric repair
mode remains planned.

The dockable UI now defaults to Maya Bullet physics. Shards receive convex-hull
Bullet colliders immediately, the ground receives a passive Bullet plane, and
gravity is configured on `bulletSolverShape`. The legacy Maya rigid-body path
remains selectable for compatibility, but it is no longer the recommended
interactive workflow because it disables Maya's evaluation manager.

### Build the new core

From a Visual Studio developer shell:

```
cmake -S . -B build_core -DBFX_BUILD_TESTS=ON -DBFX_BUILD_MAYA_PLUGIN=OFF
cmake --build build_core
ctest --test-dir build_core --output-on-failure
```

From an ordinary PowerShell on Windows, initialize MSVC first:

```
cmd /c "call ""C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"" && cmake -S . -B build_core -G ""NMake Makefiles"" -DCMAKE_BUILD_TYPE=Release -DBFX_BUILD_TESTS=ON -DBFX_BUILD_MAYA_PLUGIN=OFF && cmake --build build_core && ctest --test-dir build_core --output-on-failure"
```

Useful options:

- `BFX_BUILD_TESTS=ON`: build the new core tests.
- `BFX_BUILD_MAYA_PLUGIN=ON`: build the new lightweight Maya plugin target.
- `MAYA_LOCATION=/path/to/Maya`: Maya install path for plugin builds.
- `BFX_ENABLE_MANIFOLD=ON`: fetch and statically build the pinned Manifold
  Boolean backend (enabled by default). For offline builds, set
  `FETCHCONTENT_SOURCE_DIR_MANIFOLD` to an unpacked Manifold 3.4.1 source tree.

The detailed remake plan is in `REMAKE_PLAN.md`.

### Continuation checkpoint

Maya node names are not stable across repeated operations. Treat names such as
`bfxAsset#`, `bfxPiece#`, and `bfxFracture#` as creation patterns only; scripts
must use returned node names, message links, or source links. When a source mesh
has been prepared several times and that source is selected directly, BFX
intentionally resolves the source selection to the newest connected
`bfxAsset#`. Selecting an explicit `bfxAsset#` node still targets that exact
asset. This behavior is considered fixed unless a new regression appears.

### New Maya plugin surface

The remake plugin target is `BFXMaya`. It currently registers:

- `bfxInfo`: prints and returns the loaded remake/core version.
- `bfxPrepare`: creates a `bfxAsset` from the selected mesh/transform bounds
  and stores a generated grid, Voronoi, radial, or slice pattern cache. Optional
  `-meshOccupancy true` marks every proxy cell intersected by a source triangle
  using separating-axis tests, then retains enclosed cells with intersection
  rays. This covers thin/open surfaces that vertex/center sampling could miss.
  Prepared assets also record source mesh
  topology counts (`bfxSourceVertexCount`, `bfxSourceEdgeCount`,
  `bfxSourceFaceCount`, `bfxSourceTriangleCount`) and source shading-group
  count, plus object-space source bounds/extents (`bfxSourceBoundsMin*`,
  `bfxSourceBoundsMax*`, `bfxSourceExtent*`, `bfxSourceBoundsDiagonal`) for
  inspection and future visual-mesh clipping work. A lightweight
  `bfxSourceMeshSnapshot` text payload captures object-space source vertices,
  per-vertex normals when available, face connectivity, current-set
  face-vertex UVs when available, and per-face shading-group indices;
  `bfxAssetInfo` reports its byte size as
  `sourceMeshSnapshotBytes` and validates it with the core snapshot parser.
  The command is undoable:
  undo removes the generated asset and restores the previous
  selection, while redo recreates the asset from the original source and
  options. Newly prepared assets carry `bfxCoordinateSpace=object`; runtime
  impact points remain world-space API inputs and are transformed through the
  source object's current inclusive matrix. Prototype assets without this marker
  retain the previous world-space behavior.
  An optional `proxyCacheData` path accepts prepared convex hulls without disk
  exchange. `scripts/bfx_coacd.py` uses it to run CoACD during authoring and
  cache true convex-decomposition hulls in the scene; impact-time fracture
  never invokes CoACD.
- `bfxFracture`: fractures the selected `bfxAsset`, or a source mesh/transform
  connected to one, with a cached pattern and creates a `bfxFracture#` group.
  Closed manifold sources use persistent Manifold Boolean shards and an exact
  remainder; `bfxGeometryBackend=manifoldBoolean` records this choice. Generated
  pieces carry `bfxPersistentVisualSolid` and serialized `bfxVisualSolidData`,
  so recursive preparation uses the visible mesh rather than collision hulls.
  Piece transforms are
  placed at compound centroids so their pivots are useful for animation and
  rigid-body handoff. Each `bfxPiece#` transform stores `bfxPieceId`,
  `bfxCompoundId`, `bfxConvexCount`, `bfxVolume`, `bfxSourceAsset`, and
  `bfxSourceObject` attributes for scripting/debugging. When a prepared source
  mesh snapshot is available, pieces also store approximate source-face
  ownership via `bfxSourceSnapshotUsed`, `bfxSourceFaceCount`, and
  `bfxSourceFaces`, mapping original source face centroids into the piece proxy
  bounds. `bfxSourceFaceMaterialIndices` stores the original source material
  index for each owned source face, and `bfxSourceMaterialCount` reports the
  number of source material indices represented by the piece. Pieces also
  report `bfxSourcePatchVertexCount`, `bfxSourcePatchFaceCount`,
  `bfxSourcePatchNormalCount`, `bfxSourcePatchUvCount`, and
  `bfxSourcePatchMaterialCount` for the
  source-surface patch clipped against the piece's actual convex proxy shapes, plus
  `bfxSourcePatchArea` for the clipped patch surface area. `bfxSourcePatchFaces` and
  `bfxSourcePatchFaceMaterialIndices` store the source face and material index
  for each clipped patch polygon. Use `-sourcePatches true` to emit optional
  child debug meshes for those clipped source patches; debug patch faces are
  assigned back to the original source shading groups when those groups still
  exist, and debug patch vertex normals and current-set UVs are preserved from
  the prepared source snapshot when available. Pieces and their debug patch children are connected with
  `bfxSourcePatchDebugMeshLink` / `bfxSourcePatchOwner` message links. The main
  output still uses proxy shard geometry.
  The output group also
  stores the source asset/object metadata, native `bfxSourcePatchCount` and
  `bfxSourcePatchArea` totals for the generated pieces, and a `bfxPieces`
  message array linked to generated piece transforms, plus `bfxSourceAssetLink` and
  `bfxSourceObjectLink` message links back to the prepared asset and source
  object. Use `-rigidBodies true` to hand generated pieces to Maya's active
  rigid body system, with per-piece mass derived from `bfxVolume * density`.
  Rigid bodies are created in one batch per event and each piece stores its
  resolved node in `bfxRigidBodyNode` for faster runtime lookup.
  `-normalX/-normalY/-normalZ` optionally rotates the pattern's reference +Z
  axis onto an object-space impact normal. Fracture groups store the supplied
  normal in both world and object space for inspection and redo.
- `bfxAssetInfo`: reports script-friendly summary lines for the selected
  `bfxAsset` or connected prepared source mesh/transform, including proxy
  counts, source topology/bounds counts, parsed source mesh snapshot size and
  counts, pattern names, cell counts, group counts, and cell volumes.
- `bfxPreviewPattern`: creates a `bfxPatternPreview#` group with one preview
  mesh transform per cached pattern cell, useful for checking prepared fracture
  patterns before running `bfxFracture`. It accepts either the prepared asset or
  its connected source mesh/transform as selection, and undo removes the
  generated preview group.
- `bfxPreviewProxies`: creates a `bfxProxyPreview#` group with preview meshes
  for cached convex proxies, useful for inspecting proxy subdivision and
  `-meshOccupancy` preparation. It accepts either the prepared asset or its
  connected source mesh/transform as selection, and undo removes the generated
  preview group.
- `bfxAsset`: a dependency node for scene-serialized prepared fracture data.
  Its `coreData` string stores a deterministic `BFXCACHE` text payload with
  convex proxies, compounds, and reusable fracture patterns.
- `bfxFractureSet`: a dependency node for tracking an interactive fracture
  session through message links to prepared assets, fracture groups, generated
  pieces, preview groups, optional impact markers, and helper physics nodes.
- `bfxClickFractureContext`: a compiled `MPxContextCommand`/`MPxContext` that
  owns viewport press events and forwards screen coordinates into the Python
  raycast/session layer as one undo chunk. Maya batch mode automatically uses
  the tested dragger-context compatibility path because it has no GUI context.
- `scripts/bfx_ui.py`: a dockable PySide6 panel with Prepare, Fracture,
  Physics, and Session tabs; artist presets; persistent settings; preparation
  and proxy previews; live session validation; cleanup; and explicit CoACD
  dependency status/installation.
- `scripts/bfx_coacd.py`: optional authoring-time CoACD 1.0.11 integration.
  It reads triangle data directly from `MFnMesh`, produces convex hull proxies,
  and passes an in-memory cache payload to `bfxPrepare`. No OBJ files or
  subprocesses are used during decomposition or realtime fracture.
- `scripts/bfx_interactive.py`: a Maya Python helper layer for loading the
  plugin, preparing assets, fracturing at explicit world-space points, and
  activating a viewport click-to-fracture context. When no fixed asset is
  supplied, the context raycasts all visible prepared source meshes and
  fractures the hit asset. Generated pieces are lazily prepared when first
  clicked, avoiding one `bfxPrepare` asset per shard after every impact; eager
  preparation remains available for scripted workflows. The helper can set up a passive ground
  collider, gravity field, per-piece impulse/upward bias, friction, and
  bounciness for immediate rigid-body playback. It can also configure or
  retune the playback range and legacy rigid-solver start/tolerance settings so
  fracture sessions simulate from a predictable frame. When a generated rigid piece is fractured
  again, the helper can retire the source piece's old rigid body so hidden
  source fragments do not remain as invisible colliders. Replacement pieces
  inherit the source body's current linear/angular velocity, and fracturing an
  already-simulating source preserves the current playback frame instead of
  rewinding to the solver start. It also creates lightweight
`bfxFractureSet#` nodes that track prepared assets, fracture groups,
generated pieces, preview groups/cells, optional impact-radius markers, and
helper physics nodes through Maya message connections. The helper UI exposes grid/Voronoi/radial/slice preparation,
  cell counts, proxy subdivision, seeds, radial sectors, slice angle, Voronoi
  sites, mesh-occupancy proxies, and runtime physics/fracture controls,
  including gravity magnitude, impulse, upward bias, friction, bounciness,
  playback range, and solver tolerances.
  Viewport clicks also sample the hit polygon normal and, by default, align the
  pattern to the clicked surface; the UI can disable this behavior.
  Optional display materials distinguish generated fracture pieces, interior
  fracture faces, source meshes, impact markers, and ground colliders.
- `scripts/bfx_smoke.py`: a headless Maya smoke test for plugin loading,
  fracture, rigid bodies, ground/gravity setup, playback motion under gravity,
  non-default physics parameters, impact impulse, and generated piece
  auto-prepare. It also checks `bfxPrepare`, `bfxFracture`, and native preview
  command undo/redo.
- `scripts/bfx_benchmark.py`: a headless timing benchmark for repeated
  local-radius fracture calls, reporting average/max core `bfxElapsedMs`,
  end-to-end Maya command wall time, generated pieces, clip tests,
  broad-phase skips, and optional source-patch visual mesh counts. Flags also
  exercise the full interactive path with rigid bodies, display materials,
  ground/gravity, impulse, and eager versus lazy recursive preparation.
- `scripts/bfx_demo_scene.py`: a small demo-scene builder that creates a
  prepared cube, tracked fracture set, ground, gravity, pattern/proxy previews,
  shelf buttons, and an active click-fracture context.

The core currently includes deterministic grid, bounded Voronoi, radial, and
diagonal slice fracture pattern factories. Voronoi sites are generated from a seed so
interactive Maya tests and serialized scene data remain reproducible.

On a machine with Maya installed:

```
cmake -S . -B build_maya -DBFX_BUILD_TESTS=ON -DBFX_BUILD_MAYA_PLUGIN=ON -DMAYA_LOCATION="E:/Maya2025/Maya2025"
cmake --build build_maya --config Release
ctest --test-dir build_maya --output-on-failure
cmake --install build_maya --prefix path/to/maya/module/or/test/install
```

With `BFX_BUILD_TESTS=ON` and `BFX_BUILD_MAYA_PLUGIN=ON`, CTest runs the core,
Maya command, dockable-UI schema, optional CoACD, demo-scene, and three
benchmark tests through `mayapy`. The CoACD test is reported as skipped when
the optional user dependency has not been installed.

The Maya 2025 Release/NMake baseline keeps C++ assertions enabled in the test
executable and passes all nine configured tests when CoACD is installed. On the current development
machine, the repeated proxy benchmark averages about 0.67 ms in core / 20 ms
end-to-end; welded source-surface visuals average about 0.70 ms / 39 ms; and
the full rigid-body/material/ground/gravity interaction averages about
0.71 ms / 94 ms.
These are regression baselines rather than cross-machine guarantees.

The install prefix is a Maya module root. Add that directory to
`MAYA_MODULE_PATH` before starting Maya and the plugin/scripts can be found by
name:

```
set MAYA_MODULE_PATH=path\to\maya\module\or\test\install;%MAYA_MODULE_PATH%
```

Then in Maya:

```
loadPlugin BFXMaya;
python("import bfx_interactive; bfx_interactive.show_window()");
```

Loading `BFXMaya` installs a top-level `BFX` menu and opens the dockable panel
on Maya's next idle cycle; manual `importlib.reload()` calls are not part of the
normal workflow. Set Maya's `bfxAutoShowInteractiveUI` optionVar to `0` if only
automatic menu installation is desired.

In Maya after loading the built plugin:

```
bfxInfo;
polyCube -w 2 -h 2 -d 2 -n bfxTestCube;
string $asset = `bfxPrepare -cellsX 2 -cellsY 1 -cellsZ 1`; // selects the new bfxAsset
bfxAssetInfo; // reports prepared proxy/pattern/cache statistics
bfxPreviewPattern -patternIndex 0; // selects bfxPatternPreview#
select $asset;
string $result[] = `bfxFracture -patternIndex 0 -explode 0.5 -hideSource true`;
// $result[0] is the output group; remaining entries are the actual piece names.
```

After preparation, `bfxAssetInfo`, `bfxPreviewPattern`, `bfxPreviewProxies`,
and `bfxFracture` also accept the original connected source mesh/transform as
the active selection, so artists do not need to hunt for the internal
`bfxAsset` node before inspecting or testing another fracture.

Maya allocates numeric suffixes from the current scene, so names like
`bfxAsset#`, `bfxPiece#`, and `bfxImpactMarker#` are creation patterns, not
stable names to type later. Store the return value from `bfxPrepare`,
`bfxFracture`, or the Python helper calls when a script needs a specific node.
If a source mesh is prepared multiple times and then selected directly, BFX
intentionally resolves that source selection to the newest connected
`bfxAsset#` suffix; selecting a specific `bfxAsset` still uses that exact node.

Piece metadata can be queried directly from the generated transforms:

```
getAttr ($result[1] + ".bfxVolume");
getAttr ($result[1] + ".bfxCompoundId");
getAttr ($result[0] + ".bfxSourceAsset");
getAttr ($result[1] + ".bfxSourceObject");
getAttr ($result[1] + ".bfxSourcePatchFaceCount");
getAttr ($result[1] + ".bfxSourcePatchVertexCount");
getAttr ($result[1] + ".bfxSourcePatchNormalCount");
getAttr ($result[1] + ".bfxSourcePatchUvCount");
getAttr ($result[1] + ".bfxSourcePatchClipped");
getAttr ($result[1] + ".bfxSourcePatchArea");
getAttr ($result[1] + ".bfxSourcePatchFaces");
getAttr ($result[1] + ".bfxSourcePatchFaceMaterialIndices");
getAttr ($result[1] + ".bfxSourcePatchDebugMesh");
listConnections -source true -destination false ($result[0] + ".bfxPieces");
listConnections -source false -destination true ($result[0] + ".bfxSourceAssetLink");
```

Fracture-run metadata is stored on the output group:

```
getAttr ($result[0] + ".bfxPieceCount");
getAttr ($result[0] + ".bfxElapsedMs");
getAttr ($result[0] + ".bfxClipTests");
getAttr ($result[0] + ".bfxImpactRadius");
getAttr ($result[0] + ".bfxMaxPieces");
getAttr ($result[0] + ".bfxHideSource");
getAttr ($result[0] + ".bfxSourcePatchCount");
getAttr ($result[0] + ".bfxSourcePatchArea");
```

`bfxFracture` prints runtime milliseconds, convex clip tests, broad-phase
skips, and preserved exterior pieces. `-maxPieces` is an atomic runtime safety
limit: when an event would exceed it, BFX preserves the unfractured source
geometry and reports a warning rather than truncating the object:

```
bfxFracture -patternIndex 0 -maxPieces 6 -explode 0.25;
```

To create active Maya rigid bodies for the generated piece transforms:

```
string $asset = `bfxPrepare -cellsX 2 -cellsY 1 -cellsZ 1`;
select $asset;
string $result[] = `bfxFracture -patternIndex 0 -rigidBodies true -density 2.0 -hideSource true`;
getAttr ($result[1] + ".bfxRigidBodyMass");
ls -type rigidBody;
```

Interactive click-to-fracture helper:

```
python("import sys; sys.path.insert(0, r'E:/PHD application/BFX_Maya/scripts')");
python("import bfx_interactive");

polyCube -w 2 -h 2 -d 2 -n bfxClickCube;
python("import maya.cmds as cmds; import bfx_interactive; cmds.select('bfxClickCube'); asset = bfx_interactive.prepare_selected(cells_x=3, cells_y=2, cells_z=1); cmds.select(asset)");
python("import bfx_interactive; bfx_interactive.activate_click_context(radius=0.55, rigid_bodies=True, density=1.0, create_ground=True, gravity=True)");
```

After the context is active, click the prepared source mesh in the viewport.
The helper raycasts the source mesh, calls `bfxFracture` with the hit position,
creates rigid bodies when enabled, and lazily prepares a generated piece when
the user first clicks it again. For positive impact radii, the helper can also create a
`bfxImpactMarker#` sphere so the affected radius is visible and tracked with
the session. Impact markers store radius, diameter, and world-position metadata,
are linked back to the `bfxFracture#` group that created them, and
`fracture_set_summary()` exposes structured marker records for status checks.
After each viewport click, BFX shows a compact in-view status line with created
piece count, native fracture timing/clip stats, active/retired session pieces,
latest impact radius/position when available, and session warning count.
The `Retire Source Rigid Body` UI option is on by default for
repeated fracture, preventing hidden replaced pieces from continuing to collide
in Maya dynamics. Open the dockable PySide6 panel with:

```
python("import bfx_interactive; bfx_interactive.show_window()");
```

The default Realtime preset uses triangle-aware proxy occupancy. The Quality
preset uses CoACD convex decomposition. The first time Quality is used, click
`Install CoACD` in the Prepare tab; after confirmation BFX installs pinned
CoACD 1.0.11 and NumPy into `Documents/maya/BFX/vendor`, isolated from Maya's
installation. Set `BFX_COACD_PYTHON_PATH` before launching Maya to use a
different dependency folder. Installation is never automatic. CoACD is an
offline preparation option only—the cached C++ fracture path remains realtime.

A simple shelf can be installed from Maya after `scripts` is on `sys.path`:

```
python("import bfx_interactive; bfx_interactive.install_shelf()");
```

The shelf creates buttons for opening the UI, preparing the selected mesh for
click fracture, activating the click-fracture tool for prepared assets,
applying runtime physics/playback settings, resetting playback to the stored
session start, advancing playback to the stored session end, previewing fracture
patterns/proxies, selecting tracked session nodes, selecting only active visible
fracture pieces, selecting the pieces created by the latest tracked fracture,
selecting the latest impact marker, printing a session status summary, and
clearing tracked session nodes including helper physics.

To create a ready-to-click demo scene inside Maya:

```
python("import bfx_demo_scene; bfx_demo_scene.create_demo_scene()");
```

The UI's `Prepare Selection + Activate` button prepares the selected mesh using
the chosen pattern/proxy settings and then activates the click-fracture context.
The `Apply Runtime Settings` button updates tracked ground/gravity helpers,
active piece rigid-body friction/bounciness, playback range, and rigid-solver
step/tolerance settings without requiring another prepare or fracture action.
`Reset Playback` and `Advance Playback` use the runtime values stored on the
fracture set to rewind or advance the current simulation session. Reset also
restores captured initial piece transforms and rebuilds active piece rigid
bodies so repeated playback starts from a clean BFX state.
The demo scene enables source-patch visual mode by default, so clicked shards
show preserved exterior source surfaces plus interior cut visuals while proxy
geometry continues to drive physics.
Use `Apply Display Materials` to assign stable `bfxPieceMaterial`,
`bfxInteriorMaterial`, `bfxSourceMaterial`, and `bfxGroundMaterial` shading
groups during fracture. Generated fracture meshes are marked with hard edges
for crisp brittle shading. If the fractured source has a non-default material,
generated piece exterior face components inherit that source shading group while
cut/interior face components keep the fracture material. Generated piece transforms store
`bfxHardEdges`, `bfxEdgeCount`, `bfxExteriorMaterialSG`,
`bfxInteriorMaterialSG`, `bfxSourceFaces`, `bfxExteriorFaceCount`,
`bfxSourceFaceMaterialIndices`, `bfxInteriorFaceCount`, `bfxExteriorFaces`, and
`bfxInteriorFaces` metadata for debugging proxy exterior versus cut surfaces,
source-face ownership, and material assignment.
Enable `Debug Source Patch Meshes` in the UI, pass
`source_patches=True` to `bfx_interactive.fracture_asset_at_point`, or run
`bfxFracture -sourcePatches true` to create child `SourcePatch` mesh transforms
under generated pieces for inspecting source-surface patches clipped to the
actual piece convexes with original source shading groups applied per patch face
and source vertex normals/current-set UVs preserved when available. Use
`bfx_interactive.source_patch_debug_meshes_for_piece(piece)` to recover linked
patch meshes without relying on child names. Fracture-set summaries and
selection helpers also recover linked patch meshes from tracked pieces.
Pieces and patch meshes expose `bfxSourcePatchClipMode=convex` so scripts can
distinguish this exact path from earlier bounds-clipped prototype scenes.
Enable `Use Source Patch Visuals` in the UI, pass
`source_patch_visuals=True` to the Python fracture helpers, or run
`bfxFracture -sourcePatchVisuals true` to keep the proxy piece transform and
physics body but hide its direct proxy mesh shape, leaving the linked
source-patch child mesh as the visible surface. Closed cut contours are derived
from the complete clipped-surface boundary and triangulated as watertight fans,
including corners where several fracture planes meet. They are welded into the
same Maya mesh as the exterior. Exterior-only edges are smoothed, cap seams stay
hard, and cap components receive the fracture material. The visual mesh reports
`bfxCombinedVisualMesh`, `bfxVisualWeldedVertexCount`,
`bfxVisualBoundaryEdgeCount`, and `bfxVisualWatertight`. A source-derived mesh
is displayed only when it validates with zero boundary edges and meaningful
surface coverage relative to shard volume. Incomplete,
non-manifold, or fully internal contours use a closed proxy solid instead;
open exterior patches and separate cap sheets remain hidden debug data. Every
piece reports `bfxVisibleMeshWatertight`, `bfxProxyBoundaryEdgeCount`, and
`bfxProxyWatertight`. Invalid convex topology is closed through shape-preserving
tetrahedral shells; BFX no longer substitutes visible bounding boxes.
Disconnected boundary contours are supported and closed independently.
For multi-convex output pieces, touching internal contact faces are retained as
closed shells and counted in `bfxInternalContactFaceCount`; this preserves
watertight topology. Maya rigid bodies target the direct collision shape rather
than open debug children, with a safe box stand-in only for multi-shell contact
cases that Maya's legacy mesh collider rejects.
Interactive calls scale the prepared pattern to the requested impact radius and
emit the untouched outside region as a remainder compound. The radius therefore
controls fracture locality without deleting the rest of a large CoACD hull.
Default untextured shards use neutral concrete gray instead of debug green, and
viewport impacts clear hierarchy selection highlighting after completion.
For sources with unfrozen transform scale, the interactive helper bakes inherited
scale into every shard mesh before creating legacy Maya rigid bodies, resets the
fracture group to identity, and preserves the scale determinant in mass. This
avoids object-space collapse of large scaled CoACD meshes during playback.
Both the native command and Python visibility helper require source-surface
coverage validation before hiding the complete proxy. Maya 2025 duplicate VP2
press callbacks are filtered in the compiled context so one click queues one
fracture transaction.
For multi-hull CoACD assets, group zero is emitted as one untouched remainder
compound and each pattern cell emits at most one physical shard. The remainder
uses the complete proxy with exterior shading; source-derived cap fans are not
used for remainders or multi-convex shards where they could bridge concave torus
holes or multi-plane cylinder cuts.

Recursive fracture is currently representation-safe rather than universal.
Another click may prepare a shard only when it has a validated, closed visible
source surface; the UI propagates the selected occupancy/CoACD backend into that
generation. Proxy-only remainder compounds are rejected with a clear warning
instead of being voxelized or re-decomposed into a different visible shape.
Supporting exact repeated cuts of those remainders requires a persistent solid
CSG/source-boundary representation and remains future core work.
The UI also exposes session status/select/clear buttons so generated pieces,
tracked assets, fracture groups, impact markers, and helper physics can be
inspected or cleaned from the same tool window.

Prepared assets can be previewed from Python without disturbing the current
selection. Pass a fracture set to make preview nodes part of normal session
selection and cleanup:

```
python("bfx_interactive.preview_asset_pattern(asset, fracture_set=fracture_set, limit=32)");
python("bfx_interactive.preview_asset_proxies(asset, fracture_set=fracture_set, limit=32)");
```

The interactive helper tracks repeated fracture sessions in a `bfxFractureSet`
node:

```
python("import bfx_interactive");
python("fracture_set = bfx_interactive.create_fracture_set()");
python("asset = bfx_interactive.prepare_selection_for_click(fracture_set=fracture_set)");
```

Tracked scene data can be queried later:

```
python("print(bfx_interactive.assets_for_fracture_set(fracture_set))");
python("print(bfx_interactive.pieces_for_fracture_set(fracture_set))");
python("print(bfx_interactive.source_patch_debug_meshes_for_pieces(bfx_interactive.pieces_for_fracture_set(fracture_set)))");
python("print(bfx_interactive.interior_visual_meshes_for_pieces(bfx_interactive.pieces_for_fracture_set(fracture_set)))");
python("print(bfx_interactive.fracture_set_summary(fracture_set)['source_patch_area'])");
python("print(bfx_interactive.fracture_set_summary(fracture_set)['interior_visuals'])");
python("print(bfx_interactive.fracture_set_summary(fracture_set)['last_fracture_group'])");
python("print(bfx_interactive.fractures_for_fracture_set(fracture_set))");
python("print(bfx_interactive.impacts_for_fracture_set(fracture_set))");
python("print(bfx_interactive.physics_helpers_for_fracture_set(fracture_set))");
python("print(bfx_interactive.previews_for_fracture_set(fracture_set))");
```

`assets_for_fracture_set()`, `pieces_for_fracture_set()`, and
`impacts_for_fracture_set()` combine explicit
fracture-set links with native `bfxFracture#` source/piece group ownership
links, so the source asset, generated pieces, and impact markers can still be
recovered when a set tracks the fracture group but not every related node directly.
The same recovered nodes are used by `select_fracture_set_nodes()` and
`delete_fracture_set_nodes()`, so group-only session tracking remains useful
for inspection and cleanup.

Session helpers are available for cleanup and inspection:

```
python("bfx_interactive.select_fracture_set_nodes(fracture_set)");
python("bfx_interactive.select_active_fracture_pieces(fracture_set)");
python("bfx_interactive.select_last_fracture_pieces(fracture_set)");
python("bfx_interactive.select_last_impact_markers(fracture_set)");
python("bfx_interactive.print_fracture_set_summary(fracture_set)");
python("print(bfx_interactive.fracture_result_feedback(result, fracture_set))");
python("bfx_interactive.delete_fracture_set_nodes(fracture_set)");
python("bfx_interactive.refresh_fracture_set(fracture_set)");
```

`fracture_set_summary()` returns structured counts and validation warnings for
tracked assets, generated pieces split into active visible pieces and retired
hidden replacement sources, native fracture-group impact/radius/run metadata,
the most recent fracture group with its piece count and elapsed time,
source-patch and interior visual meshes, impact marker radii/positions, helper
physics, rigid bodies, hidden source colliders, source-patch visual-mode
integrity, playback/solver settings, and missing playback setup. Physics
validation is intent-aware: non-rigid debug/partial-fracture sessions do not
report missing rigid bodies, ground, or gravity as warnings, while simulation
sessions keep those checks enabled. The summary also reports the last applied
runtime tuning values stored on the fracture set, including ground height,
gravity magnitude, playback range, solver step/tolerance, friction, and
bounciness.
The compiled `bfxFractureSet#` node mirrors the ownership split with
native `bfxActivePieceCount` and `bfxRetiredPieceCount` attributes, and also
stores native physics-validation intent, runtime tuning values, and
last-fracture/last-impact status attributes.

`delete_fracture_set_nodes()` explicitly deletes rigid bodies attached to
tracked pieces before deleting the piece transforms. Reusable helper physics
nodes are preserved by default, but tracked helpers can be removed when desired:

```
python("bfx_interactive.delete_fracture_set_nodes(fracture_set, delete_physics_helpers=True)");
```

The older `delete_ground=True` and `delete_gravity=True` options are still
available for deleting the default `bfxGround` and `bfxGravity` helper names.

For scripts, explicit repeated fracture can be driven without a viewport:

```
python("import bfx_interactive");
python("import maya.cmds as cmds; cmds.select('bfxClickCube'); asset = bfx_interactive.prepare_selected(cells_x=2, cells_y=1, cells_z=1)");
python("result = bfx_interactive.fracture_asset_at_point(asset, (0, 0, 0), rigid_bodies=True, create_ground=True, gravity=True, impulse_strength=4.0, friction=0.6, bounciness=0.2, auto_prepare_pieces=True)");
```

Physics helper calls can also be used independently:

```
python("import bfx_interactive; bfx_interactive.ensure_physics_scene(ground_size=20.0, ground_y=0.0, gravity_magnitude=9.8)");
python("bfx_interactive.configure_playback_scene(start_frame=1, end_frame=120, solver_step_size=0.01, collision_tolerance=0.003)");
python("bfx_interactive.apply_runtime_scene_settings(fracture_set=fracture_set, gravity_magnitude=6.5, playback_start=3, playback_end=72, solver_step_size=0.015)");
python("bfx_interactive.reset_fracture_session_playback(fracture_set)");
python("bfx_interactive.advance_fracture_session_playback(fracture_set)");
```

Use `bfxPrepare -proxyX/-proxyY/-proxyZ` to subdivide the prepared convex
proxy cache separately from the visible fracture pattern. This gives partial
radius tests useful granularity. Without enough proxy cells, a small impact
radius has only coarse source chunks to accept or skip:

```
bfxPrepare -proxyX 4 -proxyY 2 -proxyZ 1 -pattern radial -sectors 12;
bfxFracture -patternIndex 0 -impactX -0.5 -impactY 0 -impactZ 0 -radius 0.4;
```

The smoke test includes this local-radius path: it prepares a cube with four
proxy cells, fractures near one side with a small radius, and verifies that an
outside multi-convex piece remains preserved instead of shattering the whole
prepared asset.

For non-box meshes, `-meshOccupancy true` keeps proxy cells intersected by
source triangles and cells whose centers test inside a closed mesh. Assets
record `bfxMeshOccupancyMethod`, occupied/total cell counts, and whether the
option was enabled. This is the fast realtime approximation; select the Quality
preset for CoACD convex decomposition:

```
polySphere -r 1 -sx 12 -sy 8 -n bfxOccupancySphere;
bfxPrepare -proxyX 5 -proxyY 5 -proxyZ 5 -meshOccupancy true;
bfxAssetInfo;
bfxPreviewProxies -limit 20;
```

The Realtime preset defaults to a 3x3x3 triangle-aware proxy grid, radial
fracture cells, welded source visuals, zero launch impulse, a small collision
separation, tighter legacy-solver settings, and a 64-piece safety cap. These
defaults make pieces fall under gravity instead of launching sideways while all
values remain artist-tunable. The Quality preset uses CoACD plus Voronoi cells
when visual/collision fidelity matters more than preparation time.
Activating the click tool shows its radius, piece cap, visual/physics modes,
recursive-preparation policy, surface alignment, and active-piece count in the
viewport. Each impact replaces that message with runtime/piece statistics;
click failures are also reported in-view instead of only in the Script Editor.

When any `-impactX`, `-impactY`, or `-impactZ` flag is provided, the cached
fracture pattern is offset so its prepared center aligns to that impact point:

```
bfxFracture -patternIndex 0 -impactX 0.5 -impactY 0 -impactZ 0 -explode 0.25;
```

If the shifted pattern no longer covers the full source proxy, the uncovered
outside region is emitted as exterior piece geometry instead of being dropped.

Voronoi preset:

```
polyCube -w 2 -h 2 -d 2 -n bfxVoronoiCube;
bfxPrepare -pattern voronoi -sites 12 -seed 42;
bfxPreviewPattern -patternIndex 0 -limit 12;
bfxFracture -patternIndex 0 -explode 0.4 -hideSource true;
```

Radial burst preset:

```
polyCube -w 2 -h 2 -d 2 -n bfxRadialCube;
bfxPrepare -pattern radial -sectors 12;
bfxPreviewPattern -patternIndex 0 -limit 12;
bfxFracture -patternIndex 0 -explode 0.35 -hideSource true;
```

Slice preset:

```
polyCube -w 2 -h 2 -d 2 -n bfxSliceCube;
bfxPrepare -pattern slice -cellsX 5 -sliceAngle 25;
bfxPreviewPattern -patternIndex 0 -limit 5;
bfxFracture -patternIndex 0 -explode 0.35 -hideSource true;
```

If you want to keep the actual asset name explicitly:

```
string $asset = `bfxPrepare -cellsX 2 -cellsY 1 -cellsZ 1`;
select $asset;
string $result[] = `bfxFracture -patternIndex 0 -explode 0.5 -hideSource true`;
// $result[0] is the output group; remaining entries are piece transforms.
```

Individual headless smoke test example:

```
E:/Maya2025/Maya2025/bin/mayapy.exe scripts/bfx_smoke.py --plugin build_maya_physics_nmake/bin/BFXMaya.mll
```

The smoke test advances Maya playback for a no-impulse fractured cube and
asserts that an active rigid piece moves downward under gravity.

Headless timing benchmark:

```
E:/Maya2025/Maya2025/bin/mayapy.exe scripts/bfx_benchmark.py --plugin build_maya_physics_nmake/bin/BFXMaya.mll --iterations 24
E:/Maya2025/Maya2025/bin/mayapy.exe scripts/bfx_benchmark.py --plugin build_maya_physics_nmake/bin/BFXMaya.mll --iterations 12 --source-patch-visuals
```

Headless demo-scene build check:

```
E:/Maya2025/Maya2025/bin/mayapy.exe scripts/bfx_demo_scene.py --plugin build_maya_physics_nmake/bin/BFXMaya.mll
```

## Repository

Clone the supported standalone repository without submodules:

```
git clone https://github.com/szleo123/BFX_Maya.git
```
