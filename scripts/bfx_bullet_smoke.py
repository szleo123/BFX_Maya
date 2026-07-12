"""Verify the artist-facing Maya Bullet physics path."""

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

    cube = cmds.polyCube(width=3.0, height=3.0, depth=3.0, name="bfxBulletCube")[0]
    cmds.move(0.0, 6.0, 0.0, cube)
    cmds.select(cube, replace=True)
    asset = bfx_interactive.prepare_selected(pattern="radial", sectors=6)
    result = bfx_interactive.fracture_asset_at_point(
        asset,
        (1.5, 6.0, 0.0),
        radius=0.8,
        rigid_bodies=True,
        create_ground=True,
        gravity=True,
        gravity_magnitude=9.8,
        impulse_strength=0.0,
        show_impact_marker=False,
        select_result=False,
    )
    pieces = result[1:]
    if cmds.getAttr(result[0] + ".bfxPhysicsBackend") != "bullet":
        raise RuntimeError("Fracture group did not record the Bullet backend.")
    bullet_bodies = bfx_interactive.rigid_bodies_for_nodes(pieces)
    if len(bullet_bodies) != len(pieces):
        raise RuntimeError("Expected one Bullet body per persistent shard.")
    if any(cmds.nodeType(body) != "bulletRigidBodyShape" for body in bullet_bodies):
        raise RuntimeError("Legacy rigid bodies leaked into the Bullet workflow.")
    if cmds.ls(type="rigidSolver"):
        raise RuntimeError("Bullet workflow created a legacy rigidSolver.")
    solvers = cmds.ls(type="bulletSolverShape") or []
    if not solvers:
        raise RuntimeError("Bullet workflow has no Bullet solver.")
    remainder = [piece for piece in pieces if cmds.getAttr(piece + ".bfxPatternGroupId") == 0]
    if len(remainder) != 1:
        raise RuntimeError("Expected one persistent unbroken remainder.")
    remainder_body = bfx_interactive.rigid_bodies_for_nodes(remainder)[0]
    if cmds.getAttr(remainder_body + ".bodyType") != 2:
        raise RuntimeError("The remainder must be dynamic so it can fall naturally.")
    if cmds.getAttr(remainder_body + ".collisionFilterGroup") != 2:
        raise RuntimeError("The remainder did not receive its filtered collision group.")
    if cmds.getAttr(remainder_body + ".collisionFilterMask") != 3:
        raise RuntimeError("The remainder must collide with environment/remainders, not carved shards.")
    dynamic_pieces = [piece for piece in pieces if piece not in remainder]
    if any(cmds.getAttr(bfx_interactive.rigid_bodies_for_nodes([piece])[0] + ".bodyType") != 2
           for piece in dynamic_pieces):
        raise RuntimeError("Impact shards must be dynamic Bullet bodies.")
    if any(cmds.getAttr(bfx_interactive.rigid_bodies_for_nodes([piece])[0]
                        + ".collisionFilterMask") != 5 for piece in dynamic_pieces):
        raise RuntimeError("Impact shards did not receive the shard/environment collision mask.")
    if any(cmds.getAttr(body + ".visibility") for body in bullet_bodies):
        raise RuntimeError("Bullet collision helpers should be hidden from artists.")
    display_audit = bfx_interactive.generated_piece_display_audit(pieces)
    if any(entry["selected"] or entry["display_colors"] or entry["override_enabled"]
           or entry["bullet_shapes_visible"] for entry in display_audit):
        raise RuntimeError("Generated piece display state can produce green debug shading: %s"
                           % display_audit)
    if any(not entry["shading_groups"] for entry in display_audit):
        raise RuntimeError("A generated render mesh has no shading group.")
    ground = "bfxGround"
    if not cmds.objExists(ground) or not cmds.attributeQuery(
        "bfxGroundThickness", node=ground, exists=True
    ):
        raise RuntimeError("Expected a thick Bullet ground box.")
    if not cmds.getAttr(solvers[0] + ".splitImpulse"):
        raise RuntimeError("Bullet split impulse must be enabled.")
    if cmds.getAttr(solvers[0] + ".maxNumIterations") < 20:
        raise RuntimeError("Bullet solver iterations are too low for fracture contacts.")
    initial_y = [cmds.xform(piece, query=True, worldSpace=True, translation=True)[1] for piece in pieces]
    initial_remainder = cmds.xform(remainder[0], query=True, worldSpace=True, translation=True)
    cmds.currentTime(4, edit=True)
    frame4_remainder = cmds.xform(remainder[0], query=True, worldSpace=True, translation=True)
    if max(abs(frame4_remainder[i] - initial_remainder[i]) for i in range(3)) > 1.0:
        raise RuntimeError("Dynamic remainder exploded during initial Bullet settling.")
    cmds.currentTime(24, edit=True)
    final_y = [cmds.xform(piece, query=True, worldSpace=True, translation=True)[1] for piece in pieces]
    if min(final_y[i] - initial_y[i] for i in range(len(pieces))) >= -0.1:
        raise RuntimeError("Bullet gravity did not move any fracture piece downward.")
    if final_y[pieces.index(remainder[0])] - initial_y[pieces.index(remainder[0])] >= -0.1:
        raise RuntimeError("Dynamic remainder remained floating instead of falling.")
    print("bfx_bullet_smoke passed: %d Bullet shards" % len(pieces))
    maya.standalone.uninitialize()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
