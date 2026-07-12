"""Verify rounded, surface-oriented impact geometry on a concave torus."""

from __future__ import annotations

import argparse
import os
import sys


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--plugin", required=True)
    args = parser.parse_args()

    import maya.standalone

    maya.standalone.initialize(name="python")
    from maya import cmds

    cmds.loadPlugin(os.path.abspath(args.plugin), quiet=True)
    script_dir = os.path.dirname(os.path.abspath(__file__))
    if script_dir not in sys.path:
        sys.path.insert(0, script_dir)
    import bfx_interactive

    torus = cmds.polyTorus(radius=3.0, sectionRadius=1.0,
                           subdivisionsX=40, subdivisionsY=20,
                           name="bfxEnvelopeTorus")[0]
    cmds.move(0.0, 4.0, 0.0, torus)
    cmds.select(torus, replace=True)
    asset = bfx_interactive.prepare_selected(
        pattern="radial", sectors=12, proxy_x=4, proxy_y=3, proxy_z=4,
        mesh_occupancy=True)
    impact = (4.0, 4.0, 0.0)
    result = bfx_interactive.fracture_asset_at_point(
        asset,
        impact,
        impact_normal=(1.0, 0.0, 0.0),
        radius=0.8,
        damage_depth_ratio=0.9,
        damage_surface_spread=1.0,
        damage_irregularity=0.1,
        rigid_bodies=False,
        source_patch_visuals=True,
        select_result=False,
    )
    group, pieces = result[0], result[1:]
    if cmds.getAttr(group + ".bfxGeometryBackend") != "manifoldBoolean":
        raise RuntimeError("Impact envelope left the persistent-solid backend.")
    if abs(cmds.getAttr(group + ".bfxDamageDepthRatio") - 0.9) > 1.0e-6:
        raise RuntimeError("Impact depth was not recorded on the fracture event.")
    remainder = [piece for piece in pieces
                 if cmds.getAttr(piece + ".bfxPatternGroupId") == 0]
    if len(remainder) != 1:
        raise RuntimeError("Expected one torus remainder.")
    indices = [int(item) for item in (cmds.getAttr(
        remainder[0] + ".bfxInteriorFaces") or "").split()]
    if not indices:
        raise RuntimeError("Torus remainder has no crater boundary faces.")
    shape = cmds.listRelatives(remainder[0], shapes=True, fullPath=True, type="mesh")[0]
    faces = ["%s.f[%d]" % (shape, index) for index in indices]
    vertices = cmds.ls(cmds.polyListComponentConversion(
        faces, fromFace=True, toVertex=True), flatten=True) or []
    points = [cmds.pointPosition(vertex, world=True) for vertex in vertices]
    unique_y = {round(point[1], 3) for point in points}
    unique_z = {round(point[2], 3) for point in points}
    if len(unique_y) <= 8 or len(unique_z) <= 8:
        raise RuntimeError("Torus wound still has a rectangular impact boundary.")
    if max(abs(point[1] - impact[1]) for point in points) > 1.1:
        raise RuntimeError("Impact envelope exceeded its configured surface spread.")
    if any(entry["selected"] or entry["display_colors"] or entry["override_enabled"]
           or entry["bullet_shapes_visible"]
           for entry in bfx_interactive.generated_piece_display_audit(pieces)):
        raise RuntimeError("Torus fracture retained green/debug display state.")
    persistent_markers = [
        node for node in (cmds.ls(transforms=True) or [])
        if cmds.attributeQuery("bfxImpactMarker", node=node, exists=True)
    ]
    if persistent_markers:
        raise RuntimeError("Fracture created persistent impact-marker scene nodes.")
    print("BFX_IMPACT_ENVELOPE_SMOKE_OK pieces=%d boundaryVertices=%d"
          % (len(pieces), len(vertices)))
    maya.standalone.uninitialize()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
