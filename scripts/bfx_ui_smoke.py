"""Headless import and binding-schema test for the dockable BFX PySide6 panel."""

from __future__ import annotations

import argparse
import os
import sys
import tempfile

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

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

    from PySide6 import QtCore, QtWidgets
    application = QtWidgets.QApplication.instance() or QtWidgets.QApplication([])
    settings_directory = tempfile.TemporaryDirectory()
    QtCore.QSettings.setDefaultFormat(QtCore.QSettings.IniFormat)
    QtCore.QSettings.setPath(
        QtCore.QSettings.IniFormat,
        QtCore.QSettings.UserScope,
        settings_directory.name,
    )
    maya.standalone.initialize(name="python")
    from maya import cmds

    import bfx_interactive
    import bfx_ui
    bfx_interactive.load_plugin(os.path.abspath(args.plugin))
    if set(bfx_ui.PRESETS) != {"Realtime", "Quality", "Large Destruction"}:
        raise RuntimeError("Expected the three realtime Bullet artist presets.")
    if not issubclass(bfx_ui.BfxFractureWidget, QtWidgets.QWidget):
        raise RuntimeError("Expected independently testable Qt widget base.")
    if not issubclass(bfx_ui.BfxFracturePanel, bfx_ui.BfxFractureWidget):
        raise RuntimeError("Expected Maya dock wrapper to derive from the BFX widget.")
    if not hasattr(QtWidgets.QCheckBox, "stateChanged"):
        raise RuntimeError("Expected the Maya 2025 PySide6 checkbox persistence signal.")
    if bfx_interactive.install_menu() != "":
        raise RuntimeError("Expected menu installation to be a safe no-op in Maya batch mode.")
    if bfx_interactive.bootstrap_plugin_ui() != "":
        raise RuntimeError("Expected automatic UI bootstrap to be a safe no-op in Maya batch mode.")

    quality = bfx_ui.PRESETS["Quality"]
    if tuple(quality["proxies"]) != (6, 6, 6):
        raise RuntimeError("Expected Quality preset 6x6x6 proxy resolution.")
    if quality["pattern"] != "voronoi":
        raise RuntimeError("Expected Quality preset Voronoi triangle-aware preparation.")
    if quality["max_pieces"] != 96 or not quality["visuals"]:
        raise RuntimeError("Expected Quality preset piece cap and welded visuals.")
    realtime = bfx_ui.PRESETS["Realtime"]
    if realtime["pattern"] != "radial" or tuple(realtime["proxies"]) != (3, 3, 3):
        raise RuntimeError("Expected non-boxy radial realtime preparation defaults.")
    if realtime["impulse"] != 0.0 or not realtime["visuals"]:
        raise RuntimeError("Expected stable falling dynamics and welded visuals by default.")
    if bfx_interactive.ClickFractureOptions().select_result:
        raise RuntimeError("Viewport fracture must not leave green hierarchy selection highlighting.")
    model_editor_calls = []
    original_model_editor = bfx_interactive.cmds.modelEditor
    bfx_interactive.cmds.modelEditor = lambda panel, **kwargs: (
        model_editor_calls.append((panel, kwargs)) or True)
    try:
        if bfx_interactive.enable_default_material_in_viewport("modelPanelTest") != "modelPanelTest":
            raise RuntimeError("Default-material viewport activation rejected a valid model panel.")
    finally:
        bfx_interactive.cmds.modelEditor = original_model_editor
    if not any(call[1].get("edit") and call[1].get("useDefaultMaterial")
               for call in model_editor_calls):
        raise RuntimeError("Prepare + Arm does not enable Maya's Use Default Material flag.")
    if "enable_default_material_in_viewport" not in (
        bfx_interactive.prepare_selection_for_click.__code__.co_names
    ):
        raise RuntimeError("Prepare + Arm is not wired to default-material viewport activation.")
    required_methods = (
        "prepare_and_arm",
        "arm_tool",
        "apply_physics",
        "preview_pattern",
        "preview_proxies",
        "clear_session",
        "refresh_status",
    )
    for method in required_methods:
        if not callable(getattr(bfx_ui.BfxFractureWidget, method, None)):
            raise RuntimeError("Missing essential BFX panel binding: %s" % method)
    widget = bfx_ui.BfxFractureWidget(start_timer=False)
    widget.preset.setCurrentText("Realtime")
    widget.apply_preset(notify=False)
    if widget.pattern.currentText() != "radial":
        raise RuntimeError("Expected migrated Realtime settings on first UI construction.")
    if widget.impulse.value() != 0.0 or not widget.welded_visuals.isChecked():
        raise RuntimeError("Expected stable source-visual defaults in the constructed panel.")
    if widget.damage_depth.value() <= 0.0 or widget.surface_spread.value() <= 0.0:
        raise RuntimeError("Impact-envelope controls were not initialized.")
    if widget.irregularity.value() <= 0.0:
        raise RuntimeError("Brittle presets should include deterministic boundary irregularity.")
    context_values = widget._context_values()
    if "prepare_proxy_backend" in context_values or "physics_backend" in context_values:
        raise RuntimeError("Removed backend selectors leaked into the simplified UI schema.")
    if "show_impact_cursor" not in context_values or "show_impact_marker" in context_values:
        raise RuntimeError("The UI did not replace persistent markers with the live cursor.")
    live_options = bfx_interactive.ClickFractureOptions(radius=0.5)
    bfx_interactive._CONTEXT_OPTIONS[bfx_interactive.DEFAULT_CONTEXT] = live_options
    widget.radius.setValue(1.75)
    widget.surface_spread.setValue(1.2)
    widget.damage_depth.setValue(0.7)
    application.processEvents()
    if live_options.radius != 1.75:
        raise RuntimeError("Editing impact radius did not update the armed context.")
    if live_options.damage_surface_spread != 1.2 or live_options.damage_depth_ratio != 0.7:
        raise RuntimeError("Editing the impact envelope did not update the armed context.")
    current_context = str(cmds.currentCtx())
    bfx_interactive._CONTEXT_OPTIONS[current_context] = live_options
    original_surface_hit = bfx_interactive.fracture_target_surface_hit_from_screen
    bfx_interactive.fracture_target_surface_hit_from_screen = (
        lambda _x, _y, _options: (
            "mockSurface", (1.0, 2.0, 3.0), (0.0, 1.0, 0.0)))
    feedback = bfx_interactive._context_hover_native(50, 75)
    bfx_interactive.fracture_target_surface_hit_from_screen = original_surface_hit
    if len(feedback) != 9 or abs(feedback[7] - 2.1) > 1.0e-6:
        raise RuntimeError("Live cursor footprint does not match radius times surface spread.")
    if abs(feedback[8] - 1.225) > 1.0e-6:
        raise RuntimeError("Live cursor depth does not match the current depth ratio.")
    bfx_interactive._CONTEXT_OPTIONS.pop(current_context, None)
    bfx_interactive._CONTEXT_OPTIONS.pop(bfx_interactive.DEFAULT_CONTEXT, None)
    widget.close()
    application.processEvents()
    if "bfx_ui.py" not in bfx_interactive.show_window.__code__.co_names and "bfx_ui" not in bfx_interactive.show_window.__code__.co_names:
        raise RuntimeError("Expected bfx_interactive.show_window to route to the Qt panel.")
    print("BFX_UI_SMOKE_OK")
    settings_directory.cleanup()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
