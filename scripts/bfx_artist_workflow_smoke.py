"""Regression test for the default artist-facing cylinder fracture workflow."""

from __future__ import annotations

import argparse
import os
import sys

import maya.standalone


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument("--plugin", required=True)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    script_dir = os.path.dirname(os.path.abspath(__file__))
    if script_dir not in sys.path:
        sys.path.insert(0, script_dir)
    maya.standalone.initialize(name="python")

    import maya.cmds as cmds
    import bfx_interactive

    bfx_interactive.load_plugin(os.path.abspath(args.plugin))
    cmds.file(new=True, force=True)
    source = cmds.polyCylinder(
        radius=1.0,
        height=2.0,
        subdivisionsX=20,
        name="bfxArtistCylinder",
    )[0]
    cmds.move(0.0, 5.0, 0.0, source)
    cmds.select(source, replace=True)

    options = bfx_interactive.ClickFractureOptions()
    asset = bfx_interactive.prepare_selected(
        pattern=options.prepare_pattern,
        cells_x=options.prepare_cells_x,
        cells_y=options.prepare_cells_y,
        cells_z=options.prepare_cells_z,
        proxy_x=options.prepare_proxy_x,
        proxy_y=options.prepare_proxy_y,
        proxy_z=options.prepare_proxy_z,
        sites=options.prepare_sites,
        sectors=options.prepare_sectors,
        seed=options.prepare_seed,
        mesh_occupancy=options.prepare_mesh_occupancy,
    )
    result = bfx_interactive.fracture_asset_at_point(
        asset,
        (1.0, 5.0, 0.0),
        impact_normal=(1.0, 0.0, 0.0),
        radius=options.radius,
        rigid_bodies=options.rigid_bodies,
        explode=options.explode,
        max_pieces=options.max_pieces,
        create_ground=options.create_ground,
        gravity=options.gravity,
        solver_step_size=options.solver_step_size,
        collision_tolerance=options.collision_tolerance,
        impulse_strength=options.impulse_strength,
        upward_bias=options.upward_bias,
        bounciness=options.bounciness,
        friction=options.friction,
        source_patch_visuals=options.source_patch_visuals,
        show_impact_marker=False,
        select_result=False,
    )
    pieces = result[1:]
    if len(pieces) < 2:
        raise RuntimeError("Default workflow did not fracture the cylinder into multiple pieces.")
    for piece in pieces:
        if cmds.getAttr(piece + ".bfxVisibleMeshWatertight") != 1:
            raise RuntimeError("Default workflow exposed a non-watertight shard: %s." % piece)
        if cmds.getAttr(piece + ".bfxProxyBoundaryEdgeCount") != 0:
            raise RuntimeError("Closed proxy fallback contains boundary edges: %s." % piece)
        patch = cmds.getAttr(piece + ".bfxSourcePatchDebugMesh") or ""
        if patch and cmds.objExists(patch) and not cmds.getAttr(patch + ".bfxVisualWatertight"):
            if cmds.getAttr(patch + ".visibility"):
                raise RuntimeError("An open source patch was displayed on %s." % piece)
    if sum(float(cmds.getAttr(piece + ".bfxSourcePatchArea") or 0.0) for piece in pieces) <= 0.0:
        raise RuntimeError("Cylinder fracture did not preserve any source-surface area.")

    initial = {
        piece: tuple(cmds.xform(piece, query=True, worldSpace=True, translation=True))
        for piece in pieces
    }
    cmds.currentTime(12, edit=True)
    final = {
        piece: tuple(cmds.xform(piece, query=True, worldSpace=True, translation=True))
        for piece in pieces
    }
    max_horizontal_motion = max(
        (
            (final[piece][0] - initial[piece][0]) ** 2
            + (final[piece][2] - initial[piece][2]) ** 2
        ) ** 0.5
        for piece in pieces
    )
    minimum_drop = min(final[piece][1] - initial[piece][1] for piece in pieces)
    if max_horizontal_motion >= 2.0:
        raise RuntimeError("Zero-impulse defaults launched pieces sideways: %.3f." % max_horizontal_motion)
    if minimum_drop >= -0.1:
        raise RuntimeError("Default gravity did not make the fractured pieces fall.")

    cmds.file(new=True, force=True)
    sphere = cmds.polySphere(radius=1.0, subdivisionsX=20, subdivisionsY=20, name="bfxShapeSphere")[0]
    cmds.scale(5.0, 5.0, 5.0, sphere)
    cmds.move(0.0, 7.0, 0.0, sphere)
    cmds.select(sphere, replace=True)
    sphere_asset = bfx_interactive.prepare_selected(
        pattern="radial",
        proxy_x=3,
        proxy_y=3,
        proxy_z=3,
        sites=12,
        sectors=12,
        mesh_occupancy=True,
    )
    sphere_result = bfx_interactive.fracture_asset_at_point(
        sphere_asset,
        (5.0, 7.0, 0.0),
        radius=0.65,
        rigid_bodies=False,
        source_patch_visuals=True,
        show_impact_marker=False,
        select_result=False,
    )
    sphere_pieces = sphere_result[1:]
    if cmds.getAttr(sphere_result[0] + ".bfxGeometryBackend") == "manifoldBoolean":
        if not all(
            cmds.getAttr(piece + ".bfxInteriorVisualMode") == "manifoldBoolean"
            and cmds.getAttr(piece + ".bfxPersistentVisualSolid")
            for piece in sphere_pieces
        ):
            raise RuntimeError("Radial sphere lost persistent Manifold render geometry.")
    else:
        source_shaped = [
            piece for piece in sphere_pieces
            if cmds.getAttr(piece + ".bfxInteriorVisualMode") == "combinedSourceCaps"
        ]
        if len(source_shaped) < 4:
            raise RuntimeError("Radial sphere fracture fell back to boxy proxy visuals.")
    if any(
        cmds.getAttr(piece + ".bfxRepairedOpenProxyCount")
        and cmds.getAttr(piece + ".bfxPatternGroupId") != 0
        for piece in sphere_pieces
    ):
        raise RuntimeError("Radial sphere exposed repaired geometry outside the stable remainder.")
    sphere_bounds = cmds.exactWorldBoundingBox(sphere_pieces)
    sphere_extents = [sphere_bounds[index + 3] - sphere_bounds[index] for index in range(3)]
    if min(sphere_extents) < 9.5:
        raise RuntimeError("Unfrozen source scale collapsed after fracture: %s." % sphere_extents)
    if not cmds.getAttr(sphere_result[0] + ".bfxOutputTransformBaked"):
        raise RuntimeError("Expected scaled source transform to be baked before Maya dynamics.")
    if any(
        max(abs(value - 1.0) for value in cmds.getAttr(piece + ".scale")[0]) > 1.0e-6
        for piece in sphere_pieces
    ):
        raise RuntimeError("Scaled source left non-unit shard transforms for Maya dynamics.")
    piece_color = cmds.getAttr("bfxPieceMaterial.color")[0]
    if piece_color[1] > 0.6 or piece_color[1] - piece_color[0] > 0.1:
        raise RuntimeError("Default BFX shard material unexpectedly uses green debug shading.")

    # Turning off interior highlighting must still bind every generated mesh
    # to a usable surface shader; API-created unshaded meshes appear green in
    # Viewport 2.0.
    cmds.file(new=True, force=True)
    plain = cmds.polyCube(width=3.0, height=3.0, depth=3.0, name="bfxPlainMaterialCube")[0]
    cmds.select(plain, replace=True)
    plain_asset = bfx_interactive.prepare_selected(
        pattern="radial", sectors=8, mesh_occupancy=True)
    plain_result = bfx_interactive.fracture_asset_at_point(
        plain_asset,
        (1.5, 0.0, 0.0),
        impact_normal=(1.0, 0.0, 0.0),
        radius=0.7,
        rigid_bodies=False,
        create_ground=False,
        gravity=False,
        setup_playback=False,
        source_patch_visuals=True,
        show_impact_marker=False,
        display_materials=False,
        select_result=False,
    )
    for piece in plain_result[1:]:
        if int(cmds.polyEvaluate(piece, shell=True)) != 1:
            raise RuntimeError("Artist output contains disconnected islands: %s." % piece)
        for shape in cmds.listRelatives(piece, shapes=True, fullPath=True, type="mesh") or []:
            groups = cmds.listConnections(
                shape, source=False, destination=True, type="shadingEngine") or []
            valid = [
                group for group in groups
                if cmds.listConnections(
                    group + ".surfaceShader", source=True, destination=False)
            ]
            if not valid:
                raise RuntimeError("Interior highlighting off left an unshaded mesh: %s." % shape)
            if "bfxInteriorMaterialSG" in groups:
                raise RuntimeError("Interior highlighting off still assigned the interior shader.")

    print(
        "BFX_ARTIST_WORKFLOW_OK pieces=%d horizontal=%.3f drop=%.3f"
        % (len(pieces), max_horizontal_motion, minimum_drop)
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
