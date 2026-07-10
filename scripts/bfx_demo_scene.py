"""Create a ready-to-use BFX interactive fracture demo scene.

Run headless with Maya's Python interpreter:

    E:/Maya2025/Maya2025/bin/mayapy.exe scripts/bfx_demo_scene.py --plugin build_maya_physics_nmake/bin/BFXMaya.mll

Inside Maya, put this directory on sys.path and run:

    import bfx_demo_scene
    bfx_demo_scene.create_demo_scene()
"""

from __future__ import annotations

import argparse
import os
import sys
from typing import Any, Dict, Optional


def _repo_root() -> str:
    return os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def _default_plugin_path() -> str:
    return os.path.join(_repo_root(), "build_maya_physics_nmake", "bin", "BFXMaya.mll")


def _ensure_script_path() -> None:
    script_dir = os.path.dirname(os.path.abspath(__file__))
    if script_dir not in sys.path:
        sys.path.insert(0, script_dir)


def create_demo_scene(
    plugin_path: Optional[str] = None,
    new_scene: bool = True,
    save_path: Optional[str] = None,
) -> Dict[str, Any]:
    """Build a small scene prepared for viewport click fracture."""

    _ensure_script_path()

    import maya.cmds as cmds
    import bfx_interactive

    if new_scene:
        cmds.file(new=True, force=True)
    bfx_interactive.load_plugin(plugin_path)

    fracture_set = bfx_interactive.create_fracture_set("bfxDemoFractureSet#")

    demo_cube = str(cmds.polyCube(width=2.5, height=2.5, depth=2.5, name="bfxDemoCube")[0])
    cmds.move(0.0, 2.25, 0.0, demo_cube)
    cmds.select(demo_cube, replace=True)
    asset = bfx_interactive.prepare_selection_for_click(
        fracture_set=fracture_set,
        pattern="radial",
        cells_x=3,
        cells_y=2,
        cells_z=1,
        proxy_x=3,
        proxy_y=2,
        proxy_z=1,
        sectors=12,
        radius=0.65,
        density=1.0,
        create_ground=True,
        ground_size=14.0,
        ground_y=0.0,
        gravity=True,
        gravity_magnitude=9.8,
        impulse_strength=4.0,
        upward_bias=0.55,
        friction=0.55,
        bounciness=0.18,
        playback_start=1.0,
        playback_end=120.0,
        solver_step_size=0.025,
        collision_tolerance=0.015,
        source_patches=True,
        source_patch_visuals=True,
    )

    pattern_preview = bfx_interactive.preview_asset_pattern(
        asset,
        fracture_set=fracture_set,
        limit=12,
        select_preview=False,
    )
    proxy_preview = bfx_interactive.preview_asset_proxies(
        asset,
        fracture_set=fracture_set,
        limit=12,
        select_preview=False,
    )

    try:
        bfx_interactive.install_shelf(plugin_path=plugin_path)
    except RuntimeError:
        pass
    context = bfx_interactive.activate_click_context(
        fracture_set=fracture_set,
        radius=0.65,
        rigid_bodies=True,
        density=1.0,
        create_ground=True,
        ground_size=14.0,
        gravity=True,
        gravity_magnitude=9.8,
        impulse_strength=4.0,
        upward_bias=0.55,
        friction=0.55,
        bounciness=0.18,
        source_patches=True,
        source_patch_visuals=True,
        auto_prepare_pieces=False,
        prepare_pattern="radial",
        prepare_cells_x=3,
        prepare_cells_y=2,
        prepare_cells_z=1,
        prepare_proxy_x=2,
        prepare_proxy_y=1,
        prepare_proxy_z=1,
        prepare_sectors=10,
        playback_start=1.0,
        playback_end=120.0,
        solver_step_size=0.025,
        collision_tolerance=0.015,
    )

    cmds.select(asset, replace=True)
    summary = bfx_interactive.fracture_set_summary(fracture_set)
    if save_path:
        cmds.file(rename=save_path)
        cmds.file(save=True, type="mayaAscii")

    return {
        "fracture_set": fracture_set,
        "asset": asset,
        "context": context,
        "source_patch_visuals": bool(
            getattr(bfx_interactive._CONTEXT_OPTIONS.get(context), "source_patch_visuals", False)
        ),
        "pattern_preview": pattern_preview,
        "proxy_preview": proxy_preview,
        "summary": summary,
    }


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Create a BFX interactive demo scene.")
    parser.add_argument(
        "--plugin",
        default=_default_plugin_path(),
        help="Path to BFXMaya.mll. Defaults to build_maya_physics_nmake/bin/BFXMaya.mll.",
    )
    parser.add_argument("--save", default="", help="Optional .ma path to save the generated demo scene.")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    plugin_path = os.path.abspath(args.plugin)
    if not os.path.exists(plugin_path):
        raise RuntimeError("BFX plugin not found: %s" % plugin_path)

    import maya.standalone

    maya.standalone.initialize(name="python")
    result = create_demo_scene(
        plugin_path=plugin_path,
        new_scene=True,
        save_path=os.path.abspath(args.save) if args.save else None,
    )
    summary = result["summary"]
    if not summary["assets"] or not summary["physics_helpers"] or not summary["previews"]:
        raise RuntimeError("BFX demo scene was not fully prepared.")
    if not result["source_patch_visuals"]:
        raise RuntimeError("BFX demo scene did not enable source-patch visual click mode.")
    print("BFX_DEMO_SET=%s" % result["fracture_set"])
    print("BFX_DEMO_ASSET=%s" % result["asset"])
    print("BFX_DEMO_CONTEXT=%s" % result["context"])
    print("BFX_DEMO_SOURCE_PATCH_VISUALS=%s" % result["source_patch_visuals"])
    print("BFX_DEMO_PREVIEWS=%d" % len(summary["previews"]))
    print("BFX_DEMO_HELPERS=%d" % len(summary["physics_helpers"]))
    print("BFX_DEMO_OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
