# BFXPlugin Remake Plan

## Target

Rebuild BFXPlugin as a modern Maya plugin for interactive brittle fracture.
The target method remains the Muller, Chentanez, and Kim 2013 approach:
represent visual assets as VACD-style compounds of convex pieces, then apply
aligned convex fracture patterns at impact time to create new compounds.

This should be treated as a remake, not a patch pass over the old code.

Usable-target status: reached on 2026-07-10 with BFX 0.3.0. Maya 2025 now has
an interactive click-fracture tool with localized, surface-aligned patterns,
recursive fracture, welded source-surface shards, triangle-aware arbitrary-mesh
proxies, rigid-body/gravity/ground handoff, tunable outcome controls, session
cleanup, module packaging, and repeatable Debug/Release headless verification.
Items below the completed implementation summary are production-hardening and
quality improvements, not blockers for the requested interactive workflow.

## Continuation Notes

These notes are here to keep future compacted work focused on unfinished goals:

- Goal amendment after the Maya 2025 bring-up: keep the original remake goal
  active, but treat the current execution target as an interactive Maya plugin
  with fast click-fracture, physics handoff, source-surface visual shards, and
  repeatable headless verification. Do not restart from the old architecture.
- The Maya numeric suffix issue is resolved. Names like `bfxAsset#`,
  `bfxPiece#`, and `bfxFracture#` are creation patterns, not stable node names.
  Scripts should keep using returned node names or message/source links. When a
  source mesh has several connected prepared assets, native commands and Python
  helpers intentionally resolve source selection to the newest numeric suffix;
  direct `bfxAsset` selection remains explicit. Do not spend future slices on
  this unless a fresh regression is observed.
- The current highest-value unfinished path is usable visual output: move from
  proxy shard display plus debug source patches toward clipped source-surface
  meshes with production mesh replacement, while keeping realtime physics
  interaction fast. Source-patch vertex-normal and current-set UV preservation
  are now implemented for newly prepared assets.

## Current Remake Progress

Updated: 2026-07-10.

The remake now has a working C++ core and a Maya 2025 plugin path. The current
plugin is still a prototype, but it is no longer the old OBJ/export-driven
implementation.

Completed or working:

- New `bfx_core` target with deterministic geometry, convex clipping,
  serialized asset cache, fracture requests/results, and focused tests.
- New `BFXMaya` plugin target built with `MAYA_LOCATION`, separate from the
  legacy plugin/backend. The install target now emits a `BFXPlugin.mod` Maya
  module file alongside `plug-ins/<mayaVersion>` and `scripts`, so the package
  can be discovered through `MAYA_MODULE_PATH`.
- `bfxAsset` dependency node stores scene-serialized `BFXCACHE` data.
- `bfxPrepare` creates prepared assets from selected transform bounds and can
  generate grid, deterministic Voronoi, radial, or diagonal slice fracture
  patterns.
- Prepared proxy subdivision via `-proxyX/-proxyY/-proxyZ`, giving partial
  fracture radius tests useful runtime granularity.
- `bfxPrepare -meshOccupancy true` builds a mesh-aware proxy grid by testing
  source triangles against candidate cells with separating axes, then retaining
  enclosed cells with intersection rays. Thin/open surfaces no longer depend on
  landing a source vertex or proxy center inside a cell. Assets record the
  occupancy method and occupied/total cell counts.
- `bfxPrepare` now records source mesh topology, object-space source
  bounds/extents, shading-group counts, and a lightweight source mesh snapshot
  with source vertex normals and current-set face-vertex UVs when Maya provides
  them on the generated `bfxAsset#`; `bfxAssetInfo` reports those values, parses
  the snapshot through the core parser, and reports parsed snapshot counts.
  This is groundwork for later visual mesh clipping, but fracture output still
  uses proxy geometry.
- `bfxFracture` performs lightweight convex half-space clipping, broad-phase
  rejection, impact-centered pattern offset, exterior remainder preservation,
  max-piece limiting, and island splitting. Output `bfxFracture#` groups record
  impact point, impact radius, max-piece cap, hide-source flag, rigid-body
  settings, timing, and clip/broad-phase stats for later inspection.
