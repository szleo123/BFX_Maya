# BFX Maya

BFX Maya is an interactive brittle-fracture plugin for Maya 2025. Select a closed polygon mesh, prepare it, then click the visible surface to fracture only the impacted region. Generated shards use Maya Bullet for playback and can be clicked again.

Version 0.6.6 deliberately has one supported production pipeline:

- realtime triangle-aware mesh occupancy for fast preparation;
- radial, Voronoi, grid, or slice impact patterns;
- Manifold Boolean operations for persistent watertight visible shards;
- Maya Bullet for dynamics;
- a dockable PySide6 artist panel that opens when the plugin loads.
- a surface-oriented ellipsoidal damage envelope with tunable depth, spread,
  and deterministic boundary irregularity.

CoACD, proxy-rendered fracture, bounds-only debug preparation, and Maya's legacy ODE rigid bodies have been removed. Collision/preparation data never replaces the render mesh.

## Quick start

1. Load `BFXMaya.mll` in Maya's Plug-in Manager.
2. The **BFX Interactive Fracture** panel opens automatically. It is also available from **BFX > Open Interactive Fracture**.
3. Create or import a closed, manifold polygon mesh.
4. Select its transform and click **Prepare Selection + Arm**.
5. Move over the mesh to position the live wireframe impact cursor, then click.
6. Press Play to simulate the detached shards.
7. Click a remaining solid or detached shard again for recursive fracture.

The visible mesh must represent a closed solid. BFX now reports a clear error for open/non-manifold inputs instead of substituting coarse collision geometry.

The impact cursor is transient Viewport 2.0 feedback: it creates no scene node,
material, selection, or undo entry. Its ring follows the hit surface and shows
the current nominal entry footprint (`Impact radius × Surface spread`). Fracture
controls update the armed tool immediately, so changing radius no longer
requires rearming or preparing the mesh again.

**Prepare Selection + Arm** also enables **Shading > Use Default Material** in
the active model viewport. This prevents missing or unsupported source shading
assignments from turning generated fracture meshes green, without modifying
the object's materials.

## Physics model

Each fracture produces two body classes:

- **Impact shards** are dynamic convex-hull Bullet bodies.
- **Unbroken remainder** is a dynamic Bullet body driven by an invisible,
  native spatial-hull Auto-Compound collision mesh.

Boolean results are decomposed into connected volume islands before Maya mesh
or rigid-body creation. Every visible piece therefore has one connected shell,
one local pivot, and one physical body; a collider never spans empty space
between disconnected fragments.

The remainder can be strongly concave after subtracting several impact regions.
A single convex hull fills those cavities and either starts overlapped with the
detached shards or lets those shards pass through when contact is filtered.
BFX instead partitions the exact remainder surface into small spatial regions
and builds a bounded convex support shell for each occupied region. Maya Bullet
treats these native shells as one Auto-Compound body. This preserves concavity
at collision-grid scale without running Maya `polyReduce` over the dense render
mesh. The visible watertight mesh remains unchanged, and collision LOD is only
generated when rigid bodies are requested.

BFX also configures Bullet split impulse, increased solver iterations, small scale-aware collision margins, and a thick static ground box. Collision helper shapes are hidden.

The **Initial shard separation** and **Impact impulse** controls should normally remain near zero. Increase them only for an authored explosive result.

BFX does not create, assign, or override Maya materials. Generated geometry is
left to the scene's normal shading workflow.

## Pattern controls

- **Radial** produces deterministically jittered sectors around the clicked point and is the default interactive pattern.
- **Voronoi** uses impact-biased seeded sites, producing smaller central fragments and larger boundary fragments.
- **Grid** produces axis-aligned cells.
- **Slice** produces directional slab-like cuts.

Use **Preview Pattern** before fracture to inspect the pattern independently of the source mesh. Pattern cells are clipped against the exact source solid, so their full guide shapes will not necessarily remain recognizable on a curved or thin surface.

The pattern now subdivides a rounded impact envelope instead of defining its
outer boundary. **Fracture depth / radius** controls penetration,
**Surface spread** controls the entry footprint, and **Boundary irregularity**
breaks up the otherwise perfect ellipsoid using the preparation seed.

## Build and test

Configure with Maya's SDK and a supported MSVC toolchain:

```powershell
cmake -S . -B build -G "NMake Makefiles" `
  -DCMAKE_BUILD_TYPE=Release `
  -DBFX_BUILD_TESTS=ON `
  -DMAYA_LOCATION=E:/Maya2025/Maya2025
cmake --build build
ctest --test-dir build --output-on-failure
```

The Maya tests cover solid Boolean fracture, one-shell island output, recursive
workflow, repeated-impact Bullet body retirement, compound remainder contacts,
early-frame solver stability, ground creation, UI schema, demo creation, and
performance paths.

## Install

```powershell
cmake --install build --prefix "C:/Users/<user>/Documents/maya/modules/BFXPlugin"
```

Place `BFXPlugin.mod` in `Documents/maya/modules` if the install prefix is elsewhere. The module file exposes the plugin and Python scripts to Maya.

## Repository layout

- `core/`: preparation cache, patterns, source snapshots, and Manifold solid fracture.
- `maya/`: Maya commands, nodes, click context, and module install rules.
- `scripts/bfx_interactive.py`: session, click, recursive fracture, and Bullet integration.
- `scripts/bfx_ui.py`: dockable PySide6 panel.
- `scripts/*_smoke.py`: headless Maya regressions.
- `tests/`: native core tests.

## Current constraints

- Maya 2025 on Windows is the maintained target.
- Inputs must be closed manifold polygon solids.
- Bullet collision uses convex hulls for detached shards and a reduced
  Auto-Compound mesh for the concave remainder. Exact watertight render meshes
  remain independent.
