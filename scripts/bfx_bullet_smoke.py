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
        physics_backend="bullet",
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
    if not cmds.ls(type="bulletSolverShape"):
        raise RuntimeError("Bullet workflow has no Bullet solver.")
    initial_y = [cmds.xform(piece, query=True, worldSpace=True, translation=True)[1] for piece in pieces]
    cmds.currentTime(24, edit=True)
    final_y = [cmds.xform(piece, query=True, worldSpace=True, translation=True)[1] for piece in pieces]
    if min(final_y[i] - initial_y[i] for i in range(len(pieces))) >= -0.1:
        raise RuntimeError("Bullet gravity did not move any fracture piece downward.")
    print("bfx_bullet_smoke passed: %d Bullet shards" % len(pieces))
    maya.standalone.uninitialize()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