- Generated `bfxPiece#` transforms now consume the parsed source mesh snapshot
  to record approximate original source-face ownership by face centroid,
  including parallel source face material indices. The ownership mapper lives in
  `bfx_core` so future visual clipping can reuse it outside Maya command glue.
  This is a source-aware visual mapping hook, but the emitted geometry is still
  proxy geometry rather than clipped original visual surfaces.
- Native asset-inspection, preview, and fracture commands can resolve the
  prepared asset from either the selected `bfxAsset` node or a connected
  prepared source mesh/transform, matching the Python helper workflow.
- Native fracture output groups and generated pieces now store
  `bfxSourceAsset` and `bfxSourceObject` string metadata, giving cleanup,
  repeated-fracture policy, and future native fracture-set integration a
  durable provenance hook.
- Native fracture output groups also expose a dynamic `bfxPieces` message array
  connected to generated piece transforms, so scripts can query group ownership
  without name conventions or Python-only session state.
- Native fracture output groups also expose `bfxSourceAssetLink` and
  `bfxSourceObjectLink` message links back to the prepared asset and source
  object while those nodes exist.
- Output is a `bfxFracture#` group plus separate `bfxPiece#` mesh transforms,
  with pivots at compound centroids and metadata attributes for volume,
  compound ID, convex count, source asset/object provenance and message links,
  group-to-piece message ownership, timings, impact, and broad-phase stats.
- `bfxPreviewPattern`, `bfxPreviewProxies`, and `bfxAssetInfo` provide
  scriptable debug/inspection surfaces for prepared assets or their connected
  source meshes. The Python helper and shelf/UI expose pattern/proxy preview
  buttons for selected prepared assets, and preview groups can be tracked by
  the active fracture set for selection/cleanup.
- Optional rigid-body handoff is available through
  `bfxFracture -rigidBodies true -density <value>`, creating active Maya rigid
  bodies for the generated piece transforms.
- `scripts/bfx_interactive.py` provides the first interactive layer: prepare
  selected meshes, fracture at explicit world-space points, open a small
  control window, and activate a viewport click-to-fracture context that
  raycasts prepared source meshes. Generated pieces can be auto-prepared so
  repeated clicks can fracture fragments again.
- The interactive layer can create/reuse a passive ground collider, create a
  downward gravity field, connect generated rigid bodies to gravity, tune
  gravity magnitude, friction/bounciness, and apply an outward/upward impulse
  from the impact.
  It can also configure playback range, current-time reset, and legacy
  rigid-solver step/tolerance settings for predictable simulation starts.
  For repeated fracture, it can retire the source fragment's old rigid body
  before replacing it, avoiding hidden source pieces that keep colliding.
- `scripts/bfx_interactive.py` includes a basic Maya shelf installer with UI,
  demo-scene, prepare-selected, preview, status, cleanup, and activate-tool buttons.
- The interactive UI now exposes preparation controls for
  grid/Voronoi/radial/slice patterns, cell counts, proxy subdivision, Voronoi
  sites, radial sectors, slice angle, and seed, plus runtime controls for
  radius, density, max pieces, ground, gravity magnitude, impulse, upward bias,
  friction, bounciness, playback range, current-time reset, solver step size,
  and collision tolerance.
- The Python interaction layer can assign stable display materials for
  generated fracture pieces, generated interior fracture faces, source meshes,
  and ground colliders. Generated piece transforms include exterior/interior
  proxy-face counts, hard-edge markers, material group metadata, and face-index
  metadata. When a source mesh has a non-default shading group, generated piece
  exterior face components inherit it while interior cut face components keep
  the fracture material.
  Multi-convex output pieces hide touching internal proxy faces and report them
  via `bfxHiddenInternalFaceCount`.
