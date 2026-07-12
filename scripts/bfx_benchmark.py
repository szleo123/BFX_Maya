"""Headless timing benchmark for the BFX remake Maya plugin.

Run with Maya's Python interpreter, for example:

    E:/Maya2025/Maya2025/bin/mayapy.exe scripts/bfx_benchmark.py --plugin build_maya_physics_nmake/bin/BFXMaya.mll
"""

from __future__ import annotations

import argparse
import os
import statistics
import sys
import time
from typing import List

import maya.standalone


def _repo_root() -> str:
    return os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def _default_plugin_path() -> str:
    return os.path.join(_repo_root(), "build_maya_physics_nmake", "bin", "BFXMaya.mll")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Run a BFX Maya plugin timing benchmark.")
    parser.add_argument(
        "--plugin",
        default=_default_plugin_path(),
        help="Path to BFXMaya.mll. Defaults to build_maya_physics_nmake/bin/BFXMaya.mll.",
    )
    parser.add_argument("--iterations", type=int, default=24, help="Number of timed fracture iterations.")
    parser.add_argument(
        "--source-patches",
        action="store_true",
        help="Create source-patch debug meshes during each timed fracture.",
    )
    parser.add_argument(
        "--source-patch-visuals",
        action="store_true",
        help="Use source-patch visual mode during each timed fracture.",
    )
    parser.add_argument("--rigid-bodies", action="store_true", help="Create active rigid bodies for timed pieces.")
    parser.add_argument("--display-materials", action="store_true", help="Assign exterior/interior display materials.")
    parser.add_argument("--physics-scene", action="store_true", help="Create/reuse ground and gravity during timing.")
    parser.add_argument("--impulse-strength", type=float, default=0.0, help="Outward impact impulse for timed pieces.")
    parser.add_argument("--auto-prepare", action="store_true", help="Eagerly prepare every generated piece.")
    parser.add_argument(
        "--max-average-ms",
        type=float,
        default=25.0,
        help="Fail if average core fracture time is above this threshold.",
    )
    parser.add_argument(
        "--max-average-wall-ms",
        type=float,
        default=0.0,
        help="Fail if average end-to-end Maya command time exceeds this threshold. 0 disables this check.",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    script_dir = os.path.dirname(os.path.abspath(__file__))
    if script_dir not in sys.path:
        sys.path.insert(0, script_dir)

    maya.standalone.initialize(name="python")

    import maya.cmds as cmds
    import bfx_interactive

    plugin_path = os.path.abspath(args.plugin)
    if not os.path.exists(plugin_path):
        raise RuntimeError("BFX plugin not found: %s" % plugin_path)

    iterations = max(int(args.iterations), 1)
    cmds.file(new=True, force=True)
    bfx_interactive.load_plugin(plugin_path)

    benchmark_cube = str(cmds.polyCube(width=2, height=2, depth=2, name="bfxBenchmarkCube")[0])
    cmds.move(0.0, 2.0, 0.0, benchmark_cube)
    cmds.select(benchmark_cube, replace=True)
    asset = bfx_interactive.prepare_selected(
        pattern="radial",
        proxy_x=4,
        proxy_y=2,
        proxy_z=1,
        sectors=12,
        cells_x=3,
        cells_y=2,
        cells_z=1,
    )

    elapsed: List[float] = []
    wall_elapsed: List[float] = []
    pieces: List[int] = []
    clip_tests: List[int] = []
    broadphase_skips: List[int] = []
    source_patch_counts: List[int] = []
    interior_visual_counts: List[int] = []
    for index in range(iterations):
        impact_x = -0.65 + (index % 4) * 0.35
        impact_z = -0.35 + ((index // 4) % 3) * 0.35
        started = time.perf_counter()
        result = bfx_interactive.fracture_asset_at_point(
            asset,
            (impact_x, 2.0, impact_z),
            radius=0.45,
            rigid_bodies=bool(args.rigid_bodies),
            hide_source=False,
            create_ground=bool(args.physics_scene),
            gravity=bool(args.physics_scene),
            impulse_strength=float(args.impulse_strength),
            display_materials=bool(args.display_materials),
            show_impact_marker=False,
            auto_prepare_pieces=bool(args.auto_prepare),
            select_result=False,
            max_pieces=64,
            source_patches=bool(args.source_patches),
            source_patch_visuals=bool(args.source_patch_visuals),
        )
        wall_elapsed.append((time.perf_counter() - started) * 1000.0)
        if not result or not cmds.objExists(result[0]):
            raise RuntimeError("Benchmark fracture did not create an output group.")
        elapsed.append(float(cmds.getAttr(result[0] + ".bfxElapsedMs")))
        pieces.append(int(cmds.getAttr(result[0] + ".bfxPieceCount")))
        clip_tests.append(int(cmds.getAttr(result[0] + ".bfxClipTests")))
        broadphase_skips.append(int(cmds.getAttr(result[0] + ".bfxBroadPhaseSkips")))
        source_patch_counts.append(
            len(bfx_interactive.source_patch_debug_meshes_for_pieces([str(piece) for piece in result[1:]]))
        )
        interior_visual_counts.append(
            len(bfx_interactive.interior_visual_meshes_for_pieces([str(piece) for piece in result[1:]]))
        )
        if args.rigid_bodies:
            bfx_interactive.retire_rigid_bodies_for_nodes(result[1:])
        cmds.delete(result)

    average_ms = statistics.mean(elapsed)
    max_ms = max(elapsed)
    min_ms = min(elapsed)
    average_wall_ms = statistics.mean(wall_elapsed)
    max_wall_ms = max(wall_elapsed)
    min_wall_ms = min(wall_elapsed)
    if average_ms > float(args.max_average_ms):
        raise RuntimeError(
            "BFX benchmark average %.4f ms exceeded %.4f ms."
            % (average_ms, float(args.max_average_ms))
        )
    if float(args.max_average_wall_ms) > 0.0 and average_wall_ms > float(args.max_average_wall_ms):
        raise RuntimeError(
            "BFX benchmark average wall time %.4f ms exceeded %.4f ms."
            % (average_wall_ms, float(args.max_average_wall_ms))
        )

    print("BFX_BENCH_ASSET=%s" % asset)
    print("BFX_BENCH_ITERATIONS=%d" % iterations)
    print("BFX_BENCH_SOURCE_PATCHES=%s" % bool(args.source_patches))
    print("BFX_BENCH_SOURCE_PATCH_VISUALS=%s" % bool(args.source_patch_visuals))
    print("BFX_BENCH_RIGID_BODIES=%s" % bool(args.rigid_bodies))
    print("BFX_BENCH_DISPLAY_MATERIALS=%s" % bool(args.display_materials))
    print("BFX_BENCH_PHYSICS_SCENE=%s" % bool(args.physics_scene))
    print("BFX_BENCH_AUTO_PREPARE=%s" % bool(args.auto_prepare))
    print("BFX_BENCH_AVG_MS=%.6f" % average_ms)
    print("BFX_BENCH_MIN_MS=%.6f" % min_ms)
    print("BFX_BENCH_MAX_MS=%.6f" % max_ms)
    print("BFX_BENCH_AVG_WALL_MS=%.6f" % average_wall_ms)
    print("BFX_BENCH_MIN_WALL_MS=%.6f" % min_wall_ms)
    print("BFX_BENCH_MAX_WALL_MS=%.6f" % max_wall_ms)
    print("BFX_BENCH_AVG_PIECES=%.3f" % statistics.mean(pieces))
    print("BFX_BENCH_AVG_CLIP_TESTS=%.3f" % statistics.mean(clip_tests))
    print("BFX_BENCH_AVG_BROADPHASE_SKIPS=%.3f" % statistics.mean(broadphase_skips))
    print("BFX_BENCH_AVG_SOURCE_PATCHES=%.3f" % statistics.mean(source_patch_counts))
    print("BFX_BENCH_AVG_INTERIOR_VISUALS=%.3f" % statistics.mean(interior_visual_counts))
    print("BFX_BENCH_OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
