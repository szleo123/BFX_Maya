# BFX remake status

## Current architecture (0.6.2)

The remake has converged on a smaller production path rather than retaining the original BFX architecture.

1. `bfxPrepare` snapshots the selected closed mesh and builds triangle-aware occupancy plus a selected fracture pattern.
2. The viewport context ray-casts the persistent visible mesh and supplies an impact point, radius, and optional surface normal.
3. `bfxFracture` creates a surface-oriented ellipsoidal impact envelope, clips localized pattern cells inside it, and uses Manifold Boolean operations to create shards and the remainder.
4. Every visible result is a persistent watertight mesh. Preparation and collision representations never become render geometry.
5. Every Boolean output is decomposed into connected islands; Python assigns one dynamic Maya Bullet hull to each detached shard or filtered remainder island.
6. Valid result solids retain source snapshots and can be prepared lazily for another click.

Removed in 0.5:

- CoACD dependency, installer, cache injection, tests, and UI;
- legacy convex-proxy render fallback;
- bounds-only/debug workflow preset;
- Maya legacy ODE rigid-body and gravity-field paths;
- legacy command-window UI.

## Physics stabilization completed

- The unbroken remainder is dynamic again, so it falls rather than floating.
- Collision filtering prevents its coarse hull from contacting carved shards that overlap its filled cavity; detached shards still collide with one another and the environment.
- Collision margins are small and scale-aware.
- Bullet collision helper shapes are hidden.
- Bullet split impulse and increased solver iterations are configured.
- The ground is a thick passive box rather than an infinitely thin render plane.
- Viewport selection is cleared after an impact, preventing Maya's green selection overlay from obscuring materials.
- Generated render meshes and descendants have selection, vertex-color,
  override, and visible Bullet debug state normalized after every fracture.
- Every generated render mesh is assigned a valid exterior shading group even
  when interior highlighting is disabled, eliminating unshaded green output.
- Connected-component decomposition guarantees one visible shell and one
  collider per physical piece, eliminating hulls that support disconnected
  geometry across empty space.
- The old rectangular pattern domain no longer defines the wound boundary;
  radial and Voronoi patterns subdivide a rounded, irregular impact volume.
- Radial boundaries are seed-jittered and Voronoi sites are impact-biased so
  the interior split no longer reads as perfectly uniform procedural wedges.

## Verified

The Release build and all ten configured tests pass on Maya 2025. The Bullet
smoke test explicitly checks body roles, hidden helpers, solver settings,
remainder stability, ground construction, and gravitational motion. Homer was
also fractured recursively through four generations with zero multi-shell or
unshaded outputs.

## Remaining product work

- Add optional authored support/bond regions so portions of a remainder can become dynamic without using one overlapping concave hull.
- Improve continuous-collision handling for unusually small, fast shards if real scenes still tunnel.
- Profile source snapshot and Boolean preparation on very dense meshes and add cancellable background preparation where Maya API constraints permit.
- Add an explicit mesh validation/repair report before preparation.

Additional Maya versions and cross-platform packaging remain intentionally out of scope.
