# BFX Maya

BFX Maya is an interactive brittle-fracture plugin for Maya 2025. Select a closed polygon mesh, prepare it, then click the visible surface to fracture only the impacted region. Generated shards use Maya Bullet for playback and can be clicked again.

Version 0.6 deliberately has one supported production pipeline:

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
5. Click the object in the viewport.
6. Press Play to simulate the detached shards.
7. Click a remaining solid or detached shard again for recursive fracture.

The visible mesh must represent a closed solid. BFX now reports a clear error for open/non-manifold inputs instead of substituting coarse collision geometry.

## Physics model

Each fracture produces two body classes:

- **Impact shards** are dynamic convex-hull Bullet bodies.
- **Unbroken remainder** is a passive Bullet body.

The passive remainder is intentional. It can be strongly concave after subtracting the impact region; approximating it with one dynamic convex hull fills its cavity, overlaps the new shards, and causes an explosive first simulation step. Detached shards remain dynamic and interact with the ground and one another.

BFX also configures Bullet split impulse, increased solver iterations, small scale-aware collision margins, and a thick static ground box. Collision helper shapes are hidden.

The **Initial shard separation** and **Impact impulse** controls should normally remain near zero. Increase them only for an authored explosive result.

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

The Maya tests cover solid Boolean fracture, recursive workflow, Bullet body roles, solver stability, ground creation, UI schema, demo creation, and performance paths.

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
- The unbroken remainder is passive in version 0.6; localized support/bond breaking is future work.
- Bullet collision uses convex hulls for detached shards. The exact watertight render meshes remain independent.
