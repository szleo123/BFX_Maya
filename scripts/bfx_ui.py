"""Dockable PySide6 user interface for BFX Maya fracture workflows."""

from __future__ import annotations

from typing import Any, Dict, Optional

import maya.cmds as cmds
from maya.app.general.mayaMixin import MayaQWidgetDockableMixin
from PySide6 import QtCore, QtWidgets

import bfx_interactive


PANEL_OBJECT_NAME = "BFXFracturePanel"
WORKSPACE_CONTROL = PANEL_OBJECT_NAME + "WorkspaceControl"
SETTINGS_VERSION = 3

_WINDOW: Optional["BfxFracturePanel"] = None


PRESETS: Dict[str, Dict[str, Any]] = {
    "Realtime": {
        "backend": "occupancy",
        "physics": "bullet",
        "pattern": "radial",
        "cells": (3, 2, 2),
        "proxies": (3, 3, 3),
        "sites": 10,
        "sectors": 10,
        "mesh_occupancy": True,
        "radius": 0.5,
        "max_pieces": 64,
        "visuals": True,
        "impulse": 0.0,
        "solver_step": 0.01,
        "collision_tolerance": 0.003,
        "explode": 0.003,
        "upward_bias": 0.15,
        "bounciness": 0.05,
    },
    "Quality": {
        "backend": "occupancy",
        "physics": "bullet",
        "pattern": "voronoi",
        "cells": (4, 3, 3),
        "proxies": (6, 6, 6),
        "sites": 12,
        "sectors": 12,
        "mesh_occupancy": True,
        "radius": 0.65,
        "max_pieces": 96,
        "visuals": True,
        "impulse": 0.0,
        "solver_step": 0.008,
        "collision_tolerance": 0.002,
        "explode": 0.002,
        "upward_bias": 0.1,
        "bounciness": 0.05,
    },
    "Large Destruction": {
        "backend": "occupancy",
        "physics": "bullet",
        "pattern": "radial",
        "cells": (3, 2, 2),
        "proxies": (4, 4, 4),
        "sites": 16,
        "sectors": 16,
        "mesh_occupancy": True,
        "radius": 1.25,
        "max_pieces": 128,
        "visuals": True,
        "impulse": 1.0,
        "solver_step": 0.01,
        "collision_tolerance": 0.004,
        "explode": 0.004,
        "upward_bias": 0.2,
        "bounciness": 0.08,
    },
    "Proxy Debug": {
        "backend": "bounds",
        "physics": "legacy",
        "pattern": "grid",
        "cells": (2, 2, 2),
        "proxies": (3, 3, 3),
        "sites": 8,
        "sectors": 8,
        "mesh_occupancy": True,
        "radius": 0.75,
        "max_pieces": 48,
        "visuals": False,
        "impulse": 0.0,
        "solver_step": 0.01,
        "collision_tolerance": 0.003,
        "explode": 0.0,
        "upward_bias": 0.0,
        "bounciness": 0.0,
    },
}


