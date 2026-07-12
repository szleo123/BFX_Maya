"""Maya smoke test for the persistent Manifold visual-solid path."""

from __future__ import annotations

import argparse
import os


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--plugin", required=True)
    args = parser.parse_args()

    import maya.standalone

    maya.standalone.initialize(name="python")
    from maya import cmds

    cmds.loadPlugin(os.path.abspath(args.plugin), quiet=True)
    cube = cmds.polyCube(width=4.0, height=4.0, depth=4.0, name="bfxSolidSmokeCube")[0]
    cmds.select(cube, replace=True)
    asset = str(cmds.bfxPrepare(
        pattern="voronoi", sites=10, seed=7, meshOccupancy=True))
    first = list(cmds.bfxFracture(
        impactX=2.0,
        impactY=0.0,
        impactZ=0.0,
        radius=0.8,
        localizePattern=True,
        hideSource=True,
    ))
    if len(first) < 3:
        raise RuntimeError("Persistent fracture did not create local shards and a remainder.")
    if cmds.getAttr(first[0] + ".bfxGeometryBackend") != "manifoldBoolean":
        raise RuntimeError("Fracture did not select the Manifold Boolean backend.")
    for piece in first[1:]:
        if not cmds.getAttr(piece + ".bfxPersistentVisualSolid"):
            raise RuntimeError("Generated piece has no persistent visual solid: %s" % piece)
        if not cmds.getAttr(piece + ".bfxVisibleMeshWatertight"):
            raise RuntimeError("Generated piece is not watertight: %s" % piece)
        if not (cmds.listRelatives(piece, shapes=True, type="mesh") or []):
            raise RuntimeError("Generated piece has no direct render mesh: %s" % piece)
        if int(cmds.polyEvaluate(piece, shell=True)) != 1:
            raise RuntimeError("Generated piece contains disconnected islands: %s" % piece)

    remainder = next(
        piece for piece in first[1:]
        if int(cmds.getAttr(piece + ".bfxPatternGroupId")) == 0
    )
    cmds.select(remainder, replace=True)
    recursive_asset = str(cmds.bfxPrepare(
        pattern="radial", sectors=8, meshOccupancy=True))
    second = list(cmds.bfxFracture(
        impactX=1.4,
        impactY=0.0,
        impactZ=0.0,
        radius=0.55,
        localizePattern=True,
        hideSource=True,
    ))
    if len(second) < 3:
        raise RuntimeError("Second click did not fracture a persistent generated piece.")
    if cmds.getAttr(second[0] + ".bfxGeometryBackend") != "manifoldBoolean":
        raise RuntimeError("Recursive fracture fell back to collision proxies.")
    for piece in second[1:]:
        if not cmds.getAttr(piece + ".bfxPersistentVisualSolid"):
            raise RuntimeError("Recursive output lost persistent-solid state: %s" % piece)
        if not cmds.getAttr(piece + ".bfxVisibleMeshWatertight"):
            raise RuntimeError("Recursive output is not watertight: %s" % piece)
        if int(cmds.polyEvaluate(piece, shell=True)) != 1:
            raise RuntimeError("Recursive output contains disconnected islands: %s" % piece)

    if not cmds.objExists(asset) or not cmds.objExists(recursive_asset):
        raise RuntimeError("Prepared solid assets were not retained.")
    print("bfx_solid_smoke passed: %d first-generation, %d recursive pieces" % (
        len(first) - 1, len(second) - 1))
    maya.standalone.uninitialize()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