- Repeated fracture sessions can be tracked with lightweight
  compiled `bfxFractureSet#` dependency nodes. These connect prepared `bfxAsset#` nodes,
  generated piece transforms, `bfxFracture#` output groups, and optional
  `bfxImpactMarker#` radius markers through Maya message arrays. Preview groups
  and helper physics nodes such as session ground colliders and gravity fields
  are tracked the same way. Asset/piece/fracture/impact/helper/preview counts are stored on the set
  node. Python helpers can select tracked nodes, refresh counts after scene
  edits, print structured session validation summaries with native fracture-run
  metadata and impact marker radius/position metadata, and delete tracked
  generated session nodes while preserving or removing the set node. Asset and
  piece queries also recover source assets and generated pieces through native
  `bfxFracture#` source/piece group links when a set tracks a fracture group but
  lacks explicit links for every related node. Positive-radius impact markers
  are also linked back to their `bfxFracture#` groups so group-only session
  tracking can recover the clicked radius marker; selection and cleanup helpers use
  the same recovered nodes. Repeated-fracture ownership is now clearer in
  Python session helpers: generated pieces are reported both as all tracked
  pieces and as active visible versus retired hidden replacement-source pieces,
  and selection helpers can skip retired pieces for live-scene inspection while
  cleanup still removes all tracked output. The Python UI and shelf now expose
  active-piece selection directly for repeated-fracture inspection. Viewport
  click feedback now reports created piece count, native runtime/clip stats,
  active/retired session piece counts, and warning count instead of only a raw
  piece count.
- `scripts/bfx_smoke.py` provides a repeatable Maya headless smoke test for
  plugin loading, fracture, rigid bodies, physics scene setup, impact impulse,
  playback movement under gravity, generated-piece auto-prepare, local-radius
  fracture with preserved outside proxy compounds, fracture-set tracking, and
  session validation. It also covers `bfxPrepare`, `bfxFracture`, and native
  preview command undo/redo, plus the Python preview helper wrappers for
  pattern and proxy previews.
- `scripts/bfx_benchmark.py` provides a repeatable Maya headless timing check
  for repeated local-radius fracture calls, reporting average/max runtime,
  end-to-end command wall time, piece counts, clip tests, broad-phase skips,
  and optional source-patch visual mesh counts. When tests and the Maya plugin
  are enabled, CTest now runs the core tests, Maya smoke test, demo-scene check,
  proxy benchmark, source-patch visual benchmark, and a full interactive
  benchmark with rigid bodies, materials, physics helpers, and impulse together.
- `scripts/bfx_demo_scene.py` builds a ready-to-click Maya demo scene with a
  prepared cube, tracked fracture set, ground, gravity, pattern/proxy previews,
  shelf setup, playback defaults, and active click-fracture context. It can run
  headless as an example-scene verification check.
- New assets now store proxy caches and source snapshots in object space while
  keeping impact command/UI inputs in world space. Fracture and preview groups
  are transformed through the connected source's current inclusive matrix, so
  translated/rotated generated fragments can be fractured after they move
  without snapping replacement geometry back to the preparation pose. Assets
  without the new `bfxCoordinateSpace=object` marker retain prototype
  world-space behavior.
- Viewport impacts now capture the clicked polygon normal and rotate the cached
  pattern's reference +Z axis onto that surface normal before clipping. The UI
  exposes this as `Align Pattern To Clicked Surface`, native fracture groups
  record both world- and object-space impact normals, and direct command users
  can supply `-normalX/-normalY/-normalZ`. Core and Maya smoke regressions cover
  rotated split axes and rotated pattern-domain exterior preservation.
- Replacing a dynamic source now captures its current legacy-rigid-body linear
  and angular velocity, applies that motion to the generated bodies, and keeps
  the current playback frame for mid-simulation recursive fracture. Headless
  smoke coverage exercises translated/rotated recursive pieces, explicit
  velocity inheritance, and a falling fragment fractured at frame 10.
- Runtime `maxPieces` limiting is now conservative and volume preserving. If a
  fracture would exceed the cap, core returns the unfractured source proxies
  with a warning instead of silently dropping the unprocessed remainder.
