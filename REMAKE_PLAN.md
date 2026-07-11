# BFXPlugin Remake Plan

## Target

Rebuild BFXPlugin as a modern Maya plugin for interactive brittle fracture.
The interaction and localized-pattern ideas remain informed by Muller,
Chentanez, and Kim 2013, but the production geometry architecture no longer
uses convex collision compounds as render geometry. Visual meshes are durable
manifold solids; convex decomposition is collision-only.

This should be treated as a remake, not a patch pass over the old code.

Architecture-reset status: BFX 0.4.0 entered integration on 2026-07-12. Maya 2025 now has
an interactive click-fracture tool with localized, surface-aligned patterns,
recursive fracture, welded source-surface shards, triangle-aware arbitrary-mesh
proxies, rigid-body/gravity/ground handoff, tunable outcome controls, session
cleanup, module packaging, and repeatable Debug/Release headless verification.
The requested hardening pass also added an optional true CoACD preparation
backend, a dockable persistent PySide6 workflow panel, a compiled viewport
`MPxContext`, and explicit complex-cap diagnostics/fallback. Additional Maya
versions and cross-platform packaging are intentionally outside the settled
scope. Items below the completed implementation summary are future refinement,
not blockers for the requested interactive workflow.

The 0.3.2 fidelity pass closes the complete clipped-source boundary instead of
assembling incomplete per-plane caps, removes visible AABB shard repair,
rejects microscopic closed visual patches, scopes the runtime pattern to the
impact radius while retaining an untouched remainder compound, and replaces
green debug shading/selection with neutral artist-facing display behavior.
The 0.3.3 transform pass bakes unfrozen source scale into shard meshes before
legacy Maya rigid bodies are created, resets the fracture container to identity,
and retains the baked determinant in physical mass. Large scaled CoACD sources
therefore keep their world-space size during fracture and playback.
The 0.3.4 visibility pass prevents the Python UI from re-enabling a watertight
but coverage-rejected microscopic source patch, and de-duplicates Maya 2025's
two viewport press callbacks before they can queue two fracture transactions.
The 0.3.5 compound pass keeps all untouched CoACD regions in one remainder and
all intersections from one Voronoi cell in one shard. Remainders always display
the complete proxy with exterior shading, preventing torus holes and cylinder
cuts from being bridged by orange source-cap fans.
The 0.3.6 recursive-safety pass propagates the selected proxy backend into lazy
and eager preparation, uses only validated visible shard surfaces for another
generation, and explicitly rejects proxy-only recursion. This removes the
second-click voxel conversion while documenting that recursive fracture is not
yet available for collision-only remainder compounds. Concave remainder repair
is tetrahedralized per CoACD hull rather than around one global center.

The 0.4.0 solid-kernel pass replaces that proxy-only recursive limitation for
valid closed inputs. Manifold 3.4.1 is pinned as the robust Boolean backend;
the core now owns a backend-neutral `VisualSolid`, explicit validation and
serialization, localized solid fracture, volume-conservation diagnostics, and
source/cut-face provenance. Maya creates the Boolean result itself as the only
visible mesh. Each generated piece can be prepared and fractured again without
voxelization or CoACD changing its appearance. Legacy convex reconstruction is
retained only as a warned fallback for invalid/open inputs until the OpenVDB
repair path is implemented.

The same pass introduces an artist-facing Maya Bullet backend and makes it the
UI default. Active fragments use Bullet convex-hull colliders, ground is a
passive Bullet plane, and solver gravity is used instead of connecting legacy
Maya fields. The legacy rigid-body path remains behind an explicit UI choice
while compound CoACD collision for large concave remainders remains future
work.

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
- The scoped Maya 2025/Windows workflow is complete. Future work should focus
  only on fresh regressions or explicitly requested enhancements; do not reopen
  extra Maya versions or cross-platform packaging without a new request.

## Current Remake Progress

