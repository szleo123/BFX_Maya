# BFX remake status

## Current architecture (0.6.6)

The remake has converged on a smaller production path rather than retaining the original BFX architecture.

1. `bfxPrepare` snapshots the selected closed mesh and builds triangle-aware occupancy plus a selected fracture pattern.
2. The viewport context ray-casts the persistent visible mesh, draws a transient
   surface-aligned VP2 impact footprint, and supplies the impact point, live
   radius, and optional surface normal.
3. `bfxFracture` creates a surface-oriented ellipsoidal impact envelope, clips localized pattern cells inside it, and uses Manifold Boolean operations to create shards and the remainder.
4. Every visible result is a persistent watertight mesh. Preparation and collision representations never become render geometry.
5. Every Boolean output is decomposed into connected islands. Python assigns a
   dynamic convex Bullet hull to each detached shard and a native spatial-hull
   Auto-Compound collider to the concave remainder.
6. Valid result solids retain source snapshots and can be prepared lazily for another click.

Removed in 0.5:

- CoACD dependency, installer, cache injection, tests, and UI;
- legacy convex-proxy render fallback;
- bounds-only/debug workflow preset;
- Maya legacy ODE rigid-body and gravity-field paths;
- legacy command-window UI.

## Physics stabilization completed

- The unbroken remainder is dynamic again, so it falls rather than floating.
- The old filled-cavity convex remainder hull and shard/remainder collision
  filtering have been removed. A fast reduced Auto-Compound remainder collider
  preserves crater openings and restores direct contacts.
- Replaced recursive bodies and collision-proxy parents are explicitly retired;
  stale string attributes can no longer alias newly reused Bullet node names.
- Collision margins are small and scale-aware.
- Bullet collision helper shapes are hidden.
- Bullet split impulse and increased solver iterations are configured.
- The ground is a thick passive box rather than an infinitely thin render plane.
- Viewport selection is cleared after an impact.
- Persistent polygon impact markers have been replaced with a node-free live
  wireframe cursor. UI edits mutate the armed context immediately, keeping the
  displayed footprint and next fracture radius synchronized.
- Generated render meshes and descendants have selection, vertex-color,
  override, and visible Bullet debug state normalized after every fracture.
- BFX material creation, assignment, UI controls, and output material metadata
  have been removed; material ownership is left to Maya and the artist.
- Prepare + Arm enables the active viewport's Use Default Material display
  mode, avoiding green unassigned-shader output without editing scene shading.
- Connected-component decomposition guarantees one visible shell and one
  collider per physical piece, eliminating hulls that support disconnected
  geometry across empty space.
- Dense remainder collision no longer invokes Maya `polyReduce`. Native
  spatial support hulls bound collider complexity independently of render
  tessellation and are generated only for Bullet fractures.
- The old rectangular pattern domain no longer defines the wound boundary;
  radial and Voronoi patterns subdivide a rounded, irregular impact volume.
- Radial boundaries are seed-jittered and Voronoi sites are impact-biased so
  the interior split no longer reads as perfectly uniform procedural wedges.

## Verified

The Bullet smoke test explicitly checks body roles, hidden helpers, solver
settings, repeated recursive body retirement, initial contact stability,
ground construction, and gravitational motion.

## Remaining product work

- Improve continuous-collision handling for unusually small, fast shards if real scenes still tunnel.
- Add cancellable background preparation where Maya API constraints permit.
- Add an explicit mesh validation/repair report before preparation.

Additional Maya versions and cross-platform packaging remain intentionally out of scope.