- Contact-island detection now uses true convex polygon overlap on coplanar
  opposing faces instead of projected face AABBs, avoiding false structural
  connections, and uses an X-axis sweep broad phase before exact face tests.
- The viewport context now uses lazy recursive preparation by default. It
  raycasts both prepared sources and active unprepared pieces, creates a cache
  only for the fragment actually clicked, and tracks that asset in the fracture
  set. Explicit eager preparation remains available for batch/script use.
- Maya rigid bodies are now created in one native batch per fracture event,
  then assigned their individual volume-derived masses. Pieces cache their
  rigid-body node names for fast dynamics lookup and playback reset, avoiding
  repeated MEL creation/query calls for every shard.
- A Maya 2025 Release/NMake build now passes all six configured tests with
  assertions explicitly retained for `bfx_core_tests`. Current Release timing
  baselines are approximately 0.67 ms core / 20 ms wall for proxy output,
  0.70 ms / 39 ms for welded source-surface visuals, and 0.71 ms / 94 ms
  for the full rigid-body/material/physics-helper interaction path.

Post-target hardening backlog:

- Preparation now uses triangle/cell intersection plus enclosed-center tests to
  mask proxy-grid occupancy and records source mesh topology/bounds
  metadata plus a parsed lightweight source surface snapshot, but it still does
  not perform production VACD/hull fitting. Simple closed cut contours now
  produce a single welded visual solid; open, holed, or non-manifold contours
  still use the conservative proxy-cap fallback.
- Generated piece meshes currently represent hard-edged convex proxy geometry, not clipped
  original visual surfaces with normals or UVs. They can preserve one source
  exterior shading group for display, but do not yet preserve per-face source
  material IDs. Pieces now record approximate source-face ownership from the
  cached source mesh snapshot, including the original material index for each
  owned source face. Core can now extract both ownership patches and
  exact convex-clipped source-surface patches, and generated Maya pieces report
  source-patch vertex, normal, UV, face, material, clipped-state, area,
  per-patch source-face, and per-patch material-index metadata as a stepping
  stone toward real visual clipping/output.
  `bfxFracture -sourcePatches true` and the Python/UI helpers can now emit
  optional child debug meshes for those clipped source patches, making the
  current source-surface approximation visible in Maya with original source
  shading groups applied per patch face where possible and source vertex
  normals/current-set UVs preserved for newly prepared assets. Pieces and patch
  debug meshes now have bidirectional message links, Python query helpers, native
  fracture-group patch count/area totals, and fracture-session
  summary/selection visibility, without replacing the realtime proxy-shard
  output path. Native `bfxFracture -sourcePatchVisuals true` plus the Python/UI
  layer can enable source-patch visual mode, which keeps proxy transforms and
  rigid bodies but hides their direct proxy mesh shapes so the linked
  source-patch child meshes become the visible exterior shard surfaces. Native
  visual mode now derives cap loops from original source-surface intersections,
  omits sibling-convex seams, and welds closed caps and exterior patches into a
  single linked Maya mesh. It records boundary-edge/watertight metadata and
  falls back to proxy caps for incomplete or fully internal contours. Viewport
  hit-testing prefers those visible meshes for repeated click fracture.
  Exterior source polygons are clipped against each compound's actual convex
  proxy planes rather than proxy AABBs; face-plane caches and face/convex AABB
  rejection keep that optional visual path bounded. Pieces and patch meshes
  expose `bfxSourcePatchClipMode=convex` for scene inspection.
  Session summaries now validate source-patch visual pieces, warning if exterior
  patch meshes, interior visual meshes, proxy hidden state, visible mesh shapes,
  or visual-mode metadata are missing or inconsistent.
  Exterior/interior proxy-face metadata, hidden internal proxy faces, and
  display materials exist for readability only.
- The first interactive viewport click context exists, but it is still a Python
  context rather than a custom MPxContext. Armed-state, impact-result, and error
  feedback now appear in-view, but richer manipulators, repeated-fracture
  ownership policy, and a Qt-based production panel remain optional upgrades.