Updated: 2026-07-10.

The remake now has a working C++ core and a verified Maya 2025 plugin path. It
is a usable interactive implementation, not the old OBJ/export-driven prototype.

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
- Optional CoACD 1.0.11 preparation now extracts selected triangle meshes
  directly with Maya API 2.0, performs true approximate convex decomposition,
  serializes the resulting hulls in memory, and injects them into
  `bfxPrepare -proxyCacheData`. Prepared assets record `bfxProxyBackend`; the
  realtime solver consumes only cached convexes. A user-confirmed UI installer
  keeps CoACD/NumPy in a BFX user vendor folder instead of linking the plugin
  binary to CoACD/OpenVDB.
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
- The previous prototype window is replaced by a dockable PySide6 panel with
  Prepare, Fracture, Physics, and Session tabs, four presets, QSettings-backed
  persistence, live validation, previews, cleanup, busy/progress feedback, and
  CoACD availability/installation controls.
- Viewport presses are owned by a compiled `MPxContext` command and dispatched
  to the existing Python raycast/session logic inside one undo chunk. Headless
  Maya falls back cleanly to the dragger context, since native GUI contexts
  cannot be instantiated in standalone mode.
- The Python interaction layer can assign stable display materials for
  generated fracture pieces, generated interior fracture faces, source meshes,
  and ground colliders. Generated piece transforms include exterior/interior
  proxy-face counts, hard-edge markers, material group metadata, and face-index
  metadata. When a source mesh has a non-default shading group, generated piece
  exterior face components inherit it while interior cut face components keep
  the fracture material.
  Multi-convex output pieces retain touching internal faces as closed shells
  and report them via `bfxInternalContactFaceCount`, prioritizing watertight
  topology over removal of coincident internal surfaces.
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
- Maya 2025 Debug and Release/NMake builds now configure nine tests: core,
  Maya command smoke, PySide6 UI schema, optional real CoACD decomposition,
  demo scene, and three performance paths. CoACD skips cleanly if its optional
  dependency is absent and passes end-to-end when installed. C++ assertions
  remain enabled for `bfx_core_tests`.
  The artist-workflow regression fractures a cylinder with the shipped
  defaults, verifies the visible representation has no boundary edges, and
  checks that zero-impulse playback falls without excessive sideways launch.
  The CoACD regression now also fractures its prepared hulls, creates rigid
  bodies after the native command, and verifies every displayed shard is closed.
  Current Release timing
  baselines are approximately 0.67 ms core / 20 ms wall for proxy output,
  0.70 ms / 39 ms for welded source-surface visuals, and 0.71 ms / 94 ms
  for the full rigid-body/material/physics-helper interaction path.

Post-target hardening backlog:

- Preparation offers either triangle-aware realtime occupancy proxies or true
  optional CoACD convex decomposition. Simple and disconnected closed cut
  contours produce welded visual solids. Open chains, nested/holed loops, and
  non-manifold contour vertices are recorded as separate diagnostics and use a
  conservative closed-solid proxy fallback. Open patch or cap sheets are never
  displayed as finished shards; direct triangulation of holes remains a future
  visual-quality enhancement, not a simulation blocker.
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
- The compiled viewport context and dockable Qt panel are complete for the
  scoped workflow. Richer manipulators remain an optional enhancement.
- Maya dynamics integration now covers active pieces, passive ground, gravity,
  friction, bounciness, initial impact impulse, playback range, and basic
  rigid-solver setup through the Python helper. Production scene management and
  more robust solver/playback presets still need design.
