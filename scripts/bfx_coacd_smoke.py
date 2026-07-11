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
    print("BFX_COACD_SMOKE_OK hulls=%d pieces=%d" % (len(hulls), len(pieces)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