- Maya dynamics integration now covers active pieces, passive ground, gravity,
  friction, bounciness, initial impact impulse, playback range, and basic
  rigid-solver setup through the Python helper. Production scene management and
  more robust solver/playback presets still need design.
- `bfxPrepare`, `bfxFracture`, `bfxPreviewPattern`, and `bfxPreviewProxies`
  now support basic undo/redo. Preparation undo removes generated assets and
  restores selection; fracture undo removes generated pieces, rigid body helper
  nodes, and restores source visibility; preview undo removes generated preview
  groups. Session helper commands still need complete undo coverage.
- No polished Python/Qt UI exists yet.

## Paper Requirements

The paper's runtime fracture operation is geometric and pattern based, not
stress based. The important runtime steps are:

1. Align a convex fracture pattern to the impact location.
2. Intersect convex compound pieces against convex pattern cells.
3. Weld cells that are completely covered by generated convexes.
4. Reassemble convexes into new compounds by cell/color grouping.
5. Run island detection so disconnected support structures become separate
   rigid pieces.
6. For partial fracture, skip convexes fully outside the impact sphere and keep
   them connected to the outside compound.

The mesh preparation side is separate from runtime fracture:

1. Let the user place Voronoi nodes.
2. Compute a Voronoi decomposition of the mesh bounds.
3. Clip the visual mesh against cells.
4. Detect disconnected visual islands per cell.
5. Fit approximate convex hulls around each island.

The paper explicitly depends on this separation: preprocessing can use slower
and more robust geometry operations, while impact-time fracture should operate
on small convex proxies.

## Current Architecture

The supported repository is intentionally small and has no submodules:

- `core/`: Maya-independent fracture geometry, cached assets, pattern
  generation, clipping, connectivity, and serialization.
- `maya/`: the `BFXMaya` plugin, commands, dependency nodes, mesh output, and
  rigid-body handoff.
- `scripts/`: viewport interaction, Maya UI, demo construction, smoke tests,
  and performance benchmarks.
- `tests/`: deterministic core and Maya headless regression coverage.

The obsolete prototype backend/viewer, root Maya wrapper, MEL launcher,
OBJ-on-disk exchange path, hard-coded CGAL/vcpkg setup, and external CoACD
runtime dependency were removed on 2026-07-10. The remake keeps the paper's
convex/cell/compound/pattern vocabulary, but none of the old runtime
architecture or build dependencies.

## Remaining Engineering Risks

### Visual fidelity

- Closed manifold source cuts now produce welded visual shards with cap seams,
  UVs, and per-face materials. Holed loops, non-manifold input, and fully
  internal fragments still need broader regression assets and output policies.
- Combined welded visuals regenerate shading from smooth exterior edges and
  hard cap seams; exact cached source normals remain available on uncombined
  debug patches but need a safe face-vertex transfer path for welded meshes.
- Preparation still uses triangle-aware box occupancy rather than production
  convex decomposition and hull fitting.

### Interaction and dynamics

- The click context and compact Maya window are functional Python prototypes;
  a polished tool should provide clearer viewport state, error feedback,
  presets, and session lifecycle controls.
- Legacy Maya rigid bodies provide immediate playback, but large shard counts
  need solver-specific limits, sleeping/deactivation policy, and stress tests.
- Recursive fracture ownership is tracked, but long sessions need bounded cache
  growth and predictable cleanup/undo behavior.

### Packaging and compatibility

- Maya 2025 on Windows is the verified target. Additional Maya versions and
  platforms still need CI/build-matrix coverage.
- A distributable module package needs versioned binaries, install validation,
  example scenes, and user-facing workflow documentation.

## Recommended Technical Direction

### Core Design

Create a standalone C++ library, `bfx_core`, with no Maya dependency:

- `Mesh`: indexed polygon/triangle mesh, normals, UVs, material IDs.
- `ConvexProxy`: convex planes, vertices, volume, centroid, bounds, visual mesh
  ownership, ghost flag.