- `bfxPrepare`, `bfxFracture`, `bfxPreviewPattern`, and `bfxPreviewProxies`
  now support basic undo/redo. Preparation undo removes generated assets and
  restores selection; fracture undo removes generated pieces, rigid body helper
  nodes, and restores source visibility; preview undo removes generated preview
  groups. Session helper commands still need complete undo coverage.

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
OBJ-on-disk exchange path, hard-coded CGAL/vcpkg setup, and mandatory linked
CoACD runtime dependency were removed on 2026-07-10. CoACD later returned as an
optional user-installed authoring library, never as a realtime dependency. The remake keeps the paper's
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
- CoACD now supplies real convex decomposition when selected. Its native
  routine cannot be cancelled safely in-process, so the docked panel provides
  phase feedback and bounded quality controls rather than a misleading cancel
  action during the native solve.

### Interaction and dynamics

- The compiled click context and dockable panel provide viewport state, error
  feedback, presets, persistent controls, and session lifecycle actions.
- Legacy Maya rigid bodies provide immediate playback, but large shard counts
  need solver-specific limits, sleeping/deactivation policy, and stress tests.
- Recursive fracture ownership is tracked, but long sessions need bounded cache
  growth and predictable cleanup/undo behavior.

### Packaging and compatibility (excluded from current scope)

- Maya 2025 on Windows is the verified and installed target. Additional Maya
  versions and platforms were explicitly excluded from this pass.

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

CoACD is supported as an optional direct Python/native authoring backend for
convex proxy generation. It is not part of the impact-time path and is not
launched from MEL.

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
- Rich viewport manipulators beyond the compiled click context.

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

Status: complete for scoped Maya 2025 workflow. `bfxAsset`, undoable
preparation, direct `MFnMesh` capture, triangle-aware occupancy, and optional
CoACD hull caches are implemented.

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

Status: complete for the scoped visual workflow. Source polygons are clipped
against real output convexes, closed caps weld into visual shards, UV/material
components are preserved where available, proxy physics remains hidden behind
the visual mesh, and unsafe complex contours fall back with diagnostics.

### Milestone 6: Usability And Performance

- Replace MEL UI with a cleaner Maya command/UI layer.
- Add phase progress and bounded controls for preprocessing.
- Add timing instrumentation and cache invalidation.
- Set initial performance targets:
  - small/medium prepared assets fracture under 10 ms per event,
  - large first-hit events remain below 50 ms where practical,
  - no disk IO during runtime fracture.

Status: complete for the scoped workflow. Command instrumentation,
no-runtime-disk fracture, compiled click input, lazy recursive preparation,
rigid-body retirement, a dockable persistent UI, progress feedback, presets,
and performance regression tests are in place. CoACD's in-process native call
is intentionally not presented as cancellable.

### Milestone 7: Documentation And Examples

- Document build requirements and tested Maya versions.
- Add example scenes/assets.
- Add a quickstart: prepare mesh, place nodes, trigger fracture, export pieces.
- Add regression tests for clipping, welding, and island detection.

Status: complete for the scoped workflow. Build, install, Qt quickstart, CoACD
setup, command examples, a generated demo scene, core regressions, Maya smoke,
UI schema, optional real decomposition, and performance tests are documented.

### Milestone 8: Interactive Fracture And Dynamics Handoff

- Add a Maya viewport context/tool that raycasts from mouse clicks and calls
  `bfxFracture` with the hit position and radius.
- Add controls for impact radius, fracture pattern, max pieces, density,
  initial impulse, hide-source behavior, and preview/debug display.
- Support repeated fracture on generated pieces or a proper `bfxFractureSet`
  scene model.
- Expand rigid-body handoff with ground/collider setup, optional impulse from
  impact direction, and reliable playback defaults.

Status: complete for the scoped Maya 2025 workflow. The compiled viewport tool
raycasts visible sources and fragments; localized fracture creates active rigid
bodies with ground, gravity, impulse, material, and playback settings; repeated
fracture retires and replaces dynamic sources while preserving velocity; and
the compiled `bfxFractureSet` plus dockable UI provide live validation,
selection, cleanup, preparation backends, fracture parameters, and physics
controls. Further manipulators or other physics solvers are optional future
enhancements.
