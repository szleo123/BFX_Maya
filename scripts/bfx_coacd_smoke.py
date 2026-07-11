"""Optional end-to-end CoACD test using Maya mesh extraction and BFX caching."""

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
    import bfx_coacd
    import bfx_interactive

    status = bfx_coacd.dependency_status()
    if not status["available"]:
        print("BFX_COACD_SMOKE_SKIPPED: %s" % status["error"])
        return 77

    bfx_interactive.load_plugin(os.path.abspath(args.plugin))
    cmds.file(new=True, force=True)
    first = cmds.polyCube(name="bfxCoacdLeft")[0]
    second = cmds.polyCube(name="bfxCoacdRight")[0]
    cmds.move(2.0, 0.0, 0.0, second)
    source = cmds.polyUnite(first, second, constructionHistory=False, name="bfxCoacdSource")[0]
    cmds.select(source, replace=True)

    hulls = bfx_coacd.decompose_selected(
        threshold=0.05,
        max_convex_hulls=8,
        seed=2,
    )
    if len(hulls) < 2:
        raise RuntimeError("Expected CoACD to preserve the two disconnected convex components.")
    payload = bfx_coacd.serialize_hulls(hulls)
    asset = str(cmds.bfxPrepare(
        pattern="voronoi",
        sites=6,
        seed=2,
        proxyCacheData=payload,
        proxyBackend="coacd-%s" % bfx_coacd.COACD_VERSION,
    ))
    if cmds.getAttr(asset + ".proxyCount") != len(hulls):
        raise RuntimeError("Expected every CoACD hull to enter the BFX proxy cache.")
    if cmds.getAttr(asset + ".bfxProxyBackend") != "coacd-%s" % bfx_coacd.COACD_VERSION:
        raise RuntimeError("Expected CoACD backend metadata on the prepared asset.")
    fracture = bfx_interactive.fracture_asset_at_point(
        asset,
        (0.0, 0.0, 0.0),
        radius=3.0,
        rigid_bodies=True,
        create_ground=False,
        gravity=False,
        source_patch_visuals=True,
        show_impact_marker=False,
        max_pieces=64,
        select_result=False,
    )
    pieces = fracture[1:]
    if not pieces or len(bfx_interactive.rigid_bodies_for_nodes(pieces)) != len(pieces):
        raise RuntimeError("Expected safe post-command rigid bodies for every CoACD shard.")
    if not all(cmds.getAttr(piece + ".bfxVisibleMeshWatertight") == 1 for piece in pieces):
        raise RuntimeError("Expected every CoACD shard to expose a watertight visible mesh.")

    cmds.file(new=True, force=True)
    scaled_source = cmds.polySphere(
        radius=1.0,
        subdivisionsX=20,
        subdivisionsY=20,
        name="bfxCoacdScaledSphere",
    )[0]
    cmds.scale(5.0, 5.0, 5.0, scaled_source)
    cmds.move(0.0, 7.0, 0.0, scaled_source)
    cmds.select(scaled_source, replace=True)
    scaled_hulls = bfx_coacd.decompose_selected(
        threshold=0.05,
        max_convex_hulls=32,
        seed=1,
    )
    scaled_asset = str(cmds.bfxPrepare(
        pattern="voronoi",
        sites=12,
        seed=1,
        proxyCacheData=bfx_coacd.serialize_hulls(scaled_hulls),
        proxyBackend="coacd-%s" % bfx_coacd.COACD_VERSION,
    ))
    scaled_fracture = bfx_interactive.fracture_asset_at_point(
        scaled_asset,
        (5.0, 7.0, 0.0),
        radius=0.65,
        rigid_bodies=True,
        create_ground=False,
        gravity=False,
        source_patch_visuals=True,
        show_impact_marker=False,
        max_pieces=96,
        select_result=False,
    )
    scaled_pieces = scaled_fracture[1:]
    scaled_bounds = cmds.exactWorldBoundingBox(scaled_pieces)
    scaled_extents = [scaled_bounds[index + 3] - scaled_bounds[index] for index in range(3)]
    if min(scaled_extents) < 9.5:
        raise RuntimeError("Scaled CoACD source collapsed to object-space shard size: %s." % scaled_extents)
    if len(bfx_interactive.rigid_bodies_for_nodes(scaled_pieces)) != len(scaled_pieces):
        raise RuntimeError("Expected one rigid body per scaled CoACD shard.")
    if not cmds.getAttr(scaled_fracture[0] + ".bfxOutputTransformBaked"):
        raise RuntimeError("Expected scaled CoACD hierarchy to be baked before dynamics.")
    volume = sum(float(cmds.getAttr(piece + ".bfxVolume")) for piece in scaled_pieces)
    mass = sum(float(cmds.getAttr(piece + ".bfxRigidBodyMass")) for piece in scaled_pieces)
    if volume <= 0.0 or abs(mass / volume - 125.0) > 1.0e-3:
        raise RuntimeError("Scaled CoACD mass did not retain the 5^3 volume multiplier.")
    scaled_remainder = [
        piece for piece in scaled_pieces
        if cmds.getAttr(piece + ".bfxPatternGroupId") == 0
    ]
    if len(scaled_remainder) != 1:
        raise RuntimeError("Expected one scaled sphere remainder shard.")
    recursive_options = bfx_interactive.ClickFractureOptions(
        prepare_pattern="voronoi",
        prepare_sites=12,
        prepare_proxy_backend="coacd",
    )
    if cmds.getAttr(scaled_fracture[0] + ".bfxGeometryBackend") == "manifoldBoolean":
        recursive_asset = bfx_interactive.ensure_asset_for_fracture_target(
            scaled_remainder[0],
            recursive_options,
        )
        if not recursive_asset or not cmds.objExists(recursive_asset):
            raise RuntimeError("Persistent scaled sphere remainder could not be prepared recursively.")
        for piece in scaled_pieces:
            if not cmds.getAttr(piece + ".bfxPersistentVisualSolid"):
                raise RuntimeError("Manifold output lost persistent-solid metadata: %s" % piece)
            if not cmds.getAttr(piece + ".bfxVisibleMeshWatertight"):
                raise RuntimeError("Manifold output is not watertight: %s" % piece)
    else:
        try:
            bfx_interactive.ensure_asset_for_fracture_target(
                scaled_remainder[0],
                recursive_options,
            )
        except RuntimeError as exc:
            if "proxy-only shard" not in str(exc):
                raise
        else:
            raise RuntimeError("Legacy proxy-only recursive sphere fracture was not safely rejected.")

    cmds.file(new=True, force=True)
    torus = cmds.polyTorus(
        radius=1.0,
        sectionRadius=0.5,
        subdivisionsX=20,
        subdivisionsY=20,
        name="bfxCoacdScaledTorus",
    )[0]
    cmds.move(0.0, 5.72, 0.0, torus)
    cmds.scale(4.0, 4.0, 4.0, torus)
    cmds.select(torus, replace=True)
    torus_hulls = bfx_coacd.decompose_selected(
        threshold=0.05,
        max_convex_hulls=32,
        seed=1,
    )
    torus_asset = str(cmds.bfxPrepare(
        pattern="voronoi",
        sites=12,
        seed=1,
        proxyCacheData=bfx_coacd.serialize_hulls(torus_hulls),
        proxyBackend="coacd-%s" % bfx_coacd.COACD_VERSION,
    ))
    torus_fracture = bfx_interactive.fracture_asset_at_point(
        torus_asset,
        (0.0, 5.72, 6.0),
        impact_normal=(0.0, 0.0, 1.0),
        radius=0.65,
        rigid_bodies=False,
        source_patch_visuals=True,
        show_impact_marker=False,
        max_pieces=96,
        select_result=False,
    )
    torus_pieces = torus_fracture[1:]
    if len(torus_pieces) > 13:
        raise RuntimeError("One Voronoi impact created more than one shard per cell plus remainder.")
    remainder = [
        piece for piece in torus_pieces
        if cmds.getAttr(piece + ".bfxPatternGroupId") == 0
    ]
    if len(remainder) != 1:
        raise RuntimeError("Expected one stable CoACD remainder compound for the torus.")
    if cmds.getAttr(torus_fracture[0] + ".bfxGeometryBackend") == "manifoldBoolean":
        if cmds.getAttr(remainder[0] + ".bfxInteriorVisualMode") != "manifoldBoolean":
            raise RuntimeError("Torus remainder did not retain exact Boolean render geometry.")
        if not cmds.getAttr(remainder[0] + ".bfxPersistentVisualSolid"):
            raise RuntimeError("Torus remainder lost persistent-solid state.")
        if not cmds.getAttr(remainder[0] + ".bfxVisibleMeshWatertight"):
            raise RuntimeError("Torus remainder is not watertight.")
        if cmds.getAttr(remainder[0] + ".bfxConvexCount") != 0:
            raise RuntimeError("CoACD hulls leaked into the torus render representation.")
    else:
        if cmds.getAttr(remainder[0] + ".bfxInteriorVisualMode") != "closedProxyFallback":
            raise RuntimeError("Legacy torus remainder exposed unsafe source-surface cap fans.")
        if cmds.getAttr(remainder[0] + ".bfxRepairedOpenProxyCount") < cmds.getAttr(
            remainder[0] + ".bfxConvexCount"
        ):
            raise RuntimeError("Concave torus remainder was not repaired independently per CoACD hull.")
        if cmds.getAttr(remainder[0] + ".bfxConvexCount") < len(torus_hulls):
            raise RuntimeError("Legacy torus remainder did not retain all prepared CoACD hull regions.")
    print("BFX_COACD_SMOKE_OK hulls=%d pieces=%d" % (len(hulls), len(pieces)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