- `Compound`: list of convex proxy IDs plus transform and connectivity graph.
- `Pattern`: convex cell planes, vertices, color/group ID, local transform.
- `FractureRequest`: impact position, radius, pattern ID, random seed,
  strength, max pieces, fitting mode.
- `FractureResult`: new compounds, new visual meshes, exposed faces, timings,
  warnings.

Keep the core deterministic and unit-testable.

### Runtime Algorithm

For the realtime path, avoid general mesh booleans where possible:

1. Broad phase: bounds test between affected compound convexes and transformed
   pattern cells.
2. Narrow phase: clip convexes by the half-spaces of each convex cell.
3. Partial fracture: classify convexes outside the impact sphere and carry them
   into the exterior compound unchanged.
4. Welding: compare covered cell volume to pattern cell volume with robust
   tolerances and ghost-volume support.
5. Connectivity: build face-plane adjacency using quantized plane keys plus
   2D convex polygon overlap, then flood fill.
6. Output: emit separate pieces with stable IDs, local pivots, mass properties,
   and exposed-face flags.

CGAL can remain in the preprocessing/offline path, but the runtime clipping path
should be a lightweight in-house convex half-space clipper over small convex
polyhedra. This better matches the paper and is more realistic for Maya
interactivity.

### Preprocessing

Treat VACD as an authoring/cache step:

- Convert Maya mesh directly through `MFnMesh`, not OBJ export.
- Provide node placement tools in Maya.
- Use voro++ or another maintained Voronoi implementation to generate cells.
- Clip/prep visual submeshes in double precision.
- Fit AABB/14-DOP/26-DOP/volume-max hulls.
- Store result as a Maya asset node plus a binary/JSON sidecar cache.

CoACD can be supported as an optional importer for quick convex proxy generation,
but it should not be the main runtime path and should not be launched from MEL.

### Maya Plugin Architecture

Use three Maya-facing layers:

1. `bfxPrepare` command
   - Input: selected mesh, node list/options.
   - Output: `bfxAsset` dependency node with cached convex proxies and visual
     ownership data.
   - Basic undo/redo exists for generated assets and selection restoration.

2. `bfxFracture` command
   - Input: selected `bfxAsset`, connected source mesh/transform, or existing
     pieces, impact transform/radius, pattern, seed.
   - Output: separate Maya mesh transforms or a `bfxFractureSet` node.
   - Basic undo/redo exists for generated outputs and source visibility.

3. `bfxAsset` / `bfxFractureSet` nodes
   - Store serialized core data and display/debug outputs.
   - Avoid expensive fracture work in ordinary DG evaluation.

Optional later:

- `MPxDrawOverride` for node/pattern previews.
- Python or Qt UI for polished controls.
- Bullet/Maya rigid body handoff for playback.

### Build System

- Remove hard-coded local paths.
- Use cache variables: `MAYA_LOCATION`, `CMAKE_TOOLCHAIN_FILE`,
  `BFX_WITH_COACD`, `BFX_WITH_VIEWER`.
- Split targets:
  - `bfx_core`
  - `bfx_maya`
  - `bfx_viewer` or `bfx_tests` optional
- Keep viewer dependencies out of the Maya plugin target.
- Add a small test executable for core algorithms.

## Milestones

### Milestone 1: Stabilize The Project Skeleton

- Split core from Maya plugin target.
- Replace hard-coded build paths with CMake cache options.
- Add smoke tests for core data structures.
- Remove viewer/UI dependencies from plugin builds.

Status: mostly complete for the remake path.

### Milestone 2: Scene-Safe Maya Asset Flow

- Implement `bfxAsset` data storage.
- Convert selected Maya meshes through `MFnMesh`.
- Replace global `nodePlacer` with serialized node placement data.
- Add undoable `bfxPrepare` command.

Status: partially complete. `bfxAsset` storage and undoable `bfxPrepare` exist,
but real mesh conversion/VACD and production asset ownership are still pending.

### Milestone 3: Pattern Generation