class BfxFractureWidget(QtWidgets.QWidget):
    """Artist-facing BFX preparation, fracture, dynamics, and session panel."""

    def __init__(self, parent=None, start_timer: bool = True):
        super().__init__(parent=parent)
        self.setObjectName(PANEL_OBJECT_NAME)
        self.setWindowTitle("BFX Interactive Fracture 0.4.0")
        self.setMinimumWidth(390)
        self._settings = QtCore.QSettings("BFX", "MayaFracture")
        self._build_ui()
        self._restore_settings()
        self._connect_signals()
        self._update_backend_controls()
        self._timer = QtCore.QTimer(self)
        self._timer.setInterval(1250)
        self._timer.timeout.connect(self.refresh_status)
        if start_timer:
            self._timer.start()
        self.refresh_status()

    def _spin(self, value: int, minimum: int = 1, maximum: int = 256) -> QtWidgets.QSpinBox:
        widget = QtWidgets.QSpinBox()
        widget.setRange(minimum, maximum)
        widget.setValue(value)
        return widget

    def _double(
        self,
        value: float,
        minimum: float = 0.0,
        maximum: float = 10000.0,
        decimals: int = 3,
    ) -> QtWidgets.QDoubleSpinBox:
        widget = QtWidgets.QDoubleSpinBox()
        widget.setRange(minimum, maximum)
        widget.setDecimals(decimals)
        widget.setValue(value)
        widget.setSingleStep(0.05)
        return widget

    def _build_ui(self) -> None:
        root = QtWidgets.QVBoxLayout(self)
        root.setContentsMargins(8, 8, 8, 8)
        root.setSpacing(6)

        header = QtWidgets.QHBoxLayout()
        self.state_label = QtWidgets.QLabel("BFX loading…")
        self.state_label.setStyleSheet("font-weight: 600; padding: 4px;")
        self.refresh_button = QtWidgets.QToolButton()
        self.refresh_button.setText("Refresh")
        header.addWidget(self.state_label, 1)
        header.addWidget(self.refresh_button)
        root.addLayout(header)

        preset_row = QtWidgets.QHBoxLayout()
        preset_row.addWidget(QtWidgets.QLabel("Workflow preset"))
        self.preset = QtWidgets.QComboBox()
        self.preset.addItems(PRESETS.keys())
        self.apply_preset_button = QtWidgets.QPushButton("Apply")
        preset_row.addWidget(self.preset, 1)
        preset_row.addWidget(self.apply_preset_button)
        root.addLayout(preset_row)

        self.tabs = QtWidgets.QTabWidget()
        root.addWidget(self.tabs, 1)
        self._build_prepare_tab()
        self._build_fracture_tab()
        self._build_physics_tab()
        self._build_session_tab()

        action_row = QtWidgets.QHBoxLayout()
        self.prepare_arm_button = QtWidgets.QPushButton("Prepare Selection + Arm")
        self.prepare_arm_button.setDefault(True)
        self.arm_button = QtWidgets.QPushButton("Arm Click Tool")
        action_row.addWidget(self.prepare_arm_button, 2)
        action_row.addWidget(self.arm_button, 1)
        root.addLayout(action_row)

        self.progress = QtWidgets.QProgressBar()
        self.progress.setRange(0, 1)
        self.progress.setValue(1)
        self.progress.setTextVisible(False)
        self.progress.hide()
        root.addWidget(self.progress)

    def _build_prepare_tab(self) -> None:
        page = QtWidgets.QWidget()
        form = QtWidgets.QFormLayout(page)
        self.pattern = QtWidgets.QComboBox()
        self.pattern.addItems(("grid", "voronoi", "radial", "slice"))
        form.addRow("Pattern", self.pattern)

        self.proxy_backend = QtWidgets.QComboBox()
        self.proxy_backend.addItem("Realtime mesh occupancy", "occupancy")
        self.proxy_backend.addItem("CoACD (advanced/legacy collision)", "coacd")
        self.proxy_backend.setToolTip(
            "Manifold controls visible fracture geometry. Maya Bullet uses fast convex "
            "hulls; CoACD is currently reserved for advanced legacy collision workflows."
        )
        self.proxy_backend.addItem("Bounds only (debug)", "bounds")
        form.addRow("Collision proxy backend", self.proxy_backend)

        cells = QtWidgets.QHBoxLayout()
        self.cells_x, self.cells_y, self.cells_z = self._spin(3), self._spin(2), self._spin(2)
        for widget in (self.cells_x, self.cells_y, self.cells_z):
            cells.addWidget(widget)
        form.addRow("Pattern cells X/Y/Z", cells)

        proxies = QtWidgets.QHBoxLayout()
        self.proxy_x, self.proxy_y, self.proxy_z = self._spin(4), self._spin(4), self._spin(4)
        for widget in (self.proxy_x, self.proxy_y, self.proxy_z):
            proxies.addWidget(widget)
        form.addRow("Proxy resolution X/Y/Z", proxies)

        self.mesh_occupancy = QtWidgets.QCheckBox("Triangle-aware occupied cells")
        self.mesh_occupancy.setChecked(True)
        form.addRow("Mesh fitting", self.mesh_occupancy)

        coacd_status_row = QtWidgets.QHBoxLayout()
        self.coacd_status_label = QtWidgets.QLabel("Checking CoACD...")
        self.install_coacd_button = QtWidgets.QPushButton("Install CoACD")
        coacd_status_row.addWidget(self.coacd_status_label, 1)
        coacd_status_row.addWidget(self.install_coacd_button)
        form.addRow("Quality backend", coacd_status_row)
        self.coacd_threshold = self._double(0.05, 0.01, 1.0, 3)
        self.coacd_max_hulls = self._spin(32, 0, 512)
        self.coacd_preprocess_mode = QtWidgets.QComboBox()
        self.coacd_preprocess_mode.addItems(("auto", "on", "off"))
        self.coacd_preprocess_resolution = self._spin(50, 20, 100)
        form.addRow("CoACD concavity threshold", self.coacd_threshold)
        form.addRow("CoACD maximum hulls (0 unlimited)", self.coacd_max_hulls)
        form.addRow("CoACD manifold preprocess", self.coacd_preprocess_mode)
        form.addRow("CoACD preprocess resolution", self.coacd_preprocess_resolution)
        self.sites = self._spin(12, 1, 512)
        self.sectors = self._spin(12, 2, 512)
        self.slice_angle = self._double(35.0, -360.0, 360.0)
        self.seed = self._spin(1, 0, 1000000)
        form.addRow("Voronoi sites", self.sites)
        form.addRow("Radial sectors", self.sectors)
        form.addRow("Slice angle", self.slice_angle)
        form.addRow("Random seed", self.seed)

        preview_row = QtWidgets.QHBoxLayout()
        self.preview_pattern_button = QtWidgets.QPushButton("Preview Pattern")
        self.preview_proxies_button = QtWidgets.QPushButton("Preview Proxies")
        preview_row.addWidget(self.preview_pattern_button)
        preview_row.addWidget(self.preview_proxies_button)
        form.addRow(preview_row)
        self.tabs.addTab(page, "Prepare")

    def _build_fracture_tab(self) -> None:
        page = QtWidgets.QWidget()
        form = QtWidgets.QFormLayout(page)
        self.radius = self._double(0.5, 0.0, 10000.0)
        self.max_pieces = self._spin(64, 0, 10000)
        self.density = self._double(1.0, 0.0, 100000.0)
        self.explode = self._double(0.003, 0.0, 1000.0, 4)
        form.addRow("Impact radius", self.radius)
        form.addRow("Maximum pieces (0 unlimited)", self.max_pieces)
        form.addRow("Density", self.density)
        form.addRow("Initial shard separation", self.explode)
        self.align_surface = QtWidgets.QCheckBox("Align pattern to clicked face")
        self.align_surface.setChecked(True)
        self.welded_visuals = QtWidgets.QCheckBox("Welded source-surface shards")
        self.welded_visuals.setChecked(True)
        self.display_materials = QtWidgets.QCheckBox("Exterior/interior materials")
        self.display_materials.setChecked(True)
        self.impact_marker = QtWidgets.QCheckBox("Show impact-radius marker")
        self.impact_marker.setChecked(True)
        self.hide_source = QtWidgets.QCheckBox("Replace/hide fractured source")
        self.hide_source.setChecked(True)
        self.eager_recursive = QtWidgets.QCheckBox("Eagerly prepare validated visual shards")
        self.eager_recursive.setToolTip(
            "Only closed source-surface shards are recursively prepared; proxy-only "
            "remainders are skipped to prevent voxel or collision-mesh degradation."
        )
        self.retire_dynamics = QtWidgets.QCheckBox("Retire replaced rigid body")
        self.retire_dynamics.setChecked(True)
        for widget in (
            self.align_surface,
            self.welded_visuals,
            self.display_materials,
            self.impact_marker,
            self.hide_source,
            self.eager_recursive,
            self.retire_dynamics,
        ):
            form.addRow(widget)
        self.tabs.addTab(page, "Fracture")

    def _build_physics_tab(self) -> None:
        page = QtWidgets.QWidget()
        form = QtWidgets.QFormLayout(page)
        self.rigid_bodies = QtWidgets.QCheckBox("Create active rigid bodies")
        self.rigid_bodies.setChecked(True)
        self.physics_backend = QtWidgets.QComboBox()
        self.physics_backend.addItem("Maya Bullet (recommended)", "bullet")
        self.physics_backend.addItem("Legacy Maya rigid body", "legacy")
        self.ground = QtWidgets.QCheckBox("Create passive ground")
        self.ground.setChecked(True)
        self.gravity = QtWidgets.QCheckBox("Connect gravity")
        self.gravity.setChecked(True)
        form.addRow("Physics engine", self.physics_backend)
        form.addRow(self.rigid_bodies)
        form.addRow(self.ground)
        form.addRow(self.gravity)
        self.ground_size = self._double(20.0, 0.0, 100000.0)
        self.ground_y = self._double(0.0, -100000.0, 100000.0)
        self.gravity_magnitude = self._double(9.8, 0.0, 10000.0)
        self.impulse = self._double(0.0, 0.0, 10000.0)
        self.upward_bias = self._double(0.15, -1000.0, 1000.0)
        self.friction = self._double(0.5, 0.0, 1.0)
        self.bounciness = self._double(0.05, 0.0, 1.0)
        self.playback_start = self._double(1.0, -100000.0, 100000.0)
        self.playback_end = self._double(120.0, -100000.0, 100000.0)
        self.solver_step = self._double(0.01, 0.001, 1.0, 4)
        self.collision_tolerance = self._double(0.003, 0.0001, 100.0, 4)
        for label, widget in (
            ("Ground size", self.ground_size),
            ("Ground height", self.ground_y),
            ("Gravity", self.gravity_magnitude),
            ("Impact impulse", self.impulse),
            ("Upward bias", self.upward_bias),
            ("Friction", self.friction),
            ("Bounciness", self.bounciness),
            ("Playback start", self.playback_start),
            ("Playback end", self.playback_end),
            ("Solver step", self.solver_step),
            ("Collision tolerance", self.collision_tolerance),
        ):
            form.addRow(label, widget)
        self.apply_physics_button = QtWidgets.QPushButton("Apply To Live Session")
        form.addRow(self.apply_physics_button)
        self.tabs.addTab(page, "Physics")

    def _build_session_tab(self) -> None:
        page = QtWidgets.QWidget()
        layout = QtWidgets.QVBoxLayout(page)
        self.session_text = QtWidgets.QPlainTextEdit()
        self.session_text.setReadOnly(True)
        self.session_text.setMinimumHeight(190)
        layout.addWidget(self.session_text)
        buttons = QtWidgets.QGridLayout()
        self.select_active_button = QtWidgets.QPushButton("Select Active")
        self.select_last_button = QtWidgets.QPushButton("Select Last Fracture")
        self.reset_button = QtWidgets.QPushButton("Reset Playback")
        self.advance_button = QtWidgets.QPushButton("Advance Playback")
        self.clear_button = QtWidgets.QPushButton("Clear Generated Session")
        buttons.addWidget(self.select_active_button, 0, 0)
        buttons.addWidget(self.select_last_button, 0, 1)
        buttons.addWidget(self.reset_button, 1, 0)
        buttons.addWidget(self.advance_button, 1, 1)
        buttons.addWidget(self.clear_button, 2, 0, 1, 2)
        layout.addLayout(buttons)
        self.tabs.addTab(page, "Session")

    def _connect_signals(self) -> None:
        self.refresh_button.clicked.connect(self.refresh_status)
        self.apply_preset_button.clicked.connect(lambda: self.apply_preset())
        self.prepare_arm_button.clicked.connect(self.prepare_and_arm)
        self.arm_button.clicked.connect(self.arm_tool)
        self.apply_physics_button.clicked.connect(self.apply_physics)
        self.preview_pattern_button.clicked.connect(lambda: self._run(self.preview_pattern))
        self.preview_proxies_button.clicked.connect(lambda: self._run(self.preview_proxies))
        self.install_coacd_button.clicked.connect(self.install_coacd)
        self.proxy_backend.currentIndexChanged.connect(self._update_backend_controls)
        self.select_active_button.clicked.connect(bfx_interactive.select_active_fracture_pieces)
        self.select_last_button.clicked.connect(bfx_interactive.select_last_fracture_pieces)
        self.reset_button.clicked.connect(lambda: self._run(bfx_interactive.reset_fracture_session_playback))
        self.advance_button.clicked.connect(lambda: self._run(bfx_interactive.advance_fracture_session_playback))
        self.clear_button.clicked.connect(self.clear_session)
        for widget in self._persistent_widgets().values():
            if isinstance(widget, QtWidgets.QComboBox):
                widget.currentIndexChanged.connect(self._save_settings)
            elif isinstance(widget, QtWidgets.QCheckBox):
                widget.stateChanged.connect(self._save_settings)
            else:
                widget.valueChanged.connect(self._save_settings)
        self.preset.currentIndexChanged.connect(self._save_settings)

    def apply_preset(self, notify: bool = True) -> None:
        values = PRESETS[str(self.preset.currentText())]
        backend_index = self.proxy_backend.findData(values["backend"])
        if backend_index >= 0:
            self.proxy_backend.setCurrentIndex(backend_index)
        physics_index = self.physics_backend.findData(values["physics"])
        if physics_index >= 0:
            self.physics_backend.setCurrentIndex(physics_index)
        self.pattern.setCurrentText(values["pattern"])
        for widget, value in zip((self.cells_x, self.cells_y, self.cells_z), values["cells"]):
            widget.setValue(value)
        for widget, value in zip((self.proxy_x, self.proxy_y, self.proxy_z), values["proxies"]):
            widget.setValue(value)
        self.sites.setValue(values["sites"])
        self.sectors.setValue(values["sectors"])
        self.mesh_occupancy.setChecked(values["mesh_occupancy"])
        self.radius.setValue(values["radius"])
        self.max_pieces.setValue(values["max_pieces"])
        self.welded_visuals.setChecked(values["visuals"])
        self.impulse.setValue(values["impulse"])
        self.solver_step.setValue(values["solver_step"])
        self.collision_tolerance.setValue(values["collision_tolerance"])
        self.explode.setValue(values["explode"])
        self.upward_bias.setValue(values["upward_bias"])
        self.bounciness.setValue(values["bounciness"])
        self._update_backend_controls()
        self._save_settings()
        if notify:
            self._show_message("Applied %s preset." % self.preset.currentText())

    def _prepare_values(self) -> Dict[str, Any]:
        return {
            "proxy_backend": str(self.proxy_backend.currentData()),
            "pattern": self.pattern.currentText(),
            "cells_x": self.cells_x.value(),
            "cells_y": self.cells_y.value(),
            "cells_z": self.cells_z.value(),
            "proxy_x": self.proxy_x.value(),
            "proxy_y": self.proxy_y.value(),
            "proxy_z": self.proxy_z.value(),
            "sites": self.sites.value(),
            "sectors": self.sectors.value(),
            "slice_angle": self.slice_angle.value(),
            "seed": self.seed.value(),
            "mesh_occupancy": self.mesh_occupancy.isChecked(),
            "coacd_threshold": self.coacd_threshold.value(),
            "coacd_max_hulls": self.coacd_max_hulls.value(),
            "coacd_preprocess_mode": self.coacd_preprocess_mode.currentText(),
            "coacd_preprocess_resolution": self.coacd_preprocess_resolution.value(),
        }

    def _runtime_values(self) -> Dict[str, Any]:
        return {
            "radius": self.radius.value(),
            "rigid_bodies": self.rigid_bodies.isChecked(),
            "physics_backend": str(self.physics_backend.currentData()),
            "density": self.density.value(),
            "hide_source": self.hide_source.isChecked(),
            "explode": self.explode.value(),
            "max_pieces": self.max_pieces.value(),
            "create_ground": self.ground.isChecked(),
            "ground_size": self.ground_size.value(),
            "ground_y": self.ground_y.value(),
            "gravity": self.gravity.isChecked(),
            "gravity_magnitude": self.gravity_magnitude.value(),
            "impulse_strength": self.impulse.value(),
            "upward_bias": self.upward_bias.value(),
            "friction": self.friction.value(),
            "bounciness": self.bounciness.value(),
            "playback_start": self.playback_start.value(),
            "playback_end": self.playback_end.value(),
            "solver_step_size": self.solver_step.value(),
            "collision_tolerance": self.collision_tolerance.value(),
            "align_to_surface": self.align_surface.isChecked(),
            "display_materials": self.display_materials.isChecked(),
            "source_patch_visuals": self.welded_visuals.isChecked(),
            "show_impact_marker": self.impact_marker.isChecked(),
            "auto_prepare_pieces": self.eager_recursive.isChecked(),
            "retire_source_dynamics": self.retire_dynamics.isChecked(),
        }

    def _context_values(self) -> Dict[str, Any]:
        result = self._runtime_values()
        prepare = self._prepare_values()
        result.update({
            "prepare_pattern": prepare["pattern"],
            "prepare_cells_x": prepare["cells_x"],
            "prepare_cells_y": prepare["cells_y"],
            "prepare_cells_z": prepare["cells_z"],
            "prepare_proxy_x": prepare["proxy_x"],
            "prepare_proxy_y": prepare["proxy_y"],
            "prepare_proxy_z": prepare["proxy_z"],
            "prepare_sites": prepare["sites"],
            "prepare_sectors": prepare["sectors"],
            "prepare_slice_angle": prepare["slice_angle"],
            "prepare_seed": prepare["seed"],
            "prepare_mesh_occupancy": prepare["mesh_occupancy"],
            "prepare_proxy_backend": prepare["proxy_backend"],
            "prepare_coacd_threshold": prepare["coacd_threshold"],
            "prepare_coacd_max_hulls": prepare["coacd_max_hulls"],
            "prepare_coacd_preprocess_mode": prepare["coacd_preprocess_mode"],
            "prepare_coacd_preprocess_resolution": prepare["coacd_preprocess_resolution"],
        })
        return result

    def _set_busy(self, busy: bool) -> None:
        self.progress.setVisible(busy)
        self.progress.setRange(0, 0 if busy else 1)
        self.setEnabled(not busy)
        QtWidgets.QApplication.processEvents()

    def _run(self, callback, *args, **kwargs):
        try:
            self._set_busy(True)
            return callback(*args, **kwargs)
        except Exception as exc:
            self._show_error(str(exc))
            return None
        finally:
            self._set_busy(False)
            self.refresh_status()

    def prepare_and_arm(self) -> None:
        fracture_set = bfx_interactive.ensure_fracture_set()
        values = self._prepare_values()
        runtime = self._runtime_values()
        values.update({
            "progress": self._progress_message,
            "radius": runtime["radius"],
            "density": runtime["density"],
            "create_ground": runtime["create_ground"],
            "ground_size": runtime["ground_size"],
            "ground_y": runtime["ground_y"],
            "gravity": runtime["gravity"],
            "gravity_magnitude": runtime["gravity_magnitude"],
            "playback_start": runtime["playback_start"],
            "playback_end": runtime["playback_end"],
            "solver_step_size": runtime["solver_step_size"],
            "collision_tolerance": runtime["collision_tolerance"],
            "impulse_strength": runtime["impulse_strength"],
            "upward_bias": runtime["upward_bias"],
            "align_to_surface": runtime["align_to_surface"],
            "friction": runtime["friction"],
            "bounciness": runtime["bounciness"],
            "max_pieces": runtime["max_pieces"],
            "display_materials": runtime["display_materials"],
            "source_patch_visuals": runtime["source_patch_visuals"],
            "show_impact_marker": runtime["show_impact_marker"],
            "retire_source_dynamics": runtime["retire_source_dynamics"],
        })
        asset = self._run(
            bfx_interactive.prepare_selection_for_click,
            fracture_set=fracture_set,
            **values,
        )
        if asset:
            self._run(
                bfx_interactive.activate_click_context,
                fracture_set=fracture_set,
                **self._context_values(),
            )

    def _progress_message(self, message: str) -> None:
        self.state_label.setText(message)
        QtWidgets.QApplication.processEvents()

    def _update_backend_controls(self) -> None:
        backend = str(self.proxy_backend.currentData())
        occupancy = backend == "occupancy"
        coacd_selected = backend == "coacd"
        self.mesh_occupancy.setEnabled(occupancy)
        for widget in (
            self.coacd_threshold,
            self.coacd_max_hulls,
            self.coacd_preprocess_mode,
            self.coacd_preprocess_resolution,
        ):
            widget.setEnabled(coacd_selected)
        try:
            import bfx_coacd

            status = bfx_coacd.dependency_status()
            if status["available"]:
                self.coacd_status_label.setText(
                    "Ready (CoACD %s)" % status["coacd_version"]
                )
                self.install_coacd_button.setText("Update CoACD")
            else:
                self.coacd_status_label.setText("Not installed")
                self.install_coacd_button.setText("Install CoACD")
        except Exception as exc:
            self.coacd_status_label.setText("Unavailable: %s" % exc)

    def install_coacd(self) -> None:
        import bfx_coacd

        answer = QtWidgets.QMessageBox.question(
            self,
            "Install CoACD",
            "Install CoACD %s and NumPy into the BFX Maya user folder?\n\n%s"
            % (bfx_coacd.COACD_VERSION, bfx_coacd.vendor_directory()),
        )
        if answer != QtWidgets.QMessageBox.StandardButton.Yes:
            return
        status = self._run(bfx_coacd.install_dependencies)
        self._update_backend_controls()
        if status:
            self._show_message("CoACD %s is ready." % status["coacd_version"])

    def arm_tool(self) -> None:
        self._run(
            bfx_interactive.activate_click_context,
            fracture_set=bfx_interactive.ensure_fracture_set(),
            **self._context_values(),
        )

    def apply_physics(self) -> None:
        self._run(
            bfx_interactive.apply_runtime_scene_settings,
            fracture_set=bfx_interactive.ensure_fracture_set(),
            create_ground=self.ground.isChecked(),
            ground_size=self.ground_size.value(),
            ground_y=self.ground_y.value(),
            gravity=self.gravity.isChecked(),
            gravity_magnitude=self.gravity_magnitude.value(),
            playback_start=self.playback_start.value(),
            playback_end=self.playback_end.value(),
            solver_step_size=self.solver_step.value(),
            collision_tolerance=self.collision_tolerance.value(),
            friction=self.friction.value(),
            bounciness=self.bounciness.value(),
            physics_backend=str(self.physics_backend.currentData()),
        )

    def preview_pattern(self) -> None:
        bfx_interactive.preview_asset_pattern(
            fracture_set=bfx_interactive.ensure_fracture_set(),
            limit=64,
        )

    def preview_proxies(self) -> None:
        bfx_interactive.preview_asset_proxies(
            fracture_set=bfx_interactive.ensure_fracture_set(),
            limit=128,
        )

    def clear_session(self) -> None:
        answer = QtWidgets.QMessageBox.question(
            self,
            "Clear BFX Session",
            "Delete generated fracture assets, pieces, previews, impacts, and physics helpers?",
        )
        if answer == QtWidgets.QMessageBox.StandardButton.Yes:
            self._run(bfx_interactive.delete_fracture_set_nodes, delete_physics_helpers=True)

    def refresh_status(self) -> None:
        try:
            sets = bfx_interactive.fracture_sets()
            if not sets:
                self.state_label.setText("Ready — select a mesh to begin")
                self.session_text.setPlainText("No BFX fracture session in this scene.")
                return
            summary = bfx_interactive.fracture_set_summary(sets[-1])
            active = len(summary["active_pieces"])
            retired = len(summary["retired_pieces"])
            warnings = list(summary["warnings"])
            self.state_label.setText(
                "Armed • %d active • %d retired • %d warning%s"
                % (active, retired, len(warnings), "" if len(warnings) == 1 else "s")
            )
            lines = [
                "Session: %s" % summary["fracture_set"],
                "Assets: %d    Fractures: %d" % (len(summary["assets"]), len(summary["fractures"])),
                "Pieces: %d active / %d retired" % (active, retired),
                "Visual shards: %d    Interior visuals: %d"
                % (len(summary["source_patches"]), len(summary["interior_visuals"])),
                "Physics helpers: %d" % len(summary["physics_helpers"]),
            ]
            if summary["last_fracture"]:
                lines.append("Last fracture: %s" % summary["last_fracture"])
            if warnings:
                lines.append("\nWarnings:")
                lines.extend("• " + warning for warning in warnings[:12])
            else:
                lines.append("\nSession validation: OK")
            self.session_text.setPlainText("\n".join(lines))
        except Exception as exc:
            self.state_label.setText("Status unavailable")
            self.session_text.setPlainText(str(exc))

    def _show_message(self, message: str) -> None:
        self.state_label.setText(message)
        try:
            cmds.inViewMessage(assistMessage=message, position="topCenter", fade=True)
        except RuntimeError:
            pass

    def _show_error(self, message: str) -> None:
        self.state_label.setText("Error — " + message)
        QtWidgets.QMessageBox.critical(self, "BFX Fracture", message)

    def _restore_settings(self) -> None:
        preset = str(self._settings.value("preset", "Realtime"))
        index = self.preset.findText(preset)
        if index >= 0:
            self.preset.setCurrentIndex(index)
        stored_version = self._settings.value("settings_version", 0, type=int)
        if (
            not self._settings.value("initialized", False, type=bool)
            or stored_version != SETTINGS_VERSION
        ):
            self.preset.setCurrentText("Realtime")
            self.apply_preset(notify=False)
            return
        for key, widget in self._persistent_widgets().items():
            setting_key = "controls/" + key
            if isinstance(widget, QtWidgets.QComboBox):
                value = str(self._settings.value(setting_key, widget.currentText()))
                found = widget.findText(value)
                if found >= 0:
                    widget.setCurrentIndex(found)
            elif isinstance(widget, QtWidgets.QCheckBox):
                widget.setChecked(self._settings.value(setting_key, widget.isChecked(), type=bool))
            elif isinstance(widget, QtWidgets.QSpinBox):
                widget.setValue(self._settings.value(setting_key, widget.value(), type=int))
            elif isinstance(widget, QtWidgets.QDoubleSpinBox):
                widget.setValue(self._settings.value(setting_key, widget.value(), type=float))

    def _persistent_widgets(self) -> Dict[str, QtWidgets.QWidget]:
        return {
            "pattern": self.pattern,
            "proxy_backend": self.proxy_backend,
            "cells_x": self.cells_x,
            "cells_y": self.cells_y,
            "cells_z": self.cells_z,
            "proxy_x": self.proxy_x,
            "proxy_y": self.proxy_y,
            "proxy_z": self.proxy_z,
            "mesh_occupancy": self.mesh_occupancy,
            "coacd_threshold": self.coacd_threshold,
            "coacd_max_hulls": self.coacd_max_hulls,
            "coacd_preprocess_mode": self.coacd_preprocess_mode,
            "coacd_preprocess_resolution": self.coacd_preprocess_resolution,
            "sites": self.sites,
            "sectors": self.sectors,
            "slice_angle": self.slice_angle,
            "seed": self.seed,
            "radius": self.radius,
            "max_pieces": self.max_pieces,
            "density": self.density,
            "explode": self.explode,
            "align_surface": self.align_surface,
            "welded_visuals": self.welded_visuals,
            "display_materials": self.display_materials,
            "impact_marker": self.impact_marker,
            "hide_source": self.hide_source,
            "eager_recursive": self.eager_recursive,
            "retire_dynamics": self.retire_dynamics,
            "rigid_bodies": self.rigid_bodies,
            "physics_backend": self.physics_backend,
            "ground": self.ground,
            "gravity_enabled": self.gravity,
            "ground_size": self.ground_size,
            "ground_y": self.ground_y,
            "gravity_magnitude": self.gravity_magnitude,
            "impulse": self.impulse,
            "upward_bias": self.upward_bias,
            "friction": self.friction,
            "bounciness": self.bounciness,
            "playback_start": self.playback_start,
            "playback_end": self.playback_end,
            "solver_step": self.solver_step,
            "collision_tolerance": self.collision_tolerance,
        }

    def _save_settings(self, *_args) -> None:
        self._settings.setValue("initialized", True)
        self._settings.setValue("settings_version", SETTINGS_VERSION)
        self._settings.setValue("preset", self.preset.currentText())
        for key, widget in self._persistent_widgets().items():
            if isinstance(widget, QtWidgets.QComboBox):
                value = widget.currentText()
            elif isinstance(widget, QtWidgets.QCheckBox):
                value = widget.isChecked()
            else:
                value = widget.value()
            self._settings.setValue("controls/" + key, value)

    def closeEvent(self, event) -> None:  # noqa: N802 - Qt API name
        self._save_settings()
        self._timer.stop()
        super().closeEvent(event)


class BfxFracturePanel(MayaQWidgetDockableMixin, BfxFractureWidget):
    """Maya dockable wrapper around the independently testable panel widget."""


def show() -> str:
    """Show the singleton dockable BFX Qt panel and return its object name."""

    global _WINDOW
    bfx_interactive.load_plugin()
    if _WINDOW is not None:
        try:
            _WINDOW.close()
            _WINDOW.deleteLater()
        except RuntimeError:
            pass
    if cmds.workspaceControl(WORKSPACE_CONTROL, exists=True):
        cmds.deleteUI(WORKSPACE_CONTROL)
    _WINDOW = BfxFracturePanel()
    _WINDOW.show(dockable=True, area="right", floating=False, retain=False)
    _WINDOW.raise_()
    return PANEL_OBJECT_NAME


__all__ = [
    "BfxFracturePanel",
    "BfxFractureWidget",
    "PANEL_OBJECT_NAME",
    "PRESETS",
    "WORKSPACE_CONTROL",
    "show",
]