- Restore dynamic Voronoi pattern generation.
- Add built-in pattern presets: uniform, radial/glass, slice, brick.
- Cache transformed pattern cells and volumes.

Status: partially complete. Grid, deterministic bounded Voronoi, radial, and
diagonal slice patterns are available. More artist-facing presets and
node-placement controls remain.

### Milestone 4: Fast Convex Runtime Fracture

- Implement half-space clipping for convex proxies.
- Implement affected-convex classification for partial fracture.
- Implement welding and connectivity graph island detection.
- Emit separate pieces with stable transforms and pivots.

Status: mostly complete for proxy geometry. Half-space clipping, partial
radius handling, broad phase, exterior preservation, and island splitting are
implemented. Welding/exposed-face metadata needs further refinement.

### Milestone 5: Visual Mesh Output

- Preserve normals, UVs, material IDs where feasible.
- Generate interior/exposed-face material assignments.
- Add debug views for proxies, pattern cells, islands, and timings.

Status: partially complete. Separate hard-edged proxy-piece meshes, pivots, metadata,
pattern/proxy previews, timing stats, exterior/interior proxy-face metadata,
basic display materials, and single-source exterior component material
inheritance exist. Real visual mesh clipping and per-source-face material
preservation remain.

### Milestone 6: Usability And Performance

- Replace MEL UI with a cleaner Maya command/UI layer.
- Add progress/cancel for preprocessing.
- Add timing instrumentation and cache invalidation.
- Set initial performance targets:
  - small/medium prepared assets fracture under 10 ms per event,
  - large first-hit events remain below 50 ms where practical,
  - no disk IO during runtime fracture.

Status: partially complete. Command-layer instrumentation, no-runtime-disk
fracture, a first Python click-to-fracture tool, generated-piece
auto-preparation, and repeated-fracture source rigid-body retirement are in
place. Progress/cancel and polished UI remain.

### Milestone 7: Documentation And Examples

- Document build requirements and tested Maya versions.
- Add example scenes/assets.
- Add a quickstart: prepare mesh, place nodes, trigger fracture, export pieces.
- Add regression tests for clipping, welding, and island detection.

Status: partially complete. Build and command quickstarts exist, along with
core tests and a Maya smoke script covering physics-node setup, rigid-body
playback movement, repeated fracture, local-radius fracture, proxy previews,
slice patterns, command undo/redo including native previews, and tracker
cleanup. Example scenes and broader regression coverage remain.

### Milestone 8: Interactive Fracture And Dynamics Handoff

- Add a Maya viewport context/tool that raycasts from mouse clicks and calls
  `bfxFracture` with the hit position and radius.
- Add controls for impact radius, fracture pattern, max pieces, density,
  initial impulse, hide-source behavior, and preview/debug display.
- Support repeated fracture on generated pieces or a proper `bfxFractureSet`
  scene model.
- Expand rigid-body handoff with ground/collider setup, optional impulse from
  impact direction, and reliable playback defaults.

Status: in progress. `bfxFracture -rigidBodies true` creates active Maya rigid
bodies for generated pieces, and `scripts/bfx_interactive.py` can activate a
viewport click context that raycasts visible prepared source meshes and
fractures at the hit point. Generated pieces can be auto-prepared for repeated
fracture, and source-piece rigid bodies are retired before replacement to avoid
hidden colliders. The helper now creates passive ground, gravity,
friction/bounciness, tunable gravity magnitude, and impact impulse/upward bias
for playback. It also configures playback frame range and legacy rigid-solver
start/tolerance settings, plus a basic shelf installer and compiled `bfxFractureSet#`
scene tracker with select/cleanup helpers. Cleanup explicitly removes tracked
rigid bodies and can optionally remove tracked helper physics nodes such as
ground and gravity. The shelf clear action now removes tracked helper physics,
and the UI exposes session select/clear controls alongside pattern/proxy
preparation and runtime physics controls. A compiled or otherwise
production-hardened fracture-set model, stronger runtime validation, and
production UI polish are next.
