"""Interactive helpers for the BFX remake Maya plugin.

This module intentionally stays thin: the C++ plugin owns fracture work, while
Python handles Maya UI/context glue and converts viewport clicks to impact
positions.
"""

from __future__ import annotations

from dataclasses import dataclass
import os
from typing import Any, Dict, List, Optional, Sequence, Tuple

import maya.cmds as cmds


PLUGIN_NAME = "BFXMaya"
DEFAULT_CONTEXT = "bfxClickFractureContext"
DEFAULT_MENU = "BFXPluginMenu"
WINDOW_NAME = "bfxInteractiveWindow"
DEFAULT_GROUND = "bfxGround"
DEFAULT_GRAVITY = "bfxGravity"
DEFAULT_SHELF = "BFX"

_CONTEXT_OPTIONS: Dict[str, "ClickFractureOptions"] = {}
_NATIVE_CONTEXT_NAME = ""
_CONTEXT_BUSY = False


@dataclass
class ClickFractureOptions:
    fracture_set: Optional[str] = None
    asset: Optional[str] = None
    pattern_index: int = 0
    radius: float = 0.5
    rigid_bodies: bool = True
    physics_backend: str = "bullet"
    density: float = 1.0
    hide_source: bool = True
    explode: float = 0.003
    max_pieces: int = 64
    # Viewport impacts should not leave the fracture hierarchy selected: Maya's
    # green selection highlight obscures exterior/interior materials and makes
    # otherwise normal shards look like debug geometry.
    select_result: bool = False
    create_ground: bool = True
    ground_name: str = DEFAULT_GROUND
    ground_size: float = 20.0
    ground_y: float = 0.0
    gravity: bool = True
    gravity_name: str = DEFAULT_GRAVITY
    gravity_magnitude: float = 9.8
    setup_playback: bool = True
    playback_start: float = 1.0
    playback_end: float = 120.0
    reset_to_start: bool = True
    solver_step_size: float = 0.01
    collision_tolerance: float = 0.003
    impulse_strength: float = 0.0
    upward_bias: float = 0.15
    align_to_surface: bool = True
    bounciness: float = 0.05
    friction: float = 0.5
    display_materials: bool = True
    source_patches: bool = False
    source_patch_visuals: bool = True
    show_impact_marker: bool = True
    auto_prepare_pieces: bool = False
    retire_source_dynamics: bool = True
    prepare_pattern: str = "radial"
    prepare_cells_x: int = 3
    prepare_cells_y: int = 2
    prepare_cells_z: int = 2
    prepare_proxy_x: int = 3
    prepare_proxy_y: int = 3
    prepare_proxy_z: int = 3
    prepare_sites: int = 8
    prepare_sectors: int = 10
    prepare_slice_angle: float = 35.0
    prepare_seed: int = 1
    prepare_mesh_occupancy: bool = True
    prepare_proxy_backend: str = "occupancy"
    prepare_coacd_threshold: float = 0.05
    prepare_coacd_max_hulls: int = 32
    prepare_coacd_preprocess_mode: str = "auto"
    prepare_coacd_preprocess_resolution: int = 50


def load_plugin(path: Optional[str] = None) -> None:
    """Load BFXMaya if it is not already loaded."""

    if cmds.pluginInfo(PLUGIN_NAME, query=True, loaded=True):
        return
    if path:
        cmds.loadPlugin(path)
    else:
        cmds.loadPlugin(PLUGIN_NAME)


def module_directory() -> str:
    """Return the directory containing this module, normalized for Maya Python."""

    return os.path.dirname(os.path.abspath(__file__)).replace("\\", "/")


def _import_command_prefix(plugin_path: Optional[str] = None) -> str:
    script_dir = module_directory()
    command = (
        "import sys\n"
        "script_dir = r'%s'\n"
        "if script_dir not in sys.path:\n"
        "    sys.path.insert(0, script_dir)\n"
        "import bfx_interactive\n"
    ) % script_dir
    if plugin_path:
        command += "bfx_interactive.load_plugin(r'%s')\n" % plugin_path.replace("\\", "/")
    else:
        command += "bfx_interactive.load_plugin()\n"
    return command


def _as_list(value: Any) -> List[Any]:
    if value is None:
        return []
    if isinstance(value, (list, tuple)):
        return list(value)
    return [value]


def _node_type(node: str) -> str:
    try:
        return cmds.nodeType(node)
    except RuntimeError:
        return ""


def _set_attr_if_exists(node: str, attr: str, value: Any) -> None:
    if cmds.objExists(node) and cmds.attributeQuery(attr, node=node, exists=True):
        try:
            cmds.setAttr(node + "." + attr, value)
        except RuntimeError:
            pass


def _get_attr_if_exists(node: str, attr: str, fallback: Any = None) -> Any:
    if not cmds.objExists(node) or not cmds.attributeQuery(attr, node=node, exists=True):
        return fallback
    try:
        return cmds.getAttr(node + "." + attr)
    except RuntimeError:
        return fallback


def _add_bool_attr_if_missing(node: str, attr: str, value: bool) -> None:
    if not cmds.attributeQuery(attr, node=node, exists=True):
        cmds.addAttr(node, longName=attr, attributeType="bool", defaultValue=bool(value))
    cmds.setAttr(node + "." + attr, bool(value))


def _add_int_attr_if_missing(node: str, attr: str, value: int = 0) -> None:
    if not cmds.attributeQuery(attr, node=node, exists=True):
        cmds.addAttr(node, longName=attr, attributeType="long", defaultValue=int(value))
    cmds.setAttr(node + "." + attr, int(value))


def _add_double_attr_if_missing(node: str, attr: str, value: float = 0.0) -> None:
    if not cmds.attributeQuery(attr, node=node, exists=True):
        cmds.addAttr(node, longName=attr, attributeType="double", defaultValue=float(value))
    cmds.setAttr(node + "." + attr, float(value))


def _ensure_message_array_attr(node: str, attr: str) -> None:
    if not cmds.attributeQuery(attr, node=node, exists=True):
        cmds.addAttr(node, longName=attr, attributeType="message", multi=True, indexMatters=False)


def _message_nodes(node: str, attr: str) -> List[str]:
    if not cmds.objExists(node) or not cmds.attributeQuery(attr, node=node, exists=True):
        return []
    return [str(item) for item in (cmds.listConnections(node + "." + attr, source=True, destination=False) or [])]


def _source_message_plug(source: str) -> str:
    if cmds.attributeQuery("message", node=source, exists=True):
        return source + ".message"
    if not cmds.attributeQuery("bfxMessage", node=source, exists=True):
        cmds.addAttr(source, longName="bfxMessage", attributeType="message")
    return source + ".bfxMessage"


def _connect_message_once(source: str, destination: str, array_attr: str) -> None:
    if not cmds.objExists(source) or not cmds.objExists(destination):
        return
    _ensure_message_array_attr(destination, array_attr)
    if source in _message_nodes(destination, array_attr):
        return

    used = cmds.getAttr(destination + "." + array_attr, multiIndices=True) or []
    next_index = 0
    while next_index in used:
        next_index += 1
    cmds.connectAttr(_source_message_plug(source), "%s.%s[%d]" % (destination, array_attr, next_index), force=False)


def _shape_nodes(nodes: Sequence[str]) -> List[str]:
    shapes: List[str] = []
    for node in nodes:
        if not cmds.objExists(node):
            continue
        if _node_type(node) == "mesh":
            shapes.append(str(node))
            continue
        shapes.extend(str(shape) for shape in (cmds.listRelatives(node, shapes=True, fullPath=True, type="mesh") or []))
    return shapes


def ensure_lambert_material(name: str, color: Sequence[float]) -> Tuple[str, str]:
    """Create/reuse a lambert material and shading group."""

    material = name if cmds.objExists(name) else cmds.shadingNode("lambert", asShader=True, name=name)
    shading_group = material + "SG"
    if not cmds.objExists(shading_group):
        shading_group = cmds.sets(renderable=True, noSurfaceShader=True, empty=True, name=shading_group)
        cmds.connectAttr(material + ".outColor", shading_group + ".surfaceShader", force=True)
    cmds.setAttr(material + ".color", float(color[0]), float(color[1]), float(color[2]), type="double3")
    return material, shading_group


def assign_material(nodes: Sequence[str], material_name: str, color: Sequence[float]) -> str:
    """Assign a stable material to mesh shapes under the given nodes."""

    previous_selection = cmds.ls(selection=True) or []
    _, shading_group = ensure_lambert_material(material_name, color)
    try:
        shapes = _shape_nodes(nodes)
        if shapes:
            cmds.sets(shapes, edit=True, forceElement=shading_group)
        return shading_group
    finally:
        if previous_selection:
            cmds.select(previous_selection, replace=True)
        else:
            cmds.select(clear=True)


def _add_string_attr_if_missing(node: str, attr: str, value: str = "") -> None:
    if not cmds.attributeQuery(attr, node=node, exists=True):
        cmds.addAttr(node, longName=attr, dataType="string")
    cmds.setAttr(node + "." + attr, value, type="string")


def _shading_groups_for_node(node: str, include_default: bool = False) -> List[str]:
    groups: List[str] = []
    default_groups = {"initialShadingGroup", "initialParticleSE"}
    for shape in _shape_nodes([node]):
        for group in cmds.listConnections(shape, source=False, destination=True, type="shadingEngine") or []:
            group = str(group)
            if not include_default and group in default_groups:
                continue
            if group not in groups:
                groups.append(group)
    return groups


def source_exterior_shading_group(source: Optional[str]) -> str:
    """Return the first non-default source shading group usable for piece exteriors."""

    if not source or not cmds.objExists(source):
        return ""
    groups = _shading_groups_for_node(source, include_default=False)
    return groups[0] if groups else ""


def assign_exterior_material_from_source(pieces: Sequence[str], source: Optional[str]) -> str:
    """Assign source shading to generated piece exteriors when the source has a material."""

    shading_group = source_exterior_shading_group(source)
    if not shading_group:
        return ""
    previous_selection = cmds.ls(selection=True) or []
    try:
        fallback_shapes: List[str] = []
        exterior_components: List[str] = []
        for piece in pieces:
            if not cmds.objExists(piece):
                continue
            piece_components = _face_components_from_attr(piece, "bfxExteriorFaces")
            if piece_components:
                exterior_components.extend(piece_components)
            else:
                fallback_shapes.extend(_shape_nodes([piece]))
            _add_string_attr_if_missing(piece, "bfxExteriorMaterialSG", shading_group)
        if exterior_components:
            cmds.sets(exterior_components, edit=True, forceElement=shading_group)
        if fallback_shapes:
            cmds.sets(fallback_shapes, edit=True, forceElement=shading_group)
    finally:
        if previous_selection:
            cmds.select(previous_selection, replace=True)
        else:
            cmds.select(clear=True)
    return shading_group


def _face_indices_from_attr(node: str, attr: str) -> List[int]:
    if not cmds.objExists(node) or not cmds.attributeQuery(attr, node=node, exists=True):
        return []
    value = cmds.getAttr(node + "." + attr) or ""
    indices: List[int] = []
    for item in str(value).split():
        try:
            indices.append(int(item))
        except ValueError:
            pass
    return indices


def _face_components_from_attr(node: str, attr: str) -> List[str]:
    mesh_shapes = _shape_nodes([node])
    target = mesh_shapes[0] if mesh_shapes else node
    return ["%s.f[%d]" % (target, index) for index in _face_indices_from_attr(node, attr)]


def _assign_to_shading_group(items: Sequence[str], shading_group: str) -> None:
    if not items:
        return
    previous_selection = cmds.ls(selection=True) or []
    try:
        cmds.sets(list(items), edit=True, forceElement=shading_group)
    finally:
        if previous_selection:
            cmds.select(previous_selection, replace=True)
        else:
            cmds.select(clear=True)


def apply_fracture_face_materials(pieces: Sequence[str]) -> None:
    """Apply a separate display material to generated interior fracture faces."""

    _, interior_group = ensure_lambert_material("bfxInteriorMaterial", (0.95, 0.42, 0.12))
    interior_items: List[str] = []
    material_pieces: List[str] = []
    for piece in pieces:
        if not cmds.objExists(piece):
            continue
        interior_visuals = interior_visual_meshes_for_piece(piece)
        for interior_visual in interior_visuals:
            if bool(_get_attr_if_exists(interior_visual, "bfxCombinedVisualMesh", False)):
                interior_items.extend(_face_components_from_attr(interior_visual, "bfxInteriorFaces"))
            else:
                interior_items.append(interior_visual)
        components = _face_components_from_attr(piece, "bfxInteriorFaces")
        interior_items.extend(components)
        if interior_visuals or components:
            material_pieces.append(piece)
    try:
        _assign_to_shading_group(interior_items, interior_group)
        for piece in material_pieces:
            _add_string_attr_if_missing(piece, "bfxInteriorMaterialSG", interior_group)
    except RuntimeError:
        pass


def apply_display_materials(
    pieces: Sequence[str],
    source: Optional[str] = None,
    ground: Optional[str] = None,
) -> None:
    """Apply readable default materials for interactive fracture output."""

    if pieces:
        exterior_group = assign_exterior_material_from_source(pieces, source)
        if not exterior_group:
            exterior_group = assign_material(pieces, "bfxPieceMaterial", (0.42, 0.44, 0.46))
            for piece in pieces:
                if cmds.objExists(piece):
                    _add_string_attr_if_missing(piece, "bfxExteriorMaterialSG", exterior_group)
        apply_fracture_face_materials(pieces)
    if source and cmds.objExists(source):
        if not source_exterior_shading_group(source):
            assign_material([source], "bfxSourceMaterial", (0.45, 0.48, 0.52))
    if ground and cmds.objExists(ground):
        assign_material([ground], "bfxGroundMaterial", (0.18, 0.18, 0.18))


def create_impact_marker(
    point: Sequence[float],
    radius: float,
    name: str = "bfxImpactMarker#",
) -> str:
    """Create a visible marker showing the partial-fracture impact radius."""

    if len(point) < 3:
        raise ValueError("Impact marker point must contain x, y, z.")

    previous_selection = cmds.ls(selection=True) or []
    try:
        marker = cmds.polySphere(
            radius=max(float(radius), 0.01),
            subdivisionsX=24,
            subdivisionsY=12,
            name=name,
        )[0]
        cmds.move(float(point[0]), float(point[1]), float(point[2]), marker, absolute=True)
        _add_bool_attr_if_missing(marker, "bfxImpactMarker", True)
        _add_double_attr_if_missing(marker, "bfxImpactRadius", float(radius))
        _add_double_attr_if_missing(marker, "bfxImpactDiameter", float(radius) * 2.0)
        _add_double_attr_if_missing(marker, "bfxImpactX", float(point[0]))
        _add_double_attr_if_missing(marker, "bfxImpactY", float(point[1]))
        _add_double_attr_if_missing(marker, "bfxImpactZ", float(point[2]))
        _add_string_attr_if_missing(
            marker,
            "bfxImpactPosition",
            "%.6f %.6f %.6f" % (float(point[0]), float(point[1]), float(point[2])),
        )
        assign_material([marker], "bfxImpactMaterial", (1.0, 0.35, 0.05))
        return str(marker)
    finally:
        if previous_selection:
            cmds.select(previous_selection, replace=True)
        else:
            cmds.select(clear=True)


def selected_asset() -> str:
    """Return the selected bfxAsset node, or raise a RuntimeError."""

    selection = cmds.ls(selection=True, long=False) or []
    for node in selection:
        if _node_type(node) == "bfxAsset":
            return node

    for node in selection:
        connected = cmds.listConnections(node, type="bfxAsset") or []
        if connected:
            return _preferred_asset(connected)

    raise RuntimeError("Select a bfxAsset node, or a source mesh connected to one.")


def prepared_assets() -> List[str]:
    """Return all prepared BFX asset nodes in the current scene."""

    return [str(node) for node in (cmds.ls(type="bfxAsset") or [])]


def fracture_sets() -> List[str]:
    """Return BFX fracture-set nodes in the current scene."""

    result = []
    for node in cmds.ls(type="bfxFractureSet") or []:
        result.append(str(node))
    for node in cmds.ls(type="network") or []:
        if node not in result and cmds.attributeQuery("bfxFractureSet", node=node, exists=True):
            result.append(str(node))
    return result


def create_fracture_set(name: str = "bfxFractureSet#") -> str:
    """Create a scene node that tracks assets, fracture groups, and pieces."""

    previous_selection = cmds.ls(selection=True) or []
    try:
        fracture_set = cmds.createNode("bfxFractureSet", name=name)
    except RuntimeError:
        fracture_set = cmds.createNode("network", name=name)
    if previous_selection:
        cmds.select(previous_selection, replace=True)
    else:
        cmds.select(clear=True)
    _add_bool_attr_if_missing(fracture_set, "bfxFractureSet", True)
    _add_int_attr_if_missing(fracture_set, "bfxAssetCount", 0)
    _add_int_attr_if_missing(fracture_set, "bfxPieceCount", 0)
    _add_int_attr_if_missing(fracture_set, "bfxActivePieceCount", 0)
    _add_int_attr_if_missing(fracture_set, "bfxRetiredPieceCount", 0)
    _add_int_attr_if_missing(fracture_set, "bfxSourcePatchCount", 0)
    _add_int_attr_if_missing(fracture_set, "bfxInteriorVisualCount", 0)
    _add_int_attr_if_missing(fracture_set, "bfxFractureCount", 0)
    _add_int_attr_if_missing(fracture_set, "bfxImpactCount", 0)
    _add_int_attr_if_missing(fracture_set, "bfxPhysicsHelperCount", 0)
    _add_int_attr_if_missing(fracture_set, "bfxPreviewCount", 0)
    _add_bool_attr_if_missing(fracture_set, "bfxExpectRigidBodies", False)
    _add_bool_attr_if_missing(fracture_set, "bfxExpectGround", False)
    _add_bool_attr_if_missing(fracture_set, "bfxExpectGravity", False)
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeGroundSize", 0.0)
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeGroundY", 0.0)
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeGravityMagnitude", 0.0)
    _add_double_attr_if_missing(fracture_set, "bfxRuntimePlaybackStart", 1.0)
    _add_double_attr_if_missing(fracture_set, "bfxRuntimePlaybackEnd", 120.0)
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeSolverStepSize", 0.03)
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeCollisionTolerance", 0.02)
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeFriction", 0.5)
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeBounciness", 0.15)
    _add_string_attr_if_missing(fracture_set, "bfxLastFracture", "")
    _add_int_attr_if_missing(fracture_set, "bfxLastFracturePieceCount", 0)
    _add_double_attr_if_missing(fracture_set, "bfxLastFractureElapsedMs", 0.0)
    _ensure_message_array_attr(fracture_set, "bfxAssets")
    _ensure_message_array_attr(fracture_set, "bfxPieces")
    _ensure_message_array_attr(fracture_set, "bfxFractures")
    _ensure_message_array_attr(fracture_set, "bfxImpactMarkers")
    _ensure_message_array_attr(fracture_set, "bfxPhysicsHelpers")
    _ensure_message_array_attr(fracture_set, "bfxPreviews")
    return fracture_set


def set_fracture_set_physics_expectations(
    fracture_set: str,
    rigid_bodies: Optional[bool] = None,
    ground: Optional[bool] = None,
    gravity: Optional[bool] = None,
    accumulate: bool = True,
) -> None:
    """Record which playback helpers this session should validate."""

    fracture_set = ensure_fracture_set(fracture_set)
    updates = {
        "bfxExpectRigidBodies": rigid_bodies,
        "bfxExpectGround": ground,
        "bfxExpectGravity": gravity,
    }
    for attr, value in updates.items():
        if value is None:
            continue
        current = bool(_get_attr_if_exists(fracture_set, attr, False))
        desired = bool(value) or (current if accumulate else False)
        _add_bool_attr_if_missing(fracture_set, attr, desired)


def set_fracture_set_runtime_settings(
    fracture_set: str,
    ground_size: float = 20.0,
    ground_y: float = 0.0,
    gravity_magnitude: float = 9.8,
    playback_start: float = 1.0,
    playback_end: float = 120.0,
    solver_step_size: float = 0.03,
    collision_tolerance: float = 0.02,
    friction: float = 0.5,
    bounciness: float = 0.15,
) -> None:
    """Store the last applied runtime tuning values on the fracture set."""

    fracture_set = ensure_fracture_set(fracture_set)
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeGroundSize", float(ground_size))
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeGroundY", float(ground_y))
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeGravityMagnitude", float(gravity_magnitude))
    _add_double_attr_if_missing(fracture_set, "bfxRuntimePlaybackStart", float(playback_start))
    _add_double_attr_if_missing(fracture_set, "bfxRuntimePlaybackEnd", float(playback_end))
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeSolverStepSize", float(solver_step_size))
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeCollisionTolerance", float(collision_tolerance))
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeFriction", float(friction))
    _add_double_attr_if_missing(fracture_set, "bfxRuntimeBounciness", float(bounciness))


def ensure_fracture_set(fracture_set: Optional[str] = None) -> str:
    """Return an existing fracture set or create one."""

    if fracture_set and cmds.objExists(fracture_set):
        return fracture_set

    selection = cmds.ls(selection=True) or []
    for node in selection:
        if cmds.objExists(node) and cmds.attributeQuery("bfxFractureSet", node=node, exists=True):
            return str(node)

    existing = fracture_sets()
    if existing:
        return existing[0]
    return create_fracture_set()


def _update_fracture_set_counts(fracture_set: str) -> None:
    pieces = pieces_for_fracture_set(fracture_set)
    active_pieces = [piece for piece in pieces if _is_visible(piece)]
    retired_pieces = [piece for piece in pieces if not _is_visible(piece)]
    last_fracture = last_fracture_for_fracture_set(fracture_set)
    last_summary = fracture_group_summary(last_fracture) if last_fracture else {}
    last_impacts = impacts_for_fracture_group(last_fracture) if last_fracture else []
    last_impact_summary = impact_marker_summary(last_impacts[-1]) if last_impacts else {}
    _add_int_attr_if_missing(fracture_set, "bfxAssetCount", len(assets_for_fracture_set(fracture_set)))
    _add_int_attr_if_missing(fracture_set, "bfxPieceCount", len(pieces))
    _add_int_attr_if_missing(fracture_set, "bfxActivePieceCount", len(active_pieces))
    _add_int_attr_if_missing(fracture_set, "bfxRetiredPieceCount", len(retired_pieces))
    _add_int_attr_if_missing(fracture_set, "bfxSourcePatchCount", len(source_patch_debug_meshes_for_pieces(pieces)))
    _add_int_attr_if_missing(fracture_set, "bfxInteriorVisualCount", len(interior_visual_meshes_for_pieces(pieces)))
    _add_int_attr_if_missing(fracture_set, "bfxFractureCount", len(fractures_for_fracture_set(fracture_set)))
    _add_int_attr_if_missing(fracture_set, "bfxImpactCount", len(impacts_for_fracture_set(fracture_set)))
    _add_int_attr_if_missing(
        fracture_set,
        "bfxPhysicsHelperCount",
        len(physics_helpers_for_fracture_set(fracture_set)),
    )
    _add_int_attr_if_missing(fracture_set, "bfxPreviewCount", len(previews_for_fracture_set(fracture_set)))
    _add_string_attr_if_missing(fracture_set, "bfxLastFracture", last_fracture)
    _add_int_attr_if_missing(fracture_set, "bfxLastFracturePieceCount", int(last_summary.get("piece_count", 0) or 0))
    _add_double_attr_if_missing(
        fracture_set,
        "bfxLastFractureElapsedMs",
        float(last_summary.get("elapsed_ms", 0.0) or 0.0),
    )
    _add_string_attr_if_missing(fracture_set, "bfxLastImpactMarker", str(last_impact_summary.get("node", "") or ""))
    _add_double_attr_if_missing(
        fracture_set,
        "bfxLastImpactRadius",
        float(last_impact_summary.get("radius", 0.0) or 0.0),
    )
    last_position = last_impact_summary.get("position", (0.0, 0.0, 0.0)) or (0.0, 0.0, 0.0)
    _add_double_attr_if_missing(fracture_set, "bfxLastImpactX", float(last_position[0]))
    _add_double_attr_if_missing(fracture_set, "bfxLastImpactY", float(last_position[1]))
    _add_double_attr_if_missing(fracture_set, "bfxLastImpactZ", float(last_position[2]))


def refresh_fracture_set(fracture_set: str) -> Dict[str, List[str]]:
    """Refresh set counts and return currently tracked live nodes."""

    fracture_set = ensure_fracture_set(fracture_set)
    snapshot = {
        "assets": assets_for_fracture_set(fracture_set),
        "pieces": pieces_for_fracture_set(fracture_set),
        "fractures": fractures_for_fracture_set(fracture_set),
        "impacts": impacts_for_fracture_set(fracture_set),
        "physics_helpers": physics_helpers_for_fracture_set(fracture_set),
        "previews": previews_for_fracture_set(fracture_set),
    }
    snapshot["source_patches"] = source_patch_debug_meshes_for_pieces(snapshot["pieces"])
    snapshot["interior_visuals"] = interior_visual_meshes_for_pieces(snapshot["pieces"])
    _update_fracture_set_counts(fracture_set)
    return snapshot


def nodes_for_fracture_set(
    fracture_set: str,
    include_set: bool = False,
    include_assets: bool = True,
    include_pieces: bool = True,
    include_retired_pieces: bool = True,
    include_fractures: bool = True,
    include_impacts: bool = True,
    include_physics_helpers: bool = True,
    include_previews: bool = True,
    include_source_patches: bool = True,
) -> List[str]:
    """Return tracked scene nodes in stable order without duplicates."""

    fracture_set = ensure_fracture_set(fracture_set)
    nodes: List[str] = []
    if include_set:
        nodes.append(fracture_set)
    if include_assets:
        nodes.extend(assets_for_fracture_set(fracture_set))
    if include_pieces:
        pieces = (
            pieces_for_fracture_set(fracture_set)
            if include_retired_pieces
            else active_pieces_for_fracture_set(fracture_set)
        )
        nodes.extend(pieces)
        if include_source_patches:
            nodes.extend(source_patch_debug_meshes_for_pieces(pieces))
            nodes.extend(interior_visual_meshes_for_pieces(pieces))
    if include_fractures:
        nodes.extend(fractures_for_fracture_set(fracture_set))
    if include_impacts:
        nodes.extend(impacts_for_fracture_set(fracture_set))
    if include_physics_helpers:
        nodes.extend(physics_helpers_for_fracture_set(fracture_set))
    if include_previews:
        nodes.extend(previews_for_fracture_set(fracture_set))

    result: List[str] = []
    seen = set()
    for node in nodes:
        if cmds.objExists(node) and node not in seen:
            seen.add(node)
            result.append(node)
    return result


def select_fracture_set_nodes(
    fracture_set: Optional[str] = None,
    include_set: bool = True,
    include_assets: bool = True,
    include_pieces: bool = True,
    include_retired_pieces: bool = True,
    include_fractures: bool = True,
    include_impacts: bool = True,
    include_physics_helpers: bool = True,
    include_previews: bool = True,
    include_source_patches: bool = True,
) -> List[str]:
    """Select tracked nodes for inspection."""

    fracture_set = ensure_fracture_set(fracture_set)
    nodes = nodes_for_fracture_set(
        fracture_set,
        include_set=include_set,
        include_assets=include_assets,
        include_pieces=include_pieces,
        include_retired_pieces=include_retired_pieces,
        include_fractures=include_fractures,
        include_impacts=include_impacts,
        include_physics_helpers=include_physics_helpers,
        include_previews=include_previews,
        include_source_patches=include_source_patches,
    )
    if nodes:
        cmds.select(nodes, replace=True)
    else:
        cmds.select(clear=True)
    return nodes


def select_active_fracture_pieces(fracture_set: Optional[str] = None) -> List[str]:
    """Select only the live visible generated pieces in a fracture session."""

    fracture_set = ensure_fracture_set(fracture_set)
    pieces = active_pieces_for_fracture_set(fracture_set)
    if pieces:
        cmds.select(pieces, replace=True)
    else:
        cmds.select(clear=True)
    return pieces


def select_last_fracture_pieces(fracture_set: Optional[str] = None) -> List[str]:
    """Select generated pieces from the most recent tracked fracture."""

    pieces = pieces_for_last_fracture(fracture_set)
    if pieces:
        cmds.select(pieces, replace=True)
    else:
        cmds.select(clear=True)
    return pieces


def select_last_impact_markers(fracture_set: Optional[str] = None) -> List[str]:
    """Select impact markers from the most recent tracked fracture."""

    markers = impacts_for_last_fracture(fracture_set)
    if markers:
        cmds.select(markers, replace=True)
    else:
        cmds.select(clear=True)
    return markers


def delete_fracture_set_nodes(
    fracture_set: Optional[str] = None,
    delete_assets: bool = True,
    delete_pieces: bool = True,
    delete_fractures: bool = True,
    delete_impacts: bool = True,
    delete_previews: bool = True,
    delete_rigid_bodies: bool = True,
    delete_ground: bool = False,
    delete_gravity: bool = False,
    delete_physics_helpers: bool = False,
    delete_set: bool = False,
) -> List[str]:
    """Delete tracked output/session nodes and refresh or remove the set."""

    fracture_set = ensure_fracture_set(fracture_set)
    nodes = nodes_for_fracture_set(
        fracture_set,
        include_set=False,
        include_assets=delete_assets,
        include_pieces=delete_pieces,
        include_fractures=delete_fractures,
        include_impacts=delete_impacts,
        include_previews=delete_previews,
        include_physics_helpers=False,
    )
    rigid_bodies = rigid_bodies_for_nodes(nodes) if delete_rigid_bodies else []
    physics_helpers: List[str] = []
    if delete_physics_helpers:
        physics_helpers.extend(physics_helpers_for_fracture_set(fracture_set))
    if delete_ground and cmds.objExists(DEFAULT_GROUND):
        physics_helpers.append(DEFAULT_GROUND)
    if delete_gravity and cmds.objExists(DEFAULT_GRAVITY):
        physics_helpers.append(DEFAULT_GRAVITY)
    if delete_rigid_bodies and physics_helpers:
        rigid_bodies.extend(rigid_bodies_for_nodes(physics_helpers))

    delete_targets: List[str] = []
    seen = set()
    for node in list(rigid_bodies) + nodes + physics_helpers:
        if cmds.objExists(node) and node not in seen:
            seen.add(node)
            delete_targets.append(node)

    if delete_targets:
        cmds.delete(delete_targets)
    if delete_set and cmds.objExists(fracture_set):
        cmds.delete(fracture_set)
    elif cmds.objExists(fracture_set):
        _update_fracture_set_counts(fracture_set)
    return delete_targets


def add_assets_to_fracture_set(fracture_set: str, assets: Sequence[str]) -> None:
    fracture_set = ensure_fracture_set(fracture_set)
    for asset in assets:
        if cmds.objExists(asset):
            _connect_message_once(asset, fracture_set, "bfxAssets")
    _update_fracture_set_counts(fracture_set)


def add_pieces_to_fracture_set(fracture_set: str, pieces: Sequence[str]) -> None:
    fracture_set = ensure_fracture_set(fracture_set)
    for piece in pieces:
        if cmds.objExists(piece):
            _connect_message_once(piece, fracture_set, "bfxPieces")
    _update_fracture_set_counts(fracture_set)


def add_fractures_to_fracture_set(fracture_set: str, fractures: Sequence[str]) -> None:
    fracture_set = ensure_fracture_set(fracture_set)
    last_added = ""
    for fracture in fractures:
        if cmds.objExists(fracture):
            _connect_message_once(fracture, fracture_set, "bfxFractures")
            last_added = str(fracture)
    if last_added:
        _add_string_attr_if_missing(fracture_set, "bfxLastFracture", last_added)
    _update_fracture_set_counts(fracture_set)


def add_impacts_to_fracture_set(fracture_set: str, markers: Sequence[str]) -> None:
    fracture_set = ensure_fracture_set(fracture_set)
    for marker in markers:
        if cmds.objExists(marker):
            _connect_message_once(marker, fracture_set, "bfxImpactMarkers")
    _update_fracture_set_counts(fracture_set)


def link_impact_marker_to_fracture_group(marker: str, fracture_group: str) -> None:
    """Create bidirectional message links between an impact marker and fracture group."""

    if not cmds.objExists(marker) or not cmds.objExists(fracture_group):
        return
    _connect_message_once(marker, fracture_group, "bfxImpactMarkers")
    _connect_message_once(fracture_group, marker, "bfxFractureGroups")


def add_physics_helpers_to_fracture_set(fracture_set: str, helpers: Sequence[Optional[str]]) -> None:
    fracture_set = ensure_fracture_set(fracture_set)
    for helper in helpers:
        if helper and cmds.objExists(helper):
            _connect_message_once(helper, fracture_set, "bfxPhysicsHelpers")
    _update_fracture_set_counts(fracture_set)


def add_previews_to_fracture_set(fracture_set: str, previews: Sequence[str]) -> None:
    fracture_set = ensure_fracture_set(fracture_set)
    for preview in previews:
        if cmds.objExists(preview):
            _connect_message_once(preview, fracture_set, "bfxPreviews")
    _update_fracture_set_counts(fracture_set)


def assets_for_fracture_group(fracture_group: str) -> List[str]:
    """Return source assets connected through a native bfxFracture# group."""

    if not cmds.objExists(fracture_group):
        return []
    if not cmds.attributeQuery("bfxSourceAssetLink", node=fracture_group, exists=True):
        return []
    return [
        str(node)
        for node in (
            cmds.listConnections(
                fracture_group + ".bfxSourceAssetLink",
                source=False,
                destination=True,
                type="bfxAsset",
            )
            or []
        )
        if cmds.objExists(node)
    ]


def assets_for_fracture_set(fracture_set: str) -> List[str]:
    assets = [node for node in _message_nodes(fracture_set, "bfxAssets") if cmds.objExists(node)]
    for fracture_group in fractures_for_fracture_set(fracture_set):
        assets.extend(assets_for_fracture_group(fracture_group))

    result: List[str] = []
    seen = set()
    for asset in assets:
        if asset not in seen and cmds.objExists(asset):
            seen.add(asset)
            result.append(asset)
    return result


def pieces_for_fracture_group(fracture_group: str) -> List[str]:
    """Return pieces connected through a native bfxFracture# group's bfxPieces links."""

    if not cmds.objExists(fracture_group):
        return []
    if not cmds.attributeQuery("bfxPieces", node=fracture_group, exists=True):
        return []
    return [
        str(node)
        for node in (
            cmds.listConnections(
                fracture_group + ".bfxPieces",
                source=True,
                destination=False,
                type="transform",
            )
            or []
        )
        if cmds.objExists(node)
    ]


def pieces_for_fracture_set(fracture_set: str) -> List[str]:
    pieces = [node for node in _message_nodes(fracture_set, "bfxPieces") if cmds.objExists(node)]
    for fracture_group in fractures_for_fracture_set(fracture_set):
        pieces.extend(pieces_for_fracture_group(fracture_group))

    result: List[str] = []
    seen = set()
    for piece in pieces:
        if piece not in seen and cmds.objExists(piece):
            seen.add(piece)
            result.append(piece)
    return result


def active_pieces_for_fracture_set(fracture_set: str) -> List[str]:
    """Return tracked generated pieces that are currently visible/live."""

    return [piece for piece in pieces_for_fracture_set(fracture_set) if _is_visible(piece)]


def retired_pieces_for_fracture_set(fracture_set: str) -> List[str]:
    """Return tracked generated pieces hidden by repeated fracture/replacement."""

    return [piece for piece in pieces_for_fracture_set(fracture_set) if not _is_visible(piece)]


def source_patch_debug_meshes_for_piece(piece: str) -> List[str]:
    """Return source-patch debug mesh transforms linked to a generated piece."""

    if not cmds.objExists(piece):
        return []

    linked: List[str] = []
    if cmds.attributeQuery("bfxSourcePatchDebugMeshLink", node=piece, exists=True):
        linked.extend(
            str(node)
            for node in (
                cmds.listConnections(
                    piece + ".bfxSourcePatchDebugMeshLink",
                    source=True,
                    destination=False,
                    type="transform",
                )
                or []
            )
        )

    if not linked and cmds.attributeQuery("bfxSourcePatchDebugMesh", node=piece, exists=True):
        fallback = cmds.getAttr(piece + ".bfxSourcePatchDebugMesh") or ""
        if fallback and cmds.objExists(fallback):
            linked.append(str(fallback))

    return [node for node in dict.fromkeys(linked) if cmds.objExists(node)]


def source_patch_debug_meshes_for_pieces(pieces: Sequence[str]) -> List[str]:
    """Return source-patch debug mesh transforms linked to generated pieces."""

    result: List[str] = []
    for piece in pieces:
        result.extend(source_patch_debug_meshes_for_piece(piece))
    return [node for node in dict.fromkeys(result) if cmds.objExists(node)]


def interior_visual_meshes_for_piece(piece: str) -> List[str]:
    """Return interior-cut visual mesh transforms linked to a generated piece."""

    if not cmds.objExists(piece):
        return []

    linked: List[str] = []
    if cmds.attributeQuery("bfxInteriorVisualMeshLink", node=piece, exists=True):
        linked.extend(
            str(node)
            for node in (
                cmds.listConnections(
                    piece + ".bfxInteriorVisualMeshLink",
                    source=True,
                    destination=False,
                    type="transform",
                )
                or []
            )
        )

    if not linked and cmds.attributeQuery("bfxInteriorVisualMesh", node=piece, exists=True):
        fallback = cmds.getAttr(piece + ".bfxInteriorVisualMesh") or ""
        if fallback and cmds.objExists(fallback):
            linked.append(str(fallback))

    return [node for node in dict.fromkeys(linked) if cmds.objExists(node)]


def interior_visual_meshes_for_pieces(pieces: Sequence[str]) -> List[str]:
    """Return interior-cut visual mesh transforms linked to generated pieces."""

    result: List[str] = []
    for piece in pieces:
        result.extend(interior_visual_meshes_for_piece(piece))
    return [node for node in dict.fromkeys(result) if cmds.objExists(node)]


def set_source_patch_visuals_for_piece(piece: str, enabled: bool = True) -> bool:
    """Show a linked source visual only when it is a validated closed solid."""

    if not cmds.objExists(piece):
        return False

    patch_meshes = source_patch_debug_meshes_for_piece(piece)
    coverage_valid = bool(
        _get_attr_if_exists(piece, "bfxSourceVisualCoverageValid", False)
    )
    validated_patches = [
        patch
        for patch in patch_meshes
        if bool(_get_attr_if_exists(patch, "bfxVisualWatertight", False))
        and coverage_valid
    ]
    use_source_visual = bool(enabled and validated_patches)
    if enabled and not use_source_visual:
        _add_bool_attr_if_missing(piece, "bfxSourcePatchVisuals", False)
        _set_attr_if_exists(piece, "bfxSourcePatchVisuals", False)

    direct_proxy_shapes = cmds.listRelatives(piece, shapes=True, fullPath=True, type="mesh") or []
    for shape in direct_proxy_shapes:
        if cmds.objExists(shape) and cmds.attributeQuery("visibility", node=shape, exists=True):
            cmds.setAttr(shape + ".visibility", not use_source_visual)

    for patch in patch_meshes:
        if cmds.objExists(patch) and cmds.attributeQuery("visibility", node=patch, exists=True):
            cmds.setAttr(patch + ".visibility", patch in validated_patches and use_source_visual)
        _add_bool_attr_if_missing(patch, "bfxSourcePatchVisualMesh", use_source_visual)
        _set_attr_if_exists(patch, "bfxSourcePatchVisualMesh", use_source_visual)

    _add_bool_attr_if_missing(piece, "bfxSourcePatchVisuals", use_source_visual)
    _set_attr_if_exists(piece, "bfxSourcePatchVisuals", use_source_visual)
    _add_int_attr_if_missing(
        piece,
        "bfxProxyShapeHiddenForSourcePatchVisuals",
        1 if use_source_visual else 0,
    )
    _set_attr_if_exists(
        piece,
        "bfxProxyShapeHiddenForSourcePatchVisuals",
        1 if use_source_visual else 0,
    )
    return use_source_visual


def set_source_patch_visuals_for_pieces(pieces: Sequence[str], enabled: bool = True) -> List[str]:
    """Apply source-patch visual mode to generated pieces and return affected pieces."""

    affected: List[str] = []
    for piece in pieces:
        if set_source_patch_visuals_for_piece(piece, enabled=enabled):
            affected.append(str(piece))
    return affected


def source_patch_area(nodes: Sequence[str]) -> float:
    """Return total bfxSourcePatchArea for nodes that expose it."""

    total = 0.0
    for node in nodes:
        if cmds.objExists(node) and cmds.attributeQuery("bfxSourcePatchArea", node=node, exists=True):
            total += float(cmds.getAttr(node + ".bfxSourcePatchArea") or 0.0)
    return total


def _visible_mesh_shapes(node: str) -> List[str]:
    return [
        str(shape)
        for shape in (cmds.listRelatives(node, shapes=True, fullPath=True, type="mesh") or [])
        if _is_visible(str(shape))
    ]


def source_patch_visual_pieces(pieces: Sequence[str]) -> List[str]:
    """Return generated pieces currently using source-patch visual mode."""

    result: List[str] = []
    for piece in pieces:
        if cmds.objExists(piece) and bool(_get_attr_if_exists(piece, "bfxSourcePatchVisuals", False)):
            result.append(str(piece))
    return result


def source_patch_visual_warnings(pieces: Sequence[str]) -> List[str]:
    """Return validation warnings for source-patch visual-mode output."""

    warnings: List[str] = []
    for piece in pieces:
        if not cmds.objExists(piece):
            continue

        visual_mode = bool(_get_attr_if_exists(piece, "bfxSourcePatchVisuals", False))
        piece_visible = _is_visible(piece)
        proxy_hidden = bool(_get_attr_if_exists(piece, "bfxProxyShapeHiddenForSourcePatchVisuals", False))
        source_patch_enabled = bool(_get_attr_if_exists(piece, "bfxSourcePatchDebugEnabled", False))
        interior_enabled = bool(_get_attr_if_exists(piece, "bfxInteriorVisualEnabled", False))
        interior_face_count = int(_get_attr_if_exists(piece, "bfxInteriorFaceCount", 0) or 0)
        patches = source_patch_debug_meshes_for_piece(piece)
        interiors = interior_visual_meshes_for_piece(piece)

        if source_patch_enabled and not patches:
            warnings.append("Piece has source-patch debug enabled but no linked patch mesh: %s" % piece)
        if interior_enabled and not interiors:
            warnings.append("Piece has interior visual enabled but no linked interior mesh: %s" % piece)

        if not visual_mode:
            continue

        if not patches:
            warnings.append("Source-patch visual piece has no exterior patch mesh: %s" % piece)
        if not proxy_hidden:
            warnings.append("Source-patch visual piece does not record hidden proxy state: %s" % piece)

        direct_proxy_shapes = cmds.listRelatives(piece, shapes=True, fullPath=True, type="mesh") or []
        visible_proxy_shapes = [str(shape) for shape in direct_proxy_shapes if _is_visible(str(shape))]
        if visible_proxy_shapes:
            warnings.append(
                "Source-patch visual piece still has visible proxy mesh shapes: %s"
                % ", ".join(visible_proxy_shapes[:4])
            )

        visible_patch_shapes: List[str] = []
        for patch in patches:
            if not bool(_get_attr_if_exists(patch, "bfxSourcePatchVisualMesh", False)):
                warnings.append("Exterior patch mesh is missing visual-mode metadata: %s" % patch)
            if float(_get_attr_if_exists(patch, "bfxSourcePatchArea", 0.0) or 0.0) <= 0.0:
                warnings.append("Exterior patch mesh has no positive source area: %s" % patch)
            visible_patch_shapes.extend(_visible_mesh_shapes(patch))
        if piece_visible and not visible_patch_shapes:
            warnings.append("Source-patch visual piece has no visible exterior patch shape: %s" % piece)

        if interior_face_count > 0 and not interiors:
            warnings.append("Source-patch visual piece has interior faces but no interior visual mesh: %s" % piece)
        for interior in interiors:
            if not bool(_get_attr_if_exists(interior, "bfxInteriorVisualMesh", False)):
                warnings.append("Interior visual mesh is missing marker metadata: %s" % interior)
            mode = str(_get_attr_if_exists(piece, "bfxInteriorVisualMode", "") or "")
            expected_attr = "bfxSourceCapFaceCount" if mode in ("sourceCaps", "combinedSourceCaps") else "bfxInteriorFaceCount"
            expected_faces = int(_get_attr_if_exists(piece, expected_attr, 0) or 0)
            actual_faces = int(_get_attr_if_exists(interior, "bfxInteriorVisualFaceCount", -1) or -1)
            if expected_faces > 0 and actual_faces != expected_faces:
                warnings.append("Interior visual face count does not match owning piece: %s" % interior)
            if piece_visible and not _visible_mesh_shapes(interior):
                warnings.append("Interior visual mesh has no visible mesh shape: %s" % interior)

    return warnings


def fractures_for_fracture_set(fracture_set: str) -> List[str]:
    return [node for node in _message_nodes(fracture_set, "bfxFractures") if cmds.objExists(node)]


def last_fracture_for_fracture_set(fracture_set: str) -> str:
    """Return the most recently recorded live fracture group for a session."""

    if not cmds.objExists(fracture_set):
        return ""

    recorded = str(_get_attr_if_exists(fracture_set, "bfxLastFracture", "") or "")
    if recorded and cmds.objExists(recorded):
        return recorded

    fractures = fractures_for_fracture_set(fracture_set)
    if not fractures:
        return ""
    return max(enumerate(fractures), key=lambda item: (_trailing_number(item[1]), item[0]))[1]


def pieces_for_last_fracture(fracture_set: Optional[str] = None) -> List[str]:
    """Return generated piece transforms from the latest tracked fracture."""

    fracture_set = ensure_fracture_set(fracture_set)
    last_fracture = last_fracture_for_fracture_set(fracture_set)
    if not last_fracture:
        return []
    return pieces_for_fracture_group(last_fracture)


def impacts_for_last_fracture(fracture_set: Optional[str] = None) -> List[str]:
    """Return impact markers connected to the latest tracked fracture."""

    fracture_set = ensure_fracture_set(fracture_set)
    last_fracture = last_fracture_for_fracture_set(fracture_set)
    if not last_fracture:
        return []
    return impacts_for_fracture_group(last_fracture)


def fracture_group_summary(fracture_group: str) -> Dict[str, Any]:
    """Return native run metadata recorded on a bfxFracture# output group."""

    impact = (
        float(_get_attr_if_exists(fracture_group, "bfxImpactX", 0.0) or 0.0),
        float(_get_attr_if_exists(fracture_group, "bfxImpactY", 0.0) or 0.0),
        float(_get_attr_if_exists(fracture_group, "bfxImpactZ", 0.0) or 0.0),
    )
    return {
        "node": fracture_group,
        "piece_count": int(_get_attr_if_exists(fracture_group, "bfxPieceCount", 0) or 0),
        "pattern_index": int(_get_attr_if_exists(fracture_group, "bfxPatternIndex", 0) or 0),
        "impact": impact,
        "impact_radius": float(_get_attr_if_exists(fracture_group, "bfxImpactRadius", -1.0) or -1.0),
        "max_pieces": int(_get_attr_if_exists(fracture_group, "bfxMaxPieces", 0) or 0),
        "explode": float(_get_attr_if_exists(fracture_group, "bfxExplode", 0.0) or 0.0),
        "hide_source": bool(_get_attr_if_exists(fracture_group, "bfxHideSource", False)),
        "rigid_bodies": bool(_get_attr_if_exists(fracture_group, "bfxRigidBodies", False)),
        "density": float(_get_attr_if_exists(fracture_group, "bfxDensity", 0.0) or 0.0),
        "source_patch_count": int(_get_attr_if_exists(fracture_group, "bfxSourcePatchCount", 0) or 0),
        "source_patch_area": float(_get_attr_if_exists(fracture_group, "bfxSourcePatchArea", 0.0) or 0.0),
        "elapsed_ms": float(_get_attr_if_exists(fracture_group, "bfxElapsedMs", 0.0) or 0.0),
        "clip_tests": int(_get_attr_if_exists(fracture_group, "bfxClipTests", 0) or 0),
        "broad_phase_skips": int(_get_attr_if_exists(fracture_group, "bfxBroadPhaseSkips", 0) or 0),
        "exterior_pieces": int(_get_attr_if_exists(fracture_group, "bfxExteriorPieces", 0) or 0),
        "source_asset": _get_attr_if_exists(fracture_group, "bfxSourceAsset", ""),
        "source_object": _get_attr_if_exists(fracture_group, "bfxSourceObject", ""),
    }


def fracture_group_summaries(fractures: Sequence[str]) -> List[Dict[str, Any]]:
    """Return native run metadata for live BFX fracture groups."""

    return [fracture_group_summary(fracture) for fracture in fractures if cmds.objExists(fracture)]


def impacts_for_fracture_group(fracture_group: str) -> List[str]:
    """Return impact markers connected through a bfxFracture# group."""

    if not cmds.objExists(fracture_group):
        return []
    if not cmds.attributeQuery("bfxImpactMarkers", node=fracture_group, exists=True):
        return []
    return [
        str(node)
        for node in (
            cmds.listConnections(
                fracture_group + ".bfxImpactMarkers",
                source=True,
                destination=False,
                type="transform",
            )
            or []
        )
        if cmds.objExists(node)
    ]


def impacts_for_fracture_set(fracture_set: str) -> List[str]:
    impacts = [node for node in _message_nodes(fracture_set, "bfxImpactMarkers") if cmds.objExists(node)]
    for fracture_group in fractures_for_fracture_set(fracture_set):
        impacts.extend(impacts_for_fracture_group(fracture_group))

    result: List[str] = []
    seen = set()
    for impact in impacts:
        if impact not in seen and cmds.objExists(impact):
            seen.add(impact)
            result.append(impact)
    return result


def impact_marker_summary(marker: str) -> Dict[str, Any]:
    """Return radius/position metadata for a BFX impact marker."""

    position = (
        float(_get_attr_if_exists(marker, "bfxImpactX", 0.0) or 0.0),
        float(_get_attr_if_exists(marker, "bfxImpactY", 0.0) or 0.0),
        float(_get_attr_if_exists(marker, "bfxImpactZ", 0.0) or 0.0),
    )
    radius = float(_get_attr_if_exists(marker, "bfxImpactRadius", 0.0) or 0.0)
    diameter = float(_get_attr_if_exists(marker, "bfxImpactDiameter", radius * 2.0) or 0.0)
    warnings: List[str] = []
    if not bool(_get_attr_if_exists(marker, "bfxImpactMarker", False)):
        warnings.append("Impact marker is missing bfxImpactMarker metadata: %s" % marker)
    if radius <= 0.0:
        warnings.append("Impact marker radius is not positive: %s" % marker)
    if abs(diameter - radius * 2.0) > 1.0e-6:
        warnings.append("Impact marker diameter does not match radius: %s" % marker)
    return {
        "node": marker,
        "radius": radius,
        "diameter": diameter,
        "position": position,
        "position_text": _get_attr_if_exists(marker, "bfxImpactPosition", ""),
        "warnings": warnings,
        "valid": not warnings,
    }


def impact_marker_summaries(markers: Sequence[str]) -> List[Dict[str, Any]]:
    """Return structured metadata for live BFX impact markers."""

    return [impact_marker_summary(marker) for marker in markers if cmds.objExists(marker)]


def physics_helpers_for_fracture_set(fracture_set: str) -> List[str]:
    return [node for node in _message_nodes(fracture_set, "bfxPhysicsHelpers") if cmds.objExists(node)]


def previews_for_fracture_set(fracture_set: str) -> List[str]:
    return [node for node in _message_nodes(fracture_set, "bfxPreviews") if cmds.objExists(node)]


def _node_or_shape_types(nodes: Sequence[str]) -> List[str]:
    types: List[str] = []
    seen = set()
    for node in nodes:
        if not cmds.objExists(node):
            continue
        node_type = _node_type(node)
        if node_type and node_type not in seen:
            seen.add(node_type)
            types.append(node_type)
        for shape in cmds.listRelatives(node, shapes=True, fullPath=False) or []:
            shape_type = _node_type(shape)
            if shape_type and shape_type not in seen:
                seen.add(shape_type)
                types.append(shape_type)
    return types


def fracture_set_summary(fracture_set: Optional[str] = None) -> Dict[str, Any]:
    """Return counts and validation warnings for the current BFX session."""

    fracture_set = ensure_fracture_set(fracture_set)
    snapshot = refresh_fracture_set(fracture_set)
    assets = snapshot["assets"]
    pieces = snapshot["pieces"]
    active_pieces = [piece for piece in pieces if _is_visible(piece)]
    retired_pieces = [piece for piece in pieces if not _is_visible(piece)]
    helpers = snapshot["physics_helpers"]
    previews = snapshot["previews"]
    source_patches = snapshot["source_patches"]
    interior_visuals = snapshot["interior_visuals"]
    total_source_patch_area = source_patch_area(source_patches)
    visual_pieces = source_patch_visual_pieces(pieces)
    visual_warnings = source_patch_visual_warnings(pieces)
    impacts = snapshot["impacts"]
    impact_markers = impact_marker_summaries(impacts)
    fracture_groups = fracture_group_summaries(snapshot["fractures"])
    last_fracture = last_fracture_for_fracture_set(fracture_set)
    last_fracture_summary = fracture_group_summary(last_fracture) if last_fracture else {}
    last_impacts = impacts_for_fracture_group(last_fracture) if last_fracture else []
    last_impact_markers = impact_marker_summaries(last_impacts)
    playback = playback_settings_summary()
    physics_expectations = {
        "rigid_bodies": bool(_get_attr_if_exists(fracture_set, "bfxExpectRigidBodies", False)),
        "ground": bool(_get_attr_if_exists(fracture_set, "bfxExpectGround", False)),
        "gravity": bool(_get_attr_if_exists(fracture_set, "bfxExpectGravity", False)),
    }
    runtime_settings = runtime_settings_for_fracture_set(fracture_set)

    warnings: List[str] = []
    source_nodes: List[str] = []
    hidden_sources: List[str] = []
    source_rigid_bodies: List[str] = []
    for asset in assets:
        try:
            source = source_object_for_asset(asset)
        except RuntimeError:
            warnings.append("Asset has no live source mesh: %s" % asset)
            continue
        source_nodes.append(source)
        if not _is_visible(source):
            hidden_sources.append(source)
        source_rigid_bodies.extend(rigid_bodies_for_nodes([source]))

    piece_rigid_bodies = rigid_bodies_for_nodes(active_pieces)
    missing_rigid_body_pieces = [
        piece for piece in active_pieces
        if not rigid_bodies_for_nodes([piece])
    ]
    hidden_source_rigid_bodies = [
        rb for source in hidden_sources for rb in rigid_bodies_for_nodes([source])
    ]
    if hidden_source_rigid_bodies:
        warnings.append(
            "Hidden source objects still have rigid bodies: %s"
            % ", ".join(hidden_source_rigid_bodies)
        )
    if physics_expectations["rigid_bodies"] and pieces and not piece_rigid_bodies:
        warnings.append("Tracked pieces have no rigid bodies; playback will not simulate them.")
    elif physics_expectations["rigid_bodies"] and missing_rigid_body_pieces:
        warnings.append(
            "Some tracked pieces have no rigid bodies: %s"
            % ", ".join(missing_rigid_body_pieces[:8])
        )

    helper_types = _node_or_shape_types(helpers)
    ground_helpers = [
        helper for helper in helpers
        if cmds.attributeQuery("bfxGroundCollider", node=helper, exists=True)
    ]
    gravity_helpers = [
        helper for helper in helpers
        if "gravityField" in _node_or_shape_types([helper])
    ]
    if physics_expectations["ground"] and pieces and not ground_helpers:
        warnings.append("No tracked BFX ground collider helper.")
    if physics_expectations["gravity"] and pieces and not gravity_helpers:
        warnings.append("No tracked BFX gravity helper.")
    for ground in ground_helpers:
        if not rigid_bodies_for_nodes([ground]):
            warnings.append("Ground helper has no passive rigid body: %s" % ground)
    for marker_summary in impact_markers:
        warnings.extend(marker_summary["warnings"])
    warnings.extend(visual_warnings)

    return {
        "fracture_set": fracture_set,
        "assets": assets,
        "pieces": pieces,
        "active_pieces": active_pieces,
        "retired_pieces": retired_pieces,
        "source_patches": source_patches,
        "interior_visuals": interior_visuals,
        "source_patch_area": total_source_patch_area,
        "source_patch_visual_pieces": visual_pieces,
        "source_patch_visual_warnings": visual_warnings,
        "fractures": snapshot["fractures"],
        "fracture_groups": fracture_groups,
        "last_fracture": last_fracture,
        "last_fracture_group": last_fracture_summary,
        "last_impacts": last_impacts,
        "last_impact_markers": last_impact_markers,
        "impacts": impacts,
        "impact_markers": impact_markers,
        "physics_helpers": helpers,
        "previews": previews,
        "source_nodes": source_nodes,
        "hidden_sources": hidden_sources,
        "piece_rigid_bodies": piece_rigid_bodies,
        "source_rigid_bodies": source_rigid_bodies,
        "missing_rigid_body_pieces": missing_rigid_body_pieces,
        "hidden_source_rigid_bodies": hidden_source_rigid_bodies,
        "ground_helpers": ground_helpers,
        "gravity_helpers": gravity_helpers,
        "helper_types": helper_types,
        "physics_expectations": physics_expectations,
        "runtime_settings": runtime_settings,
        "playback": playback,
        "solvers": playback["solvers"],
        "warnings": warnings,
        "valid": not warnings,
    }


def print_fracture_set_summary(fracture_set: Optional[str] = None) -> Dict[str, Any]:
    """Print and return a compact BFX session summary for Maya users."""

    summary = fracture_set_summary(fracture_set)
    lines = [
        "BFX session: %s" % summary["fracture_set"],
        "assets=%d pieces=%d activePieces=%d retiredPieces=%d sourcePatches=%d sourcePatchVisualPieces=%d interiorVisuals=%d fractures=%d impacts=%d helpers=%d previews=%d"
        % (
            len(summary["assets"]),
            len(summary["pieces"]),
            len(summary["active_pieces"]),
            len(summary["retired_pieces"]),
            len(summary["source_patches"]),
            len(summary["source_patch_visual_pieces"]),
            len(summary["interior_visuals"]),
            len(summary["fractures"]),
            len(summary["impacts"]),
            len(summary["physics_helpers"]),
            len(summary["previews"]),
        ),
        "pieceRigidBodies=%d hiddenSources=%d groundHelpers=%d gravityHelpers=%d"
        % (
            len(summary["piece_rigid_bodies"]),
            len(summary["hidden_sources"]),
            len(summary["ground_helpers"]),
            len(summary["gravity_helpers"]),
        ),
        "expects rigidBodies=%d ground=%d gravity=%d"
        % (
            int(summary["physics_expectations"]["rigid_bodies"]),
            int(summary["physics_expectations"]["ground"]),
            int(summary["physics_expectations"]["gravity"]),
        ),
        "sourcePatchArea=%.6f" % summary["source_patch_area"],
        "runtime gravity=%.3f groundY=%.3f friction=%.3f bounce=%.3f"
        % (
            summary["runtime_settings"]["gravity_magnitude"],
            summary["runtime_settings"]["ground_y"],
            summary["runtime_settings"]["friction"],
            summary["runtime_settings"]["bounciness"],
        ),
        "playback=%.3f..%.3f current=%.3f solvers=%d"
        % (
            summary["playback"]["min_time"],
            summary["playback"]["max_time"],
            summary["playback"]["current_time"],
            len(summary["solvers"]),
        ),
    ]
    if summary["impact_markers"]:
        radii = [item["radius"] for item in summary["impact_markers"]]
        lines.append("impactRadius=%.3f..%.3f" % (min(radii), max(radii)))
    if summary["fracture_groups"]:
        group_radii = [item["impact_radius"] for item in summary["fracture_groups"]]
        lines.append("fractureRadius=%.3f..%.3f" % (min(group_radii), max(group_radii)))
    if summary["last_fracture_group"]:
        last = summary["last_fracture_group"]
        lines.append(
            "lastFracture=%s pieces=%d elapsed=%.2fms"
            % (
                summary["last_fracture"],
                int(last.get("piece_count", 0) or 0),
                float(last.get("elapsed_ms", 0.0) or 0.0),
            )
        )
    if summary["last_impact_markers"]:
        last_marker = summary["last_impact_markers"][-1]
        position = last_marker["position"]
        lines.append(
            "lastImpact=%s radius=%.3f pos=(%.3f, %.3f, %.3f)"
            % (
                last_marker["node"],
                float(last_marker["radius"]),
                float(position[0]),
                float(position[1]),
                float(position[2]),
            )
        )
    if summary["warnings"]:
        lines.append("warnings:")
        lines.extend("  - " + warning for warning in summary["warnings"])
    else:
        lines.append("warnings=0")
    message = "\n".join(lines)
    print(message)
    try:
        cmds.inViewMessage(
            assistMessage=lines[1],
            position="topCenter",
            fade=True,
        )
    except RuntimeError:
        pass
    return summary


def source_object_for_asset(asset: str) -> str:
    """Return the source transform/shape connected to bfxAsset.sourceMesh."""

    connections = cmds.listConnections(
        asset + ".sourceMesh",
        source=True,
        destination=False,
        plugs=False,
        shapes=False,
    ) or []
    if not connections:
        raise RuntimeError("bfxAsset has no connected source mesh: %s" % asset)
    return connections[0]


def _same_scene_node(a: str, b: str) -> bool:
    a_long = set(cmds.ls(a, long=True) or [])
    b_long = set(cmds.ls(b, long=True) or [])
    if a_long and b_long:
        return bool(a_long.intersection(b_long))
    return str(a).split("|")[-1] == str(b).split("|")[-1]


def _scene_node_family(node: str) -> set:
    names = set()
    if not node:
        return names
    candidates = [str(node)]
    if cmds.objExists(node):
        candidates.extend(cmds.listRelatives(node, shapes=True, fullPath=False) or [])
        candidates.extend(cmds.listRelatives(node, parent=True, fullPath=False) or [])
    for candidate in candidates:
        for resolved in cmds.ls(candidate, long=True) or [candidate]:
            names.add(str(resolved))
            names.add(str(resolved).split("|")[-1])
    return names


def _trailing_number(node: str) -> int:
    name = str(node).split("|")[-1]
    index = len(name)
    while index > 0 and name[index - 1].isdigit():
        index -= 1
    if index == len(name):
        return -1
    try:
        return int(name[index:])
    except ValueError:
        return -1


def _preferred_asset(assets: Sequence[str]) -> str:
    unique_assets = [str(asset) for asset in dict.fromkeys(assets)]
    if not unique_assets:
        raise RuntimeError("No bfxAsset candidates were supplied.")
    return max(enumerate(unique_assets), key=lambda item: (_trailing_number(item[1]), item[0]))[1]


def _asset_uses_source(asset: str, source: str) -> bool:
    try:
        return _same_scene_node(source_object_for_asset(asset), source)
    except RuntimeError:
        return False


def asset_for_source_object(source: str) -> Optional[str]:
    """Return the bfxAsset connected to a source mesh/transform, if any."""

    connected = cmds.listConnections(source, type="bfxAsset") or []
    matches: List[str] = []
    for asset in connected:
        if _asset_uses_source(str(asset), source):
            matches.append(str(asset))

    if connected:
        shapes = cmds.listRelatives(source, shapes=True, fullPath=False, type="mesh") or []
        for shape in shapes:
            for asset in connected:
                if _asset_uses_source(str(asset), shape):
                    matches.append(str(asset))

        parents = cmds.listRelatives(source, parent=True, fullPath=False) or []
        for parent in parents:
            for asset in connected:
                if _asset_uses_source(str(asset), parent):
                    matches.append(str(asset))

    shapes = cmds.listRelatives(source, shapes=True, fullPath=False, type="mesh") or []
    for shape in shapes:
        connected = cmds.listConnections(shape, type="bfxAsset") or []
        for asset in connected:
            if _asset_uses_source(str(asset), shape):
                matches.append(str(asset))

    parents = cmds.listRelatives(source, parent=True, fullPath=False) or []
    for parent in parents:
        connected = cmds.listConnections(parent, type="bfxAsset") or []
        for asset in connected:
            if _asset_uses_source(str(asset), parent):
                matches.append(str(asset))

    if not matches:
        for asset in cmds.ls(type="bfxAsset") or []:
            recursive_owner = str(
                _get_attr_if_exists(asset, "bfxRecursiveOwnerPiece", "") or ""
            )
            if recursive_owner and _same_scene_node(recursive_owner, source):
                matches.append(str(asset))

    return _preferred_asset(matches) if matches else None


def _is_visible(node: str) -> bool:
    if not cmds.objExists(node):
        return False

    current = node
    if _node_type(current) == "mesh":
        if cmds.attributeQuery("visibility", node=current, exists=True):
            try:
                if not cmds.getAttr(current + ".visibility"):
                    return False
            except RuntimeError:
                return False
        parents = cmds.listRelatives(current, parent=True, fullPath=True) or []
        current = parents[0] if parents else current

    while current:
        if cmds.attributeQuery("visibility", node=current, exists=True):
            try:
                if not cmds.getAttr(current + ".visibility"):
                    return False
            except RuntimeError:
                return False
        parents = cmds.listRelatives(current, parent=True, fullPath=True) or []
        current = parents[0] if parents else ""

    return True


def _visible_mesh_dags_for_object(node: str) -> List[str]:
    """Return visible mesh shapes suitable for API intersection."""

    if not cmds.objExists(node):
        return []

    if _node_type(node) == "mesh":
        return [str(node)] if _is_visible(node) else []

    shapes: List[str] = []
    if (
        cmds.attributeQuery("bfxSourcePatchVisuals", node=node, exists=True)
        and cmds.getAttr(node + ".bfxSourcePatchVisuals")
    ):
        for patch in source_patch_debug_meshes_for_piece(node):
            shapes.extend(cmds.listRelatives(patch, shapes=True, fullPath=True, type="mesh") or [])
        for interior in interior_visual_meshes_for_piece(node):
            shapes.extend(cmds.listRelatives(interior, shapes=True, fullPath=True, type="mesh") or [])

    shapes.extend(cmds.listRelatives(node, shapes=True, fullPath=True, type="mesh") or [])
    return [str(shape) for shape in dict.fromkeys(shapes) if _is_visible(str(shape))]


def _mesh_dag_for_object(node: str) -> str:
    """Return a mesh shape suitable for API intersection."""

    shapes = _visible_mesh_dags_for_object(node)
    if shapes:
        return shapes[0]

    raise RuntimeError("Object is not a mesh transform or mesh shape: %s" % node)


def prepare_selected(
    pattern: str = "grid",
    cells_x: int = 2,
    cells_y: int = 1,
    cells_z: int = 1,
    proxy_x: int = 1,
    proxy_y: int = 1,
    proxy_z: int = 1,
    sites: int = 8,
    sectors: int = 8,
    slice_angle: float = 35.0,
    seed: int = 1,
    mesh_occupancy: bool = False,
    proxy_backend: str = "occupancy",
    coacd_threshold: float = 0.05,
    coacd_max_hulls: int = 32,
    coacd_preprocess_mode: str = "auto",
    coacd_preprocess_resolution: int = 50,
    progress=None,
) -> str:
    """Prepare the selected mesh and return the actual bfxAsset node name."""

    load_plugin()
    backend = str(proxy_backend).strip().lower()
    if backend == "coacd":
        import bfx_coacd

        return bfx_coacd.prepare_selected(
            pattern=pattern,
            cells_x=cells_x,
            cells_y=cells_y,
            cells_z=cells_z,
            sites=sites,
            sectors=sectors,
            slice_angle=slice_angle,
            seed=seed,
            threshold=coacd_threshold,
            max_convex_hulls=coacd_max_hulls,
            preprocess_mode=coacd_preprocess_mode,
            preprocess_resolution=coacd_preprocess_resolution,
            progress=progress,
        )
    if backend not in {"occupancy", "bounds"}:
        raise ValueError("proxy_backend must be 'occupancy', 'bounds', or 'coacd'.")
    asset = cmds.bfxPrepare(
        pattern=pattern,
        cellsX=cells_x,
        cellsY=cells_y,
        cellsZ=cells_z,
        proxyX=proxy_x,
        proxyY=proxy_y,
        proxyZ=proxy_z,
        sites=sites,
        sectors=sectors,
        sliceAngle=float(slice_angle),
        seed=seed,
        meshOccupancy=bool(mesh_occupancy and backend == "occupancy"),
    )
    return _as_list(asset)[0]


def asset_info_lines(asset: str) -> List[str]:
    """Return bfxAssetInfo output lines for an asset."""

    previous_selection = cmds.ls(selection=True) or []
    try:
        cmds.select(asset, replace=True)
        return [str(line) for line in _as_list(cmds.bfxAssetInfo())]
    finally:
        if previous_selection:
            cmds.select(previous_selection, replace=True)
        else:
            cmds.select(clear=True)


def asset_pattern_name(asset: str, pattern_index: int = 0) -> str:
    """Return the cached pattern name for a prepared asset."""

    key = "pattern[%d].name=" % int(pattern_index)
    for line in asset_info_lines(asset):
        if line.startswith(key):
            return line.split("=", 1)[1]
    return ""


def asset_proxy_count(asset: str) -> int:
    """Return proxy count reported by bfxAssetInfo."""

    for line in asset_info_lines(asset):
        if line.startswith("proxies="):
            return int(line.split("=", 1)[1])
    return 0


def preview_asset_pattern(
    asset: Optional[str] = None,
    fracture_set: Optional[str] = None,
    pattern_index: int = 0,
    limit: int = 0,
    select_preview: bool = True,
) -> List[str]:
    """Create preview meshes for a prepared asset's fracture pattern."""

    load_plugin()
    asset = asset or selected_asset()
    previous_selection = cmds.ls(selection=True) or []
    try:
        cmds.select(asset, replace=True)
        kwargs: Dict[str, Any] = {"patternIndex": int(pattern_index)}
        if limit:
            kwargs["limit"] = int(limit)
        result = [str(item) for item in _as_list(cmds.bfxPreviewPattern(**kwargs))]
        if fracture_set and result:
            add_previews_to_fracture_set(fracture_set, result)
        if select_preview and result:
            cmds.select(result[0], replace=True)
        return result
    finally:
        if not select_preview:
            if previous_selection:
                cmds.select(previous_selection, replace=True)
            else:
                cmds.select(clear=True)


def preview_asset_proxies(
    asset: Optional[str] = None,
    fracture_set: Optional[str] = None,
    limit: int = 0,
    select_preview: bool = True,
) -> List[str]:
    """Create preview meshes for a prepared asset's convex proxy cache."""

    load_plugin()
    asset = asset or selected_asset()
    previous_selection = cmds.ls(selection=True) or []
    try:
        cmds.select(asset, replace=True)
        kwargs: Dict[str, Any] = {}
        if limit:
            kwargs["limit"] = int(limit)
        result = [str(item) for item in _as_list(cmds.bfxPreviewProxies(**kwargs))]
        if fracture_set and result:
            add_previews_to_fracture_set(fracture_set, result)
        if select_preview and result:
            cmds.select(result[0], replace=True)
        return result
    finally:
        if not select_preview:
            if previous_selection:
                cmds.select(previous_selection, replace=True)
            else:
                cmds.select(clear=True)


def prepare_selection_for_click(
    fracture_set: Optional[str] = None,
    pattern: str = "radial",
    cells_x: int = 3,
    cells_y: int = 2,
    cells_z: int = 2,
    proxy_x: int = 3,
    proxy_y: int = 3,
    proxy_z: int = 3,
    sites: int = 12,
    sectors: int = 10,
    slice_angle: float = 35.0,
    seed: int = 1,
    mesh_occupancy: bool = True,
    proxy_backend: str = "occupancy",
    coacd_threshold: float = 0.05,
    coacd_max_hulls: int = 32,
    coacd_preprocess_mode: str = "auto",
    coacd_preprocess_resolution: int = 50,
    progress=None,
    radius: float = 0.65,
    density: float = 1.0,
    explode: float = 0.003,
    create_ground: bool = True,
    ground_size: float = 20.0,
    ground_y: float = 0.0,
    gravity: bool = True,
    gravity_magnitude: float = 9.8,
    setup_playback: bool = True,
    playback_start: float = 1.0,
    playback_end: float = 120.0,
    reset_to_start: bool = True,
    solver_step_size: float = 0.01,
    collision_tolerance: float = 0.003,
    impulse_strength: float = 0.0,
    upward_bias: float = 0.15,
    align_to_surface: bool = True,
    friction: float = 0.5,
    bounciness: float = 0.05,
    max_pieces: int = 64,
    display_materials: bool = True,
    source_patches: bool = False,
    source_patch_visuals: bool = True,
    show_impact_marker: bool = True,
    retire_source_dynamics: bool = True,
) -> str:
    """Prepare the selected mesh and activate the default click-fracture tool."""

    previous_selection = cmds.ls(selection=True) or []
    fracture_set = ensure_fracture_set(fracture_set)
    set_fracture_set_physics_expectations(
        fracture_set,
        rigid_bodies=True,
        ground=create_ground,
        gravity=gravity,
        accumulate=True,
    )
    set_fracture_set_runtime_settings(
        fracture_set,
        ground_size=ground_size,
        ground_y=ground_y,
        gravity_magnitude=gravity_magnitude,
        playback_start=playback_start,
        playback_end=playback_end,
        solver_step_size=solver_step_size,
        collision_tolerance=collision_tolerance,
        friction=friction,
        bounciness=bounciness,
    )
    if previous_selection:
        cmds.select(previous_selection, replace=True)
    asset = prepare_selected(
        pattern=pattern,
        cells_x=cells_x,
        cells_y=cells_y,
        cells_z=cells_z,
        proxy_x=proxy_x,
        proxy_y=proxy_y,
        proxy_z=proxy_z,
        sites=sites,
        sectors=sectors,
        slice_angle=slice_angle,
        seed=seed,
        mesh_occupancy=mesh_occupancy,
        proxy_backend=proxy_backend,
        coacd_threshold=coacd_threshold,
        coacd_max_hulls=coacd_max_hulls,
        coacd_preprocess_mode=coacd_preprocess_mode,
        coacd_preprocess_resolution=coacd_preprocess_resolution,
        progress=progress,
    )
    add_assets_to_fracture_set(fracture_set, [asset])
    physics_ground, gravity_field = ensure_physics_scene(
        create_ground=create_ground,
        ground_size=ground_size,
        ground_y=ground_y,
        gravity=gravity,
        gravity_magnitude=gravity_magnitude,
        friction=friction,
        bounciness=bounciness,
    )
    add_physics_helpers_to_fracture_set(fracture_set, [physics_ground, gravity_field])
    if setup_playback:
        configure_playback_scene(
            start_frame=playback_start,
            end_frame=playback_end,
            reset_to_start=reset_to_start,
            solver_step_size=solver_step_size,
            collision_tolerance=collision_tolerance,
        )
    activate_click_context(
        fracture_set=fracture_set,
        radius=radius,
        rigid_bodies=True,
        density=density,
        explode=explode,
        create_ground=create_ground,
        ground_size=ground_size,
        ground_y=ground_y,
        gravity=gravity,
        gravity_magnitude=gravity_magnitude,
        setup_playback=setup_playback,
        playback_start=playback_start,
        playback_end=playback_end,
        reset_to_start=reset_to_start,
        solver_step_size=solver_step_size,
        collision_tolerance=collision_tolerance,
        impulse_strength=impulse_strength,
        upward_bias=upward_bias,
        align_to_surface=align_to_surface,
        friction=friction,
        bounciness=bounciness,
        max_pieces=max_pieces,
        display_materials=display_materials,
        source_patches=source_patches,
        source_patch_visuals=source_patch_visuals,
        show_impact_marker=show_impact_marker,
        retire_source_dynamics=retire_source_dynamics,
        auto_prepare_pieces=False,
        prepare_pattern=pattern,
        prepare_cells_x=cells_x,
        prepare_cells_y=cells_y,
        prepare_cells_z=cells_z,
        prepare_proxy_x=proxy_x,
        prepare_proxy_y=proxy_y,
        prepare_proxy_z=proxy_z,
        prepare_sites=sites,
        prepare_sectors=sectors,
        prepare_slice_angle=slice_angle,
        prepare_seed=seed,
        prepare_mesh_occupancy=mesh_occupancy,
        prepare_proxy_backend=proxy_backend,
        prepare_coacd_threshold=coacd_threshold,
        prepare_coacd_max_hulls=coacd_max_hulls,
        prepare_coacd_preprocess_mode=coacd_preprocess_mode,
        prepare_coacd_preprocess_resolution=coacd_preprocess_resolution,
    )
    cmds.select(asset, replace=True)
    return asset


def rigid_bodies_for_nodes(nodes: Sequence[str]) -> List[str]:
    """Return rigidBody nodes connected to the given transforms/shapes."""

    rigid_bodies: List[str] = []
    seen = set()

    def _append(node: str) -> bool:
        if (
            node
            and cmds.objExists(node)
            and _node_type(node) in ("rigidBody", "bulletRigidBodyShape")
            and node not in seen
        ):
            seen.add(node)
            rigid_bodies.append(str(node))
            return True
        return False

    for node in nodes:
        if not cmds.objExists(node):
            continue

        if _node_type(node) in ("rigidBody", "bulletRigidBodyShape"):
            _append(node)
            continue

        cached_rigid_body = str(_get_attr_if_exists(node, "bfxRigidBodyNode", "") or "")
        if _append(cached_rigid_body):
            continue

        query_node = node
        if _node_type(query_node) == "mesh":
            parents = cmds.listRelatives(query_node, parent=True, fullPath=False) or []
            query_node = parents[0] if parents else query_node

        try:
            _append(cmds.rigidBody(query_node, query=True, name=True))
        except RuntimeError:
            pass

        connected = cmds.listConnections(query_node) or []
        shapes = cmds.listRelatives(node, shapes=True, fullPath=False) or []
        for shape in shapes:
            _append(str(shape))
            connected.extend(cmds.listConnections(shape) or [])
        for rb in connected:
            _append(rb)
    return rigid_bodies


def retire_rigid_bodies_for_nodes(nodes: Sequence[str]) -> List[str]:
    """Delete Maya rigid bodies attached to source objects being replaced."""

    rigid_bodies = rigid_bodies_for_nodes(nodes)
    if rigid_bodies:
        driven_helpers: List[str] = []
        for rigid_body in rigid_bodies:
            if _node_type(rigid_body) == "bulletRigidBodyShape":
                driven_helpers.extend(
                    str(node)
                    for node in (cmds.listConnections(rigid_body, type="pairBlend") or [])
                )
        try:
            cmds.delete(list(dict.fromkeys(rigid_bodies + driven_helpers)))
        except RuntimeError:
            pass
    for node in nodes:
        if cmds.objExists(node):
            _set_attr_if_exists(node, "isDrivenBySimulation", False)
            _set_attr_if_exists(node, "bfxRigidBodyNode", "")
    return rigid_bodies


def rigid_body_motion_for_nodes(nodes: Sequence[str]) -> Dict[str, Any]:
    """Capture the current linear/angular motion of the first attached rigid body."""

    rigid_bodies = rigid_bodies_for_nodes(nodes)
    if not rigid_bodies:
        return {
            "rigid_body": "",
            "linear_velocity": (0.0, 0.0, 0.0),
            "angular_velocity": (0.0, 0.0, 0.0),
        }

    rigid_body = rigid_bodies[0]
    if _node_type(rigid_body) == "bulletRigidBodyShape":
        def _bullet_vector(prefix: str) -> Tuple[float, float, float]:
            return tuple(
                float(_get_attr_if_exists(rigid_body, prefix + axis, 0.0) or 0.0)
                for axis in "XYZ"
            )

        return {
            "rigid_body": rigid_body,
            "linear_velocity": _bullet_vector("initialVelocity"),
            "angular_velocity": _bullet_vector("initialAngularVelocity"),
        }
    current_time = float(cmds.currentTime(query=True))
    solver_starts = [
        float(_get_attr_if_exists(solver, "startTime", current_time) or current_time)
        for solver in (cmds.ls(type="rigidSolver") or [])
    ]
    at_initial_state = bool(solver_starts) and current_time <= min(solver_starts) + 1.0e-6
    linear_prefix = "initialVelocity" if at_initial_state else "velocity"
    angular_prefix = "initialSpin" if at_initial_state else "spin"

    def _vector(prefix: str) -> Tuple[float, float, float]:
        return (
            float(_get_attr_if_exists(rigid_body, prefix + "X", 0.0) or 0.0),
            float(_get_attr_if_exists(rigid_body, prefix + "Y", 0.0) or 0.0),
            float(_get_attr_if_exists(rigid_body, prefix + "Z", 0.0) or 0.0),
        )

    return {
        "rigid_body": rigid_body,
        "linear_velocity": _vector(linear_prefix),
        "angular_velocity": _vector(angular_prefix),
    }


def ensure_ground_collider(
    name: str = DEFAULT_GROUND,
    size: float = 20.0,
    y: float = 0.0,
    friction: float = 0.5,
    bounciness: float = 0.15,
    physics_backend: str = "legacy",
) -> str:
    """Create or reuse a passive rigid-body ground plane."""

    if cmds.objExists(name):
        ground = name
    else:
        ground = cmds.polyPlane(width=float(size), height=float(size), name=name)[0]
        _add_bool_attr_if_missing(ground, "bfxGroundCollider", True)
    cmds.setAttr(ground + ".translateY", float(y))

    rigid_bodies = rigid_bodies_for_nodes([ground])
    if rigid_bodies:
        rb = rigid_bodies[0]
    else:
        if physics_backend == "bullet":
            from maya.app.mayabullet import BulletUtils, RigidBody

            BulletUtils.checkPluginLoaded()
            previous_selection = cmds.ls(selection=True) or []
            try:
                cmds.select(ground, replace=True)
                created = RigidBody.CreateRigidBody.command(
                    colliderShapeType=RigidBody.eShapeType.kColliderPlane,
                    bodyType=RigidBody.eBodyType.kStaticBody,
                    friction=float(friction),
                    restitution=float(bounciness),
                    autoFit=True,
                )
                rb = str(created[-1]) if created else ""
            finally:
                cmds.select(previous_selection, replace=True) if previous_selection else cmds.select(clear=True)
        else:
            rb = cmds.rigidBody(ground, passive=True)

    if rb:
        if _node_type(rb) == "bulletRigidBodyShape":
            _set_attr_if_exists(rb, "friction", float(friction))
            _set_attr_if_exists(rb, "restitution", float(bounciness))
        else:
            _set_attr_if_exists(rb, "staticFriction", float(friction))
            _set_attr_if_exists(rb, "dynamicFriction", float(friction))
            _set_attr_if_exists(rb, "bounciness", float(bounciness))
    return ground


def ensure_gravity_field(
    name: str = DEFAULT_GRAVITY,
    magnitude: float = 9.8,
) -> str:
    """Create or reuse a downward Maya gravity field."""

    if cmds.objExists(name):
        gravity = name
    else:
        previous_selection = cmds.ls(selection=True) or []
        try:
            cmds.select(clear=True)
            created = _as_list(cmds.gravity(name=name, magnitude=float(magnitude)))
            gravity = name if cmds.objExists(name) else str(created[0])
        finally:
            if previous_selection:
                cmds.select(previous_selection, replace=True)
            else:
                cmds.select(clear=True)
    _set_attr_if_exists(gravity, "magnitude", float(magnitude))
    _set_attr_if_exists(gravity, "attenuation", 0.0)
    _set_attr_if_exists(gravity, "directionX", 0.0)
    _set_attr_if_exists(gravity, "directionY", -1.0)
    _set_attr_if_exists(gravity, "directionZ", 0.0)
    return gravity


def connect_gravity_to_rigid_bodies(rigid_bodies: Sequence[str], gravity: str) -> None:
    """Connect a gravity field to active rigid bodies, ignoring existing links."""

    gravity_family = _scene_node_family(gravity)
    for rb in rigid_bodies:
        connections = (cmds.listConnections(rb, source=True, destination=True) or [])
        if any(_scene_node_family(node).intersection(gravity_family) for node in connections):
            continue
        try:
            cmds.connectDynamic(rb, fields=gravity)
        except RuntimeError:
            pass


def configure_playback_scene(
    start_frame: float = 1.0,
    end_frame: float = 120.0,
    reset_to_start: bool = True,
    solver_step_size: float = 0.03,
    collision_tolerance: float = 0.02,
    solver_method: int = 2,
    physics_backend: str = "legacy",
) -> List[str]:
    """Set timeline and legacy rigid-solver defaults for predictable playback."""

    start = float(start_frame)
    end = max(float(end_frame), start)
    current_time = float(cmds.currentTime(query=True))
    cmds.playbackOptions(
        minTime=start,
        animationStartTime=start,
        maxTime=end,
        animationEndTime=end,
    )
    if reset_to_start:
        cmds.currentTime(start, edit=True)

    if physics_backend == "bullet":
        return [str(node) for node in (cmds.ls(type="bulletSolverShape") or [])]
    solvers = [str(node) for node in (cmds.ls(type="rigidSolver") or [])]
    for solver in solvers:
        _set_attr_if_exists(solver, "state", True)
        _set_attr_if_exists(solver, "current", True)
        if reset_to_start:
            _set_attr_if_exists(solver, "startTime", start)
            _set_attr_if_exists(solver, "currentTime", start)
        _set_attr_if_exists(solver, "stepSize", max(float(solver_step_size), 0.001))
        _set_attr_if_exists(solver, "collisionTolerance", max(float(collision_tolerance), 0.0001))
        _set_attr_if_exists(solver, "solverMethod", int(solver_method))
        _set_attr_if_exists(solver, "friction", True)
    if not reset_to_start and abs(float(cmds.currentTime(query=True)) - current_time) > 1.0e-6:
        cmds.currentTime(current_time, edit=True)
    return solvers


def _world_center(node: str) -> Tuple[float, float, float]:
    bbox = cmds.exactWorldBoundingBox(node)
    return (
        (bbox[0] + bbox[3]) * 0.5,
        (bbox[1] + bbox[4]) * 0.5,
        (bbox[2] + bbox[5]) * 0.5,
    )


def _normalized(vector: Sequence[float]) -> Tuple[float, float, float]:
    length = sum(float(v) * float(v) for v in vector) ** 0.5
    if length <= 1.0e-8:
        return (0.0, 1.0, 0.0)
    return (float(vector[0]) / length, float(vector[1]) / length, float(vector[2]) / length)


def configure_piece_dynamics(
    pieces: Sequence[str],
    impact_point: Sequence[float],
    gravity: Optional[str] = None,
    impulse_strength: float = 0.0,
    upward_bias: float = 0.35,
    friction: float = 0.5,
    bounciness: float = 0.15,
    inherited_linear_velocity: Sequence[float] = (0.0, 0.0, 0.0),
    inherited_angular_velocity: Sequence[float] = (0.0, 0.0, 0.0),
) -> List[str]:
    """Configure rigid-body attributes on generated pieces."""

    rigid_bodies = rigid_bodies_for_nodes(pieces)
    if gravity:
        connect_gravity_to_rigid_bodies(rigid_bodies, gravity)

    piece_to_rigid = {}
    for piece in pieces:
        connected = rigid_bodies_for_nodes([piece])
        if connected:
            piece_to_rigid[piece] = connected[0]

    for piece, rb in piece_to_rigid.items():
        is_bullet = _node_type(rb) == "bulletRigidBodyShape"
        if is_bullet:
            _set_attr_if_exists(rb, "friction", float(friction))
            _set_attr_if_exists(rb, "restitution", float(bounciness))
        else:
            _set_attr_if_exists(rb, "staticFriction", float(friction))
            _set_attr_if_exists(rb, "dynamicFriction", float(friction))
            _set_attr_if_exists(rb, "bounciness", float(bounciness))
        linear_velocity = (
            float(inherited_linear_velocity[0]),
            float(inherited_linear_velocity[1]),
            float(inherited_linear_velocity[2]),
        )
        angular_velocity = (
            float(inherited_angular_velocity[0]),
            float(inherited_angular_velocity[1]),
            float(inherited_angular_velocity[2]),
        )
        if impulse_strength:
            center = _world_center(piece)
            direction = _normalized(
                (
                    center[0] - float(impact_point[0]),
                    center[1] - float(impact_point[1]) + float(upward_bias),
                    center[2] - float(impact_point[2]),
                )
            )
            impulse = tuple(component * float(impulse_strength) for component in direction)
            linear_velocity = tuple(linear_velocity[i] + impulse[i] for i in range(3))
            _set_attr_if_exists(rb, "impulseX", impulse[0])
            _set_attr_if_exists(rb, "impulseY", impulse[1])
            _set_attr_if_exists(rb, "impulseZ", impulse[2])
            _set_attr_if_exists(rb, "impulsePositionX", float(impact_point[0]))
            _set_attr_if_exists(rb, "impulsePositionY", float(impact_point[1]))
            _set_attr_if_exists(rb, "impulsePositionZ", float(impact_point[2]))
        _set_attr_if_exists(rb, "initialVelocityX", linear_velocity[0])
        _set_attr_if_exists(rb, "initialVelocityY", linear_velocity[1])
        _set_attr_if_exists(rb, "initialVelocityZ", linear_velocity[2])
        angular_prefix = "initialAngularVelocity" if is_bullet else "initialSpin"
        _set_attr_if_exists(rb, angular_prefix + "X", angular_velocity[0])
        _set_attr_if_exists(rb, angular_prefix + "Y", angular_velocity[1])
        _set_attr_if_exists(rb, angular_prefix + "Z", angular_velocity[2])
    return rigid_bodies


def create_active_rigid_bodies(
    pieces: Sequence[str],
    density: float = 1.0,
    physics_backend: str = "legacy",
) -> List[str]:
    """Create Maya rigid bodies after the native fracture command completes.

    Keeping this outside ``bfxFracture`` avoids re-entering Maya's legacy
    dynamics/undo commands from inside an MPxCommand invoked by a tool callback.
    """

    valid_pieces = [str(piece) for piece in pieces if cmds.objExists(piece)]
    if not valid_pieces:
        return []
    previous_selection = cmds.ls(selection=True) or []
    created: List[str] = []
    try:
        for piece in valid_pieces:
            cmds.select(piece, replace=True)
            direct_shapes = cmds.listRelatives(
                piece,
                shapes=True,
                fullPath=True,
                type="mesh",
            ) or []
            if not direct_shapes:
                continue
            collision_target = str(direct_shapes[0])
            internal_contacts = int(
                _get_attr_if_exists(piece, "bfxInternalContactFaceCount", 0) or 0
            )
            proxy_boundary_edges = int(
                _get_attr_if_exists(piece, "bfxProxyBoundaryEdgeCount", 0) or 0
            )
            repaired_proxy_count = int(
                _get_attr_if_exists(piece, "bfxRepairedOpenProxyCount", 0) or 0
            )
            use_box_standin = (
                internal_contacts > 0
                or proxy_boundary_edges > 0
                or repaired_proxy_count > 0
            )
            if physics_backend == "bullet":
                from maya.app.mayabullet import BulletUtils, RigidBody

                BulletUtils.checkPluginLoaded()
                volume = float(_get_attr_if_exists(piece, "bfxVolume", 1.0) or 1.0)
                mass = max(volume * float(density), 1.0e-6)
                bullet_nodes = RigidBody.CreateRigidBody.command(
                    colliderShapeType=RigidBody.eShapeType.kColliderHull,
                    bodyType=RigidBody.eBodyType.kDynamicRigidBody,
                    mass=mass,
                    autoFit=True,
                )
                rigid_body = next(
                    (str(node) for node in reversed(bullet_nodes or [])
                     if cmds.objExists(node) and _node_type(str(node)) == "bulletRigidBodyShape"),
                    "",
                )
                if rigid_body:
                    created.append(rigid_body)
                    _add_string_attr_if_missing(piece, "bfxRigidBodyStandIn", "convexHull")
                    _set_attr_if_exists(piece, "bfxRigidBodyStandIn", "convexHull")
                continue
            kwargs: Dict[str, Any] = {"active": True}
            if use_box_standin:
                # Closed multi-convex display meshes can contain coincident
                # internal shells. Maya's legacy ODE mesh collider rejects
                # those as lamina faces, so use its safe stand-in collider.
                kwargs["standInObject"] = "cube"
            # Target the direct proxy shape, not the piece transform: the
            # transform may also contain hidden source-debug children whose
            # intentionally open patches Maya's rigidBody command would scan
            # and reject before honoring the collision mesh.
            rigid_body = _as_list(cmds.rigidBody(collision_target, **kwargs))
            if rigid_body:
                created.append(str(rigid_body[0]))
                _add_string_attr_if_missing(
                    piece,
                    "bfxRigidBodyStandIn",
                    "cube" if use_box_standin else "mesh",
                )
                _set_attr_if_exists(
                    piece,
                    "bfxRigidBodyStandIn",
                    "cube" if use_box_standin else "mesh",
                )
    finally:
        if previous_selection:
            cmds.select(previous_selection, replace=True)
        else:
            cmds.select(clear=True)

    rigid_bodies = rigid_bodies_for_nodes(valid_pieces)
    for piece in valid_pieces:
        connected = rigid_bodies_for_nodes([piece])
        if not connected:
            continue
        rigid_body = connected[0]
        volume = float(_get_attr_if_exists(piece, "bfxVolume", 1.0) or 1.0)
        world_volume_scale = 1.0
        try:
            from maya.api import OpenMaya as om

            selection = om.MSelectionList()
            selection.add(piece)
            determinant = float(selection.getDagPath(0).inclusiveMatrix().det4x4())
            world_volume_scale = max(abs(determinant), 1.0e-12)
        except (RuntimeError, ValueError):
            pass
        baked_volume_scale = float(
            _get_attr_if_exists(piece, "bfxBakedVolumeScale", 1.0) or 1.0
        )
        world_volume_scale *= max(abs(baked_volume_scale), 1.0e-12)
        mass = max(volume * world_volume_scale * float(density), 1.0e-6)
        _set_attr_if_exists(rigid_body, "mass", mass)
        _add_double_attr_if_missing(piece, "bfxRigidBodyMass", mass)
        _set_attr_if_exists(piece, "bfxRigidBodyMass", mass)
        _add_string_attr_if_missing(piece, "bfxRigidBodyNode", rigid_body)
        _set_attr_if_exists(piece, "bfxRigidBodyNode", rigid_body)
    return rigid_bodies or [node for node in created if cmds.objExists(node)]


def bake_fracture_group_transform_for_dynamics(
    fracture_group: str,
    pieces: Sequence[str],
) -> List[str]:
    """Bake inherited source scale into shards before creating rigid bodies."""

    valid_pieces = [str(piece) for piece in pieces if cmds.objExists(piece)]
    if not fracture_group or not cmds.objExists(fracture_group) or not valid_pieces:
        return valid_pieces

    matrix = cmds.xform(fracture_group, query=True, worldSpace=True, matrix=True)
    identity = (
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0,
    )
    if all(abs(float(matrix[index]) - identity[index]) <= 1.0e-10 for index in range(16)):
        _add_bool_attr_if_missing(fracture_group, "bfxOutputTransformBaked", False)
        return valid_pieces

    previous_selection = cmds.ls(selection=True) or []
    try:
        # Maya's legacy rigidBody node evaluates scaled parents inconsistently.
        # Preserve each child's world transform, bake only inherited scale into
        # all descendant mesh shapes, reset the empty group, then reparent.
        baked_volume_scale = 1.0
        try:
            from maya.api import OpenMaya as om

            baked_volume_scale = max(abs(float(om.MMatrix(matrix).det4x4())), 1.0e-12)
        except (RuntimeError, ValueError):
            pass
        for piece in valid_pieces:
            cmds.parent(piece, world=True, absolute=True)
            cmds.makeIdentity(
                piece,
                apply=True,
                translate=False,
                rotate=False,
                scale=True,
            )
            _add_double_attr_if_missing(
                piece,
                "bfxBakedVolumeScale",
                baked_volume_scale,
            )
        cmds.xform(fracture_group, worldSpace=True, matrix=list(identity))
        for piece in valid_pieces:
            cmds.parent(piece, fracture_group, absolute=True)
        _add_bool_attr_if_missing(fracture_group, "bfxOutputTransformBaked", True)
    finally:
        if previous_selection:
            cmds.select(previous_selection, replace=True)
        else:
            cmds.select(clear=True)
    return valid_pieces


def ensure_physics_scene(
    create_ground: bool = True,
    ground_name: str = DEFAULT_GROUND,
    ground_size: float = 20.0,
    ground_y: float = 0.0,
    gravity: bool = True,
    gravity_name: str = DEFAULT_GRAVITY,
    gravity_magnitude: float = 9.8,
    friction: float = 0.5,
    bounciness: float = 0.15,
    physics_backend: str = "legacy",
) -> Tuple[Optional[str], Optional[str]]:
    """Create reusable passive ground and gravity field for fracture playback."""

    ground = None
    gravity_field = None
    if create_ground:
        ground = ensure_ground_collider(
            name=ground_name,
            size=ground_size,
            y=ground_y,
            friction=friction,
            bounciness=bounciness,
            physics_backend=physics_backend,
        )
    if gravity:
        if physics_backend == "bullet":
            from maya.app.mayabullet import BulletUtils

            BulletUtils.checkPluginLoaded()
            gravity_field = str(BulletUtils.getSolver())
            _set_attr_if_exists(gravity_field, "gravityX", 0.0)
            _set_attr_if_exists(gravity_field, "gravityY", -abs(float(gravity_magnitude)))
            _set_attr_if_exists(gravity_field, "gravityZ", 0.0)
        else:
            gravity_field = ensure_gravity_field(name=gravity_name, magnitude=gravity_magnitude)
    return ground, gravity_field


def solver_settings_summary() -> List[Dict[str, Any]]:
    """Return current legacy and Bullet solver settings for session status."""

    summaries: List[Dict[str, Any]] = []
    for solver in cmds.ls(type="rigidSolver") or []:
        summaries.append(
            {
                "node": str(solver),
                "start_time": float(_get_attr_if_exists(solver, "startTime", 0.0) or 0.0),
                "current_time": float(_get_attr_if_exists(solver, "currentTime", 0.0) or 0.0),
                "step_size": float(_get_attr_if_exists(solver, "stepSize", 0.0) or 0.0),
                "collision_tolerance": float(
                    _get_attr_if_exists(solver, "collisionTolerance", 0.0) or 0.0
                ),
                "solver_method": int(_get_attr_if_exists(solver, "solverMethod", 0) or 0),
            }
        )
    for solver in cmds.ls(type="bulletSolverShape") or []:
        summaries.append(
            {
                "node": str(solver),
                "backend": "bullet",
                "start_time": float(_get_attr_if_exists(solver, "startTime", 0.0) or 0.0),
                "current_time": float(_get_attr_if_exists(solver, "currentTime", 0.0) or 0.0),
                "gravity": tuple(
                    float(_get_attr_if_exists(solver, "gravity" + axis, 0.0) or 0.0)
                    for axis in "XYZ"
                ),
            }
        )
    return summaries


def playback_settings_summary() -> Dict[str, Any]:
    """Return timeline and solver settings for the current Maya scene."""

    return {
        "min_time": float(cmds.playbackOptions(query=True, minTime=True)),
        "max_time": float(cmds.playbackOptions(query=True, maxTime=True)),
        "animation_start": float(cmds.playbackOptions(query=True, animationStartTime=True)),
        "animation_end": float(cmds.playbackOptions(query=True, animationEndTime=True)),
        "current_time": float(cmds.currentTime(query=True)),
        "solvers": solver_settings_summary(),
    }


def runtime_settings_for_fracture_set(fracture_set: Optional[str] = None) -> Dict[str, float]:
    """Return the last runtime tuning values stored on a fracture set."""

    fracture_set = ensure_fracture_set(fracture_set)
    return {
        "ground_size": float(_get_attr_if_exists(fracture_set, "bfxRuntimeGroundSize", 0.0) or 0.0),
        "ground_y": float(_get_attr_if_exists(fracture_set, "bfxRuntimeGroundY", 0.0) or 0.0),
        "gravity_magnitude": float(
            _get_attr_if_exists(fracture_set, "bfxRuntimeGravityMagnitude", 0.0) or 0.0
        ),
        "playback_start": float(_get_attr_if_exists(fracture_set, "bfxRuntimePlaybackStart", 1.0) or 1.0),
        "playback_end": float(_get_attr_if_exists(fracture_set, "bfxRuntimePlaybackEnd", 120.0) or 120.0),
        "solver_step_size": float(
            _get_attr_if_exists(fracture_set, "bfxRuntimeSolverStepSize", 0.03) or 0.03
        ),
        "collision_tolerance": float(
            _get_attr_if_exists(fracture_set, "bfxRuntimeCollisionTolerance", 0.02) or 0.02
        ),
        "friction": float(_get_attr_if_exists(fracture_set, "bfxRuntimeFriction", 0.5) or 0.5),
        "bounciness": float(_get_attr_if_exists(fracture_set, "bfxRuntimeBounciness", 0.15) or 0.15),
    }


def _piece_positions(pieces: Sequence[str]) -> Dict[str, Tuple[float, float, float]]:
    positions: Dict[str, Tuple[float, float, float]] = {}
    for piece in pieces:
        if not cmds.objExists(piece):
            continue
        translation = cmds.xform(piece, query=True, worldSpace=True, translation=True)
        positions[str(piece)] = (float(translation[0]), float(translation[1]), float(translation[2]))
    return positions


def store_piece_initial_transforms(pieces: Sequence[str]) -> None:
    """Store current piece transforms so BFX playback reset can restore them."""

    for piece in pieces:
        if not cmds.objExists(piece):
            continue
        translation = cmds.xform(piece, query=True, worldSpace=True, translation=True)
        rotation = cmds.xform(piece, query=True, worldSpace=True, rotation=True)
        _add_double_attr_if_missing(piece, "bfxInitialTranslateX", float(translation[0]))
        _add_double_attr_if_missing(piece, "bfxInitialTranslateY", float(translation[1]))
        _add_double_attr_if_missing(piece, "bfxInitialTranslateZ", float(translation[2]))
        _add_double_attr_if_missing(piece, "bfxInitialRotateX", float(rotation[0]))
        _add_double_attr_if_missing(piece, "bfxInitialRotateY", float(rotation[1]))
        _add_double_attr_if_missing(piece, "bfxInitialRotateZ", float(rotation[2]))


def restore_piece_initial_transforms(pieces: Sequence[str]) -> List[str]:
    """Restore BFX piece transforms captured at creation time."""

    restored: List[str] = []
    for piece in pieces:
        if not cmds.objExists(piece) or not cmds.attributeQuery("bfxInitialTranslateX", node=piece, exists=True):
            continue
        translation = (
            float(_get_attr_if_exists(piece, "bfxInitialTranslateX", 0.0) or 0.0),
            float(_get_attr_if_exists(piece, "bfxInitialTranslateY", 0.0) or 0.0),
            float(_get_attr_if_exists(piece, "bfxInitialTranslateZ", 0.0) or 0.0),
        )
        rotation = (
            float(_get_attr_if_exists(piece, "bfxInitialRotateX", 0.0) or 0.0),
            float(_get_attr_if_exists(piece, "bfxInitialRotateY", 0.0) or 0.0),
            float(_get_attr_if_exists(piece, "bfxInitialRotateZ", 0.0) or 0.0),
        )
        cmds.xform(piece, worldSpace=True, translation=translation)
        cmds.xform(piece, worldSpace=True, rotation=rotation)
        restored.append(str(piece))
    return restored


def rebuild_rigid_bodies_for_pieces(
    pieces: Sequence[str],
    gravity: Optional[str] = None,
    friction: float = 0.5,
    bounciness: float = 0.15,
) -> List[str]:
    """Recreate active rigid bodies after a BFX transform reset."""

    rebuilt: List[str] = []
    for piece in pieces:
        if not cmds.objExists(piece):
            continue
        old_rigid_bodies = rigid_bodies_for_nodes([piece])
        old_rb = old_rigid_bodies[0] if old_rigid_bodies else ""
        mass = float(_get_attr_if_exists(piece, "bfxRigidBodyMass", 1.0) or 1.0)
        initial_velocity = (
            float(_get_attr_if_exists(old_rb, "initialVelocityX", 0.0) or 0.0),
            float(_get_attr_if_exists(old_rb, "initialVelocityY", 0.0) or 0.0),
            float(_get_attr_if_exists(old_rb, "initialVelocityZ", 0.0) or 0.0),
        )
        if old_rigid_bodies:
            try:
                cmds.delete(old_rigid_bodies)
            except RuntimeError:
                pass
        try:
            created = _as_list(cmds.rigidBody(piece, active=True, mass=mass))
        except RuntimeError:
            try:
                created = _as_list(cmds.rigidBody(piece, active=True))
            except RuntimeError as exc:
                cmds.warning("BFX could not rebuild rigid body for %s: %s" % (piece, exc))
                continue
        rb = str(created[0]) if created else ""
        if not rb:
            connected = rigid_bodies_for_nodes([piece])
            rb = connected[0] if connected else ""
        if not rb:
            continue
        _set_attr_if_exists(rb, "mass", mass)
        _set_attr_if_exists(rb, "staticFriction", float(friction))
        _set_attr_if_exists(rb, "dynamicFriction", float(friction))
        _set_attr_if_exists(rb, "bounciness", float(bounciness))
        _set_attr_if_exists(rb, "initialVelocityX", initial_velocity[0])
        _set_attr_if_exists(rb, "initialVelocityY", initial_velocity[1])
        _set_attr_if_exists(rb, "initialVelocityZ", initial_velocity[2])
        _add_string_attr_if_missing(piece, "bfxRigidBodyNode", rb)
        _set_attr_if_exists(piece, "bfxRigidBodyNode", rb)
        rebuilt.append(rb)
    if gravity and rebuilt:
        connect_gravity_to_rigid_bodies(rebuilt, gravity)
    return rebuilt


def reset_fracture_session_playback(fracture_set: Optional[str] = None) -> Dict[str, Any]:
    """Reset Maya playback to the fracture set's stored runtime start frame."""

    fracture_set = ensure_fracture_set(fracture_set)
    settings = runtime_settings_for_fracture_set(fracture_set)
    solvers = configure_playback_scene(
        start_frame=settings["playback_start"],
        end_frame=settings["playback_end"],
        reset_to_start=True,
        solver_step_size=settings["solver_step_size"],
        collision_tolerance=settings["collision_tolerance"],
    )
    pieces = active_pieces_for_fracture_set(fracture_set)
    restored = restore_piece_initial_transforms(pieces)
    gravity_helpers = [
        helper for helper in physics_helpers_for_fracture_set(fracture_set)
        if "gravityField" in _node_or_shape_types([helper])
    ]
    rebuilt_rigid_bodies: List[str] = []
    if bool(_get_attr_if_exists(fracture_set, "bfxExpectRigidBodies", False)):
        rebuilt_rigid_bodies = rebuild_rigid_bodies_for_pieces(
            pieces,
            gravity=gravity_helpers[0] if gravity_helpers else None,
            friction=settings["friction"],
            bounciness=settings["bounciness"],
        )
    cmds.currentTime(settings["playback_start"], edit=True)
    refresh_fracture_set(fracture_set)
    return {
        "fracture_set": fracture_set,
        "frame": float(cmds.currentTime(query=True)),
        "pieces": pieces,
        "restored_pieces": restored,
        "rebuilt_rigid_bodies": rebuilt_rigid_bodies,
        "positions": _piece_positions(pieces),
        "solvers": solvers,
        "playback": playback_settings_summary(),
        "runtime_settings": settings,
    }


def advance_fracture_session_playback(
    fracture_set: Optional[str] = None,
    frame: Optional[float] = None,
) -> Dict[str, Any]:
    """Advance Maya playback to a frame, defaulting to the stored runtime end."""

    fracture_set = ensure_fracture_set(fracture_set)
    settings = runtime_settings_for_fracture_set(fracture_set)
    target = float(frame) if frame is not None else float(settings["playback_end"])
    current = float(cmds.currentTime(query=True))
    if target > current:
        step = 1.0
        frame_value = current
        while frame_value + step < target:
            frame_value += step
            cmds.currentTime(frame_value, edit=True)
        cmds.currentTime(target, edit=True)
    else:
        cmds.currentTime(target, edit=True)
    refresh_fracture_set(fracture_set)
    pieces = active_pieces_for_fracture_set(fracture_set)
    return {
        "fracture_set": fracture_set,
        "frame": float(cmds.currentTime(query=True)),
        "pieces": pieces,
        "positions": _piece_positions(pieces),
        "playback": playback_settings_summary(),
        "runtime_settings": settings,
    }


def apply_runtime_scene_settings(
    fracture_set: Optional[str] = None,
    create_ground: bool = True,
    ground_size: float = 20.0,
    ground_y: float = 0.0,
    gravity: bool = True,
    gravity_magnitude: float = 9.8,
    setup_playback: bool = True,
    playback_start: float = 1.0,
    playback_end: float = 120.0,
    reset_to_start: bool = True,
    solver_step_size: float = 0.03,
    collision_tolerance: float = 0.02,
    friction: float = 0.5,
    bounciness: float = 0.15,
    physics_backend: str = "legacy",
) -> Dict[str, Any]:
    """Apply reusable physics/playback settings to the current fracture session."""

    fracture_set = ensure_fracture_set(fracture_set)
    physics_ground, gravity_field = ensure_physics_scene(
        create_ground=create_ground,
        ground_size=ground_size,
        ground_y=ground_y,
        gravity=gravity,
        gravity_magnitude=gravity_magnitude,
        friction=friction,
        bounciness=bounciness,
        physics_backend=physics_backend,
    )
    add_physics_helpers_to_fracture_set(fracture_set, [physics_ground, gravity_field])

    active_pieces = active_pieces_for_fracture_set(fracture_set)
    active_rigid_bodies = rigid_bodies_for_nodes(active_pieces)
    set_fracture_set_physics_expectations(
        fracture_set,
        rigid_bodies=True if active_rigid_bodies else None,
        accumulate=True,
    )
    set_fracture_set_physics_expectations(
        fracture_set,
        ground=create_ground,
        gravity=gravity,
        accumulate=False,
    )
    set_fracture_set_runtime_settings(
        fracture_set,
        ground_size=ground_size,
        ground_y=ground_y,
        gravity_magnitude=gravity_magnitude,
        playback_start=playback_start,
        playback_end=playback_end,
        solver_step_size=solver_step_size,
        collision_tolerance=collision_tolerance,
        friction=friction,
        bounciness=bounciness,
    )
    if gravity_field and active_rigid_bodies and physics_backend != "bullet":
        connect_gravity_to_rigid_bodies(active_rigid_bodies, gravity_field)
    for rb in active_rigid_bodies:
        if _node_type(rb) == "bulletRigidBodyShape":
            _set_attr_if_exists(rb, "friction", float(friction))
            _set_attr_if_exists(rb, "restitution", float(bounciness))
        else:
            _set_attr_if_exists(rb, "staticFriction", float(friction))
            _set_attr_if_exists(rb, "dynamicFriction", float(friction))
            _set_attr_if_exists(rb, "bounciness", float(bounciness))

    solvers = []
    if setup_playback:
        solvers = configure_playback_scene(
            start_frame=playback_start,
            end_frame=playback_end,
            reset_to_start=reset_to_start,
            solver_step_size=solver_step_size,
            collision_tolerance=collision_tolerance,
            physics_backend=physics_backend,
        )

    refresh_fracture_set(fracture_set)
    return {
        "fracture_set": fracture_set,
        "ground": physics_ground,
        "gravity": gravity_field,
        "active_pieces": active_pieces,
        "rigid_bodies": active_rigid_bodies,
        "solvers": solvers,
        "playback": playback_settings_summary(),
    }


def validated_recursive_source_for_piece(piece: str) -> str:
    """Return a closed visible shard surface safe to use for another generation."""

    if not cmds.objExists(piece):
        return ""
    # Manifold Boolean pieces are their own durable render solids. Preparing
    # the direct mesh preserves the exact shard for the next click; no CoACD or
    # occupancy proxy is promoted into visible geometry.
    if (
        bool(_get_attr_if_exists(piece, "bfxPersistentVisualSolid", False))
        and bool(_get_attr_if_exists(piece, "bfxVisibleMeshWatertight", False))
        and _visible_mesh_shapes(piece)
    ):
        return str(piece)
    for patch in source_patch_debug_meshes_for_piece(piece):
        if (
            _is_visible(patch)
            and bool(_get_attr_if_exists(patch, "bfxVisualWatertight", False))
            and bool(_get_attr_if_exists(piece, "bfxSourceVisualCoverageValid", False))
        ):
            return str(patch)
    return ""


def prepare_generated_pieces(
    pieces: Sequence[str],
    fracture_set: Optional[str] = None,
    pattern: str = "grid",
    cells_x: int = 2,
    cells_y: int = 1,
    cells_z: int = 1,
    proxy_x: int = 1,
    proxy_y: int = 1,
    proxy_z: int = 1,
    sites: int = 8,
    sectors: int = 8,
    slice_angle: float = 35.0,
    seed: int = 1,
    mesh_occupancy: bool = False,
    proxy_backend: str = "occupancy",
    coacd_threshold: float = 0.05,
    coacd_max_hulls: int = 32,
    coacd_preprocess_mode: str = "auto",
    coacd_preprocess_resolution: int = 50,
) -> List[str]:
    """Prepare generated piece transforms so they can be clicked/fractured later."""

    load_plugin()
    previous_selection = cmds.ls(selection=True) or []
    prepared: List[str] = []
    try:
        for piece in pieces:
            if not cmds.objExists(piece):
                continue
            if _node_type(piece) != "transform":
                parents = cmds.listRelatives(piece, parent=True, fullPath=False) or []
                piece = parents[0] if parents else piece
            if asset_for_source_object(piece):
                continue
            preparation_source = validated_recursive_source_for_piece(piece)
            if not preparation_source:
                cmds.warning(
                    "BFX skipped recursive preparation for proxy-only shard %s; "
                    "no validated source surface is available." % piece
                )
                continue
            try:
                cmds.select(preparation_source, replace=True)
                recursive_asset = prepare_selected(
                    pattern=pattern,
                    cells_x=cells_x,
                    cells_y=cells_y,
                    cells_z=cells_z,
                    proxy_x=proxy_x,
                    proxy_y=proxy_y,
                    proxy_z=proxy_z,
                    sites=sites,
                    sectors=sectors,
                    slice_angle=slice_angle,
                    seed=seed,
                    mesh_occupancy=mesh_occupancy,
                    proxy_backend=proxy_backend,
                    coacd_threshold=coacd_threshold,
                    coacd_max_hulls=coacd_max_hulls,
                    coacd_preprocess_mode=coacd_preprocess_mode,
                    coacd_preprocess_resolution=coacd_preprocess_resolution,
                )
                _add_string_attr_if_missing(recursive_asset, "bfxRecursiveOwnerPiece", piece)
                prepared.append(recursive_asset)
                if fracture_set:
                    add_assets_to_fracture_set(fracture_set, [prepared[-1]])
            except RuntimeError as exc:
                cmds.warning("BFX could not prepare generated piece %s: %s" % (piece, exc))
    finally:
        if previous_selection:
            cmds.select(previous_selection, replace=True)
        else:
            cmds.select(clear=True)
    return prepared


def fracture_asset_at_point(
    asset: str,
    point: Sequence[float],
    fracture_set: Optional[str] = None,
    impact_normal: Optional[Sequence[float]] = None,
    pattern_index: int = 0,
    radius: float = 0.5,
    rigid_bodies: bool = True,
    physics_backend: str = "legacy",
    density: float = 1.0,
    hide_source: bool = True,
    explode: float = 0.0,
    max_pieces: int = 0,
    select_result: bool = True,
    create_ground: bool = False,
    ground_name: str = DEFAULT_GROUND,
    ground_size: float = 20.0,
    ground_y: float = 0.0,
    gravity: bool = False,
    gravity_name: str = DEFAULT_GRAVITY,
    gravity_magnitude: float = 9.8,
    setup_playback: bool = True,
    playback_start: float = 1.0,
    playback_end: float = 120.0,
    reset_to_start: bool = True,
    solver_step_size: float = 0.03,
    collision_tolerance: float = 0.02,
    impulse_strength: float = 0.0,
    upward_bias: float = 0.35,
    bounciness: float = 0.15,
    friction: float = 0.5,
    display_materials: bool = True,
    source_patches: bool = False,
    source_patch_visuals: bool = False,
    show_impact_marker: bool = True,
    auto_prepare_pieces: bool = False,
    retire_source_dynamics: bool = True,
    prepare_pattern: str = "grid",
    prepare_cells_x: int = 2,
    prepare_cells_y: int = 1,
    prepare_cells_z: int = 1,
    prepare_proxy_x: int = 1,
    prepare_proxy_y: int = 1,
    prepare_proxy_z: int = 1,
    prepare_sites: int = 8,
    prepare_sectors: int = 8,
    prepare_slice_angle: float = 35.0,
    prepare_seed: int = 1,
    prepare_mesh_occupancy: bool = False,
    prepare_proxy_backend: str = "occupancy",
    prepare_coacd_threshold: float = 0.05,
    prepare_coacd_max_hulls: int = 32,
    prepare_coacd_preprocess_mode: str = "auto",
    prepare_coacd_preprocess_resolution: int = 50,
) -> List[str]:
    """Fracture an asset around a world-space impact point."""

    load_plugin()
    if len(point) < 3:
        raise ValueError("Impact point must contain x, y, z.")

    if fracture_set:
        fracture_set = ensure_fracture_set(fracture_set)
        add_assets_to_fracture_set(fracture_set, [asset])

    try:
        source_for_cleanup = source_object_for_asset(asset)
    except RuntimeError:
        source_for_cleanup = None
    recursive_owner = str(
        _get_attr_if_exists(asset, "bfxRecursiveOwnerPiece", "") or ""
    )
    if recursive_owner and not cmds.objExists(recursive_owner):
        recursive_owner = ""
    dynamics_source = recursive_owner or source_for_cleanup
    inherited_motion = rigid_body_motion_for_nodes([dynamics_source]) if dynamics_source else {
        "rigid_body": "",
        "linear_velocity": (0.0, 0.0, 0.0),
        "angular_velocity": (0.0, 0.0, 0.0),
    }
    replacing_dynamic_source = bool(inherited_motion["rigid_body"])
    effective_reset_to_start = bool(reset_to_start and not replacing_dynamic_source)

    if hide_source and retire_source_dynamics and dynamics_source:
        retire_rigid_bodies_for_nodes([dynamics_source])

    cmds.select(asset, replace=True)

    kwargs: Dict[str, Any] = {
        "patternIndex": int(pattern_index),
        "impactX": float(point[0]),
        "impactY": float(point[1]),
        "impactZ": float(point[2]),
        "radius": float(radius),
        "localizePattern": True,
        # Maya's legacy rigidBody command must run after bfxFracture returns;
        # invoking it from inside the MPxCommand can corrupt Maya's undo/DG
        # state when the command originated from a viewport context callback.
        "rigidBodies": False,
        "density": float(density),
        "hideSource": bool(hide_source),
    }
    if impact_normal is not None and len(impact_normal) >= 3:
        kwargs["normalX"] = float(impact_normal[0])
        kwargs["normalY"] = float(impact_normal[1])
        kwargs["normalZ"] = float(impact_normal[2])
    if explode:
        kwargs["explode"] = float(explode)
    if max_pieces:
        kwargs["maxPieces"] = int(max_pieces)
    if source_patch_visuals:
        kwargs["sourcePatchVisuals"] = True
    if source_patches or source_patch_visuals:
        kwargs["sourcePatches"] = True

    result = _as_list(cmds.bfxFracture(**kwargs))
    if hide_source and recursive_owner and cmds.objExists(recursive_owner):
        _set_attr_if_exists(recursive_owner, "visibility", False)
    if len(result) > 1:
        result = [str(result[0])] + bake_fracture_group_transform_for_dynamics(
            str(result[0]),
            result[1:],
        )
    physics_ground = None
    gravity_field = None
    if len(result) > 1:
        store_piece_initial_transforms(result[1:])
        if rigid_bodies:
            create_active_rigid_bodies(
                result[1:], density=density, physics_backend=physics_backend)
            _set_attr_if_exists(result[0], "bfxRigidBodies", True)
            _add_string_attr_if_missing(result[0], "bfxPhysicsBackend", physics_backend)
            _set_attr_if_exists(result[0], "bfxPhysicsBackend", physics_backend)
    if fracture_set and result:
        add_fractures_to_fracture_set(fracture_set, [result[0]])
        add_pieces_to_fracture_set(fracture_set, result[1:])
        if len(result) > 1:
            set_fracture_set_physics_expectations(
                fracture_set,
                rigid_bodies=rigid_bodies,
                ground=create_ground,
                gravity=gravity,
                accumulate=True,
            )
            if rigid_bodies or create_ground or gravity or setup_playback or impulse_strength:
                set_fracture_set_runtime_settings(
                    fracture_set,
                    ground_size=ground_size,
                    ground_y=ground_y,
                    gravity_magnitude=gravity_magnitude,
                    playback_start=playback_start,
                    playback_end=playback_end,
                    solver_step_size=solver_step_size,
                    collision_tolerance=collision_tolerance,
                    friction=friction,
                    bounciness=bounciness,
                )
    if show_impact_marker and radius > 0.0 and result:
        marker = create_impact_marker(point, radius)
        link_impact_marker_to_fracture_group(marker, str(result[0]))
        if fracture_set:
            add_impacts_to_fracture_set(fracture_set, [marker])
    if len(result) > 1 and (create_ground or gravity or impulse_strength):
        physics_ground, gravity_field = ensure_physics_scene(
            create_ground=create_ground,
            ground_name=ground_name,
            ground_size=ground_size,
            ground_y=ground_y,
            gravity=gravity,
            gravity_name=gravity_name,
            gravity_magnitude=gravity_magnitude,
            friction=friction,
            bounciness=bounciness,
            physics_backend=physics_backend,
        )
        if fracture_set:
            add_physics_helpers_to_fracture_set(fracture_set, [physics_ground, gravity_field])
    if len(result) > 1 and rigid_bodies and setup_playback:
        configure_playback_scene(
            start_frame=playback_start,
            end_frame=playback_end,
            reset_to_start=effective_reset_to_start,
            solver_step_size=solver_step_size,
            collision_tolerance=collision_tolerance,
            physics_backend=physics_backend,
        )
    if len(result) > 1 and rigid_bodies:
        configure_piece_dynamics(
            result[1:],
            point,
            gravity=gravity_field if physics_backend != "bullet" else None,
            impulse_strength=impulse_strength,
            upward_bias=upward_bias,
            friction=friction,
            bounciness=bounciness,
            inherited_linear_velocity=inherited_motion["linear_velocity"],
            inherited_angular_velocity=inherited_motion["angular_velocity"],
        )
    if display_materials and result:
        source = None
        try:
            source = source_object_for_asset(asset)
        except RuntimeError:
            source = None
        apply_display_materials(result[1:], source=source, ground=physics_ground)
    if auto_prepare_pieces and len(result) > 1:
        prepare_generated_pieces(
            result[1:],
            fracture_set=fracture_set,
            pattern=prepare_pattern,
            cells_x=prepare_cells_x,
            cells_y=prepare_cells_y,
            cells_z=prepare_cells_z,
            proxy_x=prepare_proxy_x,
            proxy_y=prepare_proxy_y,
            proxy_z=prepare_proxy_z,
            sites=prepare_sites,
            sectors=prepare_sectors,
            slice_angle=prepare_slice_angle,
            seed=prepare_seed,
            mesh_occupancy=prepare_mesh_occupancy,
            proxy_backend=prepare_proxy_backend,
            coacd_threshold=prepare_coacd_threshold,
            coacd_max_hulls=prepare_coacd_max_hulls,
            coacd_preprocess_mode=prepare_coacd_preprocess_mode,
            coacd_preprocess_resolution=prepare_coacd_preprocess_resolution,
        )
    if source_patch_visuals and len(result) > 1:
        set_source_patch_visuals_for_pieces(result[1:], enabled=True)
    if select_result and result:
        cmds.select(result[0], replace=True)
    return [str(item) for item in result]


def fracture_result_feedback(
    result: Sequence[str],
    fracture_set: Optional[str] = None,
) -> str:
    """Return a compact artist-facing status line for a fracture result."""

    result_nodes = [str(node) for node in result if node]
    piece_count = max(len(result_nodes) - 1, 0)
    parts = ["BFX fracture: %d piece(s)" % piece_count]
    if result_nodes and cmds.objExists(result_nodes[0]):
        elapsed = _get_attr_if_exists(result_nodes[0], "bfxElapsedMs", None)
        if elapsed is not None:
            parts.append("%.2f ms" % float(elapsed))
        clip_tests = _get_attr_if_exists(result_nodes[0], "bfxClipTests", None)
        broadphase_skips = _get_attr_if_exists(result_nodes[0], "bfxBroadPhaseSkips", None)
        if clip_tests is not None:
            parts.append("clips=%d" % int(clip_tests))
        if broadphase_skips is not None:
            parts.append("skips=%d" % int(broadphase_skips))
    closed_proxy_fallbacks = sum(
        1
        for piece in result_nodes[1:]
        if cmds.objExists(piece)
        and str(_get_attr_if_exists(piece, "bfxInteriorVisualMode", "") or "")
        == "closedProxyFallback"
    )
    if closed_proxy_fallbacks:
        parts.append("closed-proxy fallback=%d" % closed_proxy_fallbacks)

    if fracture_set and cmds.objExists(fracture_set):
        summary = fracture_set_summary(fracture_set)
        parts.append("active=%d" % len(summary["active_pieces"]))
        parts.append("retired=%d" % len(summary["retired_pieces"]))
        if summary["last_impact_markers"]:
            marker = summary["last_impact_markers"][-1]
            position = marker["position"]
            parts.append("radius=%.3f" % float(marker["radius"]))
            parts.append(
                "hit=(%.3f,%.3f,%.3f)"
                % (float(position[0]), float(position[1]), float(position[2]))
            )
        parts.append("warnings=%d" % len(summary["warnings"]))

    return " | ".join(parts)


def click_context_status(context_name: str = DEFAULT_CONTEXT) -> str:
    """Return a compact description of the active click-fracture configuration."""

    options = _CONTEXT_OPTIONS.get(context_name)
    if options is None:
        try:
            context_name = str(cmds.currentCtx())
            options = _CONTEXT_OPTIONS.get(context_name)
        except RuntimeError:
            options = None
    if options is None:
        return "BFX click fracture is not configured."
    visual_mode = "welded source" if options.source_patch_visuals else "proxy"
    physics_mode = "rigid+gravity" if options.rigid_bodies and options.gravity else (
        "rigid" if options.rigid_bodies else "static"
    )
    recursive_mode = "validated-eager" if options.auto_prepare_pieces else "validated-only"
    max_pieces = str(options.max_pieces) if options.max_pieces > 0 else "unlimited"
    parts = [
        "BFX click fracture armed",
        "radius=%.3f" % float(options.radius),
        "max=%s" % max_pieces,
        "visual=%s" % visual_mode,
        "physics=%s" % physics_mode,
        "impulse=%.3f" % float(options.impulse_strength),
        "recursive=%s" % recursive_mode,
        "surfaceAlign=%s" % ("on" if options.align_to_surface else "off"),
    ]
    if options.fracture_set and cmds.objExists(options.fracture_set):
        parts.append("active=%d" % len(active_pieces_for_fracture_set(options.fracture_set)))
    return " | ".join(parts)


def show_click_context_status(context_name: str = DEFAULT_CONTEXT) -> str:
    """Show and return the current click-fracture configuration."""

    message = click_context_status(context_name)
    try:
        cmds.inViewMessage(assistMessage=message, position="topCenter", fade=True)
    except RuntimeError:
        pass
    print(message)
    return message


def _ray_from_screen(x: int, y: int):
    from maya.api import OpenMaya as om
    from maya.api import OpenMayaUI as omui

    view = omui.M3dView.active3dView()
    source = om.MPoint()
    direction = om.MVector()
    view.viewToWorld(int(x), int(y), source, direction)
    return om.MFloatPoint(source), om.MFloatVector(direction.normal())


def _closest_mesh_intersection(mesh: str, ray_source, ray_direction):
    from maya.api import OpenMaya as om

    selection = om.MSelectionList()
    selection.add(mesh)
    dag = selection.getDagPath(0)
    if dag.node().hasFn(om.MFn.kTransform):
        dag.extendToShape()

    mesh_fn = om.MFnMesh(dag)
    hit = mesh_fn.closestIntersection(
        ray_source,
        ray_direction,
        om.MSpace.kWorld,
        1.0e8,
        False,
    )
    return hit


def _closest_mesh_hit(mesh: str, ray_source, ray_direction) -> Optional[Tuple[float, float, float]]:
    hit = _closest_mesh_intersection(mesh, ray_source, ray_direction)
    if not hit:
        return None
    hit_point = hit[0]
    return (float(hit_point.x), float(hit_point.y), float(hit_point.z))


def _closest_hit_for_meshes(meshes: Sequence[str], ray_source, ray_direction):
    best_record = None
    best_param: Optional[float] = None
    for mesh in meshes:
        hit = _closest_mesh_intersection(mesh, ray_source, ray_direction)
        if not hit:
            continue
        hit_param = float(hit[1])
        if best_param is None or hit_param < best_param:
            best_record = (hit, mesh)
            best_param = hit_param
    return best_record


def _world_normal_for_mesh_hit(mesh: str, hit) -> Tuple[float, float, float]:
    from maya.api import OpenMaya as om

    selection = om.MSelectionList()
    selection.add(mesh)
    dag = selection.getDagPath(0)
    if dag.node().hasFn(om.MFn.kTransform):
        dag.extendToShape()
    mesh_fn = om.MFnMesh(dag)
    normal = mesh_fn.getPolygonNormal(int(hit[2]), om.MSpace.kWorld)
    normalized = _normalized((float(normal.x), float(normal.y), float(normal.z)))
    return normalized


def impact_from_screen(asset: str, x: int, y: int) -> Tuple[float, float, float]:
    """Raycast the asset source mesh from a viewport screen position."""

    source_object = source_object_for_asset(asset)
    meshes = _visible_mesh_dags_for_object(source_object)
    ray_source, ray_direction = _ray_from_screen(x, y)
    record = _closest_hit_for_meshes(meshes, ray_source, ray_direction)
    if record is None:
        raise RuntimeError("No hit on source mesh %s." % source_object)
    hit, _mesh = record
    hit_point = hit[0]
    return (float(hit_point.x), float(hit_point.y), float(hit_point.z))


def impact_and_normal_from_screen(
    asset: str,
    x: int,
    y: int,
) -> Tuple[Tuple[float, float, float], Tuple[float, float, float]]:
    """Raycast a prepared asset and return world-space hit position and face normal."""

    source_object = source_object_for_asset(asset)
    ray_source, ray_direction = _ray_from_screen(x, y)
    record = _closest_hit_for_meshes(
        _visible_mesh_dags_for_object(source_object),
        ray_source,
        ray_direction,
    )
    if record is None:
        raise RuntimeError("No hit on source mesh %s." % source_object)
    hit, mesh = record
    hit_point = hit[0]
    return (
        (float(hit_point.x), float(hit_point.y), float(hit_point.z)),
        _world_normal_for_mesh_hit(mesh, hit),
    )


def asset_hit_from_screen(
    x: int,
    y: int,
    assets: Optional[Sequence[str]] = None,
) -> Tuple[str, Tuple[float, float, float]]:
    """Return the closest prepared asset hit by a viewport screen position."""

    ray_source, ray_direction = _ray_from_screen(x, y)
    best_asset = ""
    best_point: Optional[Tuple[float, float, float]] = None
    best_param: Optional[float] = None

    for asset in assets or prepared_assets():
        if not cmds.objExists(asset):
            continue
        try:
            source_object = source_object_for_asset(asset)
            if not _is_visible(source_object):
                continue
            record = _closest_hit_for_meshes(_visible_mesh_dags_for_object(source_object), ray_source, ray_direction)
        except RuntimeError:
            continue
        if not record:
            continue
        hit, _mesh = record

        hit_point = hit[0]
        hit_param = float(hit[1])
        if best_param is None or hit_param < best_param:
            best_asset = asset
            best_param = hit_param
            best_point = (float(hit_point.x), float(hit_point.y), float(hit_point.z))

    if not best_asset or best_point is None:
        raise RuntimeError("No prepared BFX asset was hit.")

    return best_asset, best_point


def ensure_asset_for_fracture_target(
    source_object: str,
    options: ClickFractureOptions,
) -> str:
    """Return a source's prepared asset, creating it on first fracture click."""

    asset = asset_for_source_object(source_object)
    if asset:
        return asset

    preparation_source = source_object
    recursive_owner = ""
    is_generated_piece = bool(
        cmds.objExists(source_object)
        and cmds.attributeQuery("bfxPieceId", node=source_object, exists=True)
    )
    if is_generated_piece:
        validated_visual = validated_recursive_source_for_piece(source_object)
        if validated_visual:
            preparation_source = validated_visual
            recursive_owner = source_object
        else:
            raise RuntimeError(
                "Recursive fracture is unavailable for this proxy-only shard. "
                "BFX will not voxelize or re-decompose collision geometry because that "
                "changes the visible object. Click a shard with a validated source surface "
                "or prepare a new original mesh."
            )

    cmds.select(preparation_source, replace=True)
    asset = prepare_selected(
        pattern=options.prepare_pattern,
        cells_x=options.prepare_cells_x,
        cells_y=options.prepare_cells_y,
        cells_z=options.prepare_cells_z,
        proxy_x=options.prepare_proxy_x,
        proxy_y=options.prepare_proxy_y,
        proxy_z=options.prepare_proxy_z,
        sites=options.prepare_sites,
        sectors=options.prepare_sectors,
        slice_angle=options.prepare_slice_angle,
        seed=options.prepare_seed,
        mesh_occupancy=options.prepare_mesh_occupancy,
        proxy_backend=options.prepare_proxy_backend,
        coacd_threshold=options.prepare_coacd_threshold,
        coacd_max_hulls=options.prepare_coacd_max_hulls,
        coacd_preprocess_mode=options.prepare_coacd_preprocess_mode,
        coacd_preprocess_resolution=options.prepare_coacd_preprocess_resolution,
    )
    if recursive_owner:
        _add_string_attr_if_missing(asset, "bfxRecursiveOwnerPiece", recursive_owner)
    if options.fracture_set:
        add_assets_to_fracture_set(options.fracture_set, [asset])
    return asset


def fracture_target_hit_from_screen(
    x: int,
    y: int,
    options: ClickFractureOptions,
) -> Tuple[str, Tuple[float, float, float], Tuple[float, float, float]]:
    """Hit prepared sources or active pieces, lazily preparing an unprepared piece."""

    assets = assets_for_fracture_set(options.fracture_set) if options.fracture_set else prepared_assets()
    candidate_objects: List[str] = []
    for asset in assets:
        if not cmds.objExists(asset):
            continue
        try:
            candidate_objects.append(source_object_for_asset(asset))
        except RuntimeError:
            continue
    if options.fracture_set:
        candidate_objects.extend(active_pieces_for_fracture_set(options.fracture_set))
    candidate_objects = [
        str(node) for node in dict.fromkeys(candidate_objects)
        if cmds.objExists(node) and _is_visible(str(node))
    ]

    ray_source, ray_direction = _ray_from_screen(x, y)
    best_object = ""
    best_point: Optional[Tuple[float, float, float]] = None
    best_normal: Optional[Tuple[float, float, float]] = None
    best_param: Optional[float] = None
    for source_object in candidate_objects:
        record = _closest_hit_for_meshes(
            _visible_mesh_dags_for_object(source_object),
            ray_source,
            ray_direction,
        )
        if not record:
            continue
        hit, mesh = record
        hit_param = float(hit[1])
        if best_param is None or hit_param < best_param:
            hit_point = hit[0]
            best_object = source_object
            best_param = hit_param
            best_point = (float(hit_point.x), float(hit_point.y), float(hit_point.z))
            best_normal = _world_normal_for_mesh_hit(mesh, hit)

    if not best_object or best_point is None or best_normal is None:
        raise RuntimeError("No prepared BFX source or active fracture piece was hit.")

    asset = ensure_asset_for_fracture_target(best_object, options)
    return asset, best_point, best_normal


def _context_press_at(context_name: str, x: int, y: int) -> None:
    options = _CONTEXT_OPTIONS.get(context_name)
    if options is None:
        cmds.warning("BFX click fracture context has no options: %s" % context_name)
        return

    try:
        if options.asset:
            asset = options.asset
            point, impact_normal = impact_and_normal_from_screen(
                asset,
                int(x),
                int(y),
            )
        else:
            asset, point, impact_normal = fracture_target_hit_from_screen(
                int(x),
                int(y),
                options,
            )
        result = fracture_asset_at_point(
            asset,
            point,
            fracture_set=options.fracture_set,
            impact_normal=impact_normal if options.align_to_surface else None,
            pattern_index=options.pattern_index,
            radius=options.radius,
            rigid_bodies=options.rigid_bodies,
            physics_backend=options.physics_backend,
            density=options.density,
            hide_source=options.hide_source,
            explode=options.explode,
            max_pieces=options.max_pieces,
            select_result=options.select_result,
            create_ground=options.create_ground,
            ground_name=options.ground_name,
            ground_size=options.ground_size,
            ground_y=options.ground_y,
            gravity=options.gravity,
            gravity_name=options.gravity_name,
            gravity_magnitude=options.gravity_magnitude,
            setup_playback=options.setup_playback,
            playback_start=options.playback_start,
            playback_end=options.playback_end,
            reset_to_start=options.reset_to_start,
            solver_step_size=options.solver_step_size,
            collision_tolerance=options.collision_tolerance,
            impulse_strength=options.impulse_strength,
            upward_bias=options.upward_bias,
            bounciness=options.bounciness,
            friction=options.friction,
            display_materials=options.display_materials,
            source_patches=options.source_patches,
            source_patch_visuals=options.source_patch_visuals,
            show_impact_marker=options.show_impact_marker,
            auto_prepare_pieces=options.auto_prepare_pieces,
            retire_source_dynamics=options.retire_source_dynamics,
            prepare_pattern=options.prepare_pattern,
            prepare_cells_x=options.prepare_cells_x,
            prepare_cells_y=options.prepare_cells_y,
            prepare_cells_z=options.prepare_cells_z,
            prepare_proxy_x=options.prepare_proxy_x,
            prepare_proxy_y=options.prepare_proxy_y,
            prepare_proxy_z=options.prepare_proxy_z,
            prepare_sites=options.prepare_sites,
            prepare_sectors=options.prepare_sectors,
            prepare_slice_angle=options.prepare_slice_angle,
            prepare_seed=options.prepare_seed,
            prepare_mesh_occupancy=options.prepare_mesh_occupancy,
            prepare_proxy_backend=options.prepare_proxy_backend,
            prepare_coacd_threshold=options.prepare_coacd_threshold,
            prepare_coacd_max_hulls=options.prepare_coacd_max_hulls,
            prepare_coacd_preprocess_mode=options.prepare_coacd_preprocess_mode,
            prepare_coacd_preprocess_resolution=options.prepare_coacd_preprocess_resolution,
        )
        cmds.select(clear=True)
        cmds.inViewMessage(
            assistMessage=fracture_result_feedback(result, options.fracture_set),
            position="topCenter",
            fade=True,
        )
    except Exception as exc:  # Maya contexts should report, not swallow.
        message = "BFX click fracture failed: %s" % exc
        cmds.warning(message)
        try:
            cmds.inViewMessage(
                assistMessage=message,
                position="topCenter",
                fade=True,
                backColor=0x8B2020,
            )
        except RuntimeError:
            pass


def _context_press(context_name: str) -> None:
    """Compatibility bridge for the legacy dragger context."""

    anchor = cmds.draggerContext(context_name, query=True, anchorPoint=True)
    _context_press_at(context_name, int(anchor[0]), int(anchor[1]))


def _context_press_native(x: int, y: int) -> None:
    """Handle a native MPxContext press as one Maya undo step."""

    global _CONTEXT_BUSY
    if _CONTEXT_BUSY:
        cmds.warning("BFX is still processing the previous impact.")
        return
    _CONTEXT_BUSY = True
    context_name = str(cmds.currentCtx())
    cmds.undoInfo(openChunk=True, chunkName="BFX Click Fracture")
    try:
        _context_press_at(context_name, int(x), int(y))
    finally:
        cmds.undoInfo(closeChunk=True)
        _CONTEXT_BUSY = False


def activate_click_context(
    fracture_set: Optional[str] = None,
    asset: Optional[str] = None,
    pattern_index: int = 0,
    radius: float = 0.65,
    rigid_bodies: bool = True,
    physics_backend: str = "bullet",
    density: float = 1.0,
    hide_source: bool = True,
    explode: float = 0.003,
    max_pieces: int = 64,
    create_ground: bool = True,
    ground_name: str = DEFAULT_GROUND,
    ground_size: float = 20.0,
    ground_y: float = 0.0,
    gravity: bool = True,
    gravity_name: str = DEFAULT_GRAVITY,
    gravity_magnitude: float = 9.8,
    setup_playback: bool = True,
    playback_start: float = 1.0,
    playback_end: float = 120.0,
    reset_to_start: bool = True,
    solver_step_size: float = 0.01,
    collision_tolerance: float = 0.003,
    impulse_strength: float = 0.0,
    upward_bias: float = 0.15,
    align_to_surface: bool = True,
    bounciness: float = 0.05,
    friction: float = 0.5,
    display_materials: bool = True,
    source_patches: bool = False,
    source_patch_visuals: bool = True,
    show_impact_marker: bool = True,
    auto_prepare_pieces: bool = False,
    retire_source_dynamics: bool = True,
    prepare_pattern: str = "radial",
    prepare_cells_x: int = 3,
    prepare_cells_y: int = 2,
    prepare_cells_z: int = 2,
    prepare_proxy_x: int = 3,
    prepare_proxy_y: int = 3,
    prepare_proxy_z: int = 3,
    prepare_sites: int = 12,
    prepare_sectors: int = 10,
    prepare_slice_angle: float = 35.0,
    prepare_seed: int = 1,
    prepare_mesh_occupancy: bool = True,
    prepare_proxy_backend: str = "occupancy",
    prepare_coacd_threshold: float = 0.05,
    prepare_coacd_max_hulls: int = 32,
    prepare_coacd_preprocess_mode: str = "auto",
    prepare_coacd_preprocess_resolution: int = 50,
    context_name: str = DEFAULT_CONTEXT,
) -> str:
    """Create and activate a viewport click-to-fracture context."""

    load_plugin()
    if fracture_set:
        fracture_set = ensure_fracture_set(fracture_set)
    options = ClickFractureOptions(
        fracture_set=fracture_set,
        asset=asset,
        pattern_index=pattern_index,
        radius=radius,
        rigid_bodies=rigid_bodies,
        physics_backend=physics_backend,
        density=density,
        hide_source=hide_source,
        explode=explode,
        max_pieces=max_pieces,
        create_ground=create_ground,
        ground_name=ground_name,
        ground_size=ground_size,
        ground_y=ground_y,
        gravity=gravity,
        gravity_name=gravity_name,
        gravity_magnitude=gravity_magnitude,
        setup_playback=setup_playback,
        playback_start=playback_start,
        playback_end=playback_end,
        reset_to_start=reset_to_start,
        solver_step_size=solver_step_size,
        collision_tolerance=collision_tolerance,
        impulse_strength=impulse_strength,
        upward_bias=upward_bias,
        align_to_surface=align_to_surface,
        bounciness=bounciness,
        friction=friction,
        display_materials=display_materials,
        source_patches=source_patches,
        source_patch_visuals=source_patch_visuals,
        show_impact_marker=show_impact_marker,
        auto_prepare_pieces=auto_prepare_pieces,
        retire_source_dynamics=retire_source_dynamics,
        prepare_pattern=prepare_pattern,
        prepare_cells_x=prepare_cells_x,
        prepare_cells_y=prepare_cells_y,
        prepare_cells_z=prepare_cells_z,
        prepare_proxy_x=prepare_proxy_x,
        prepare_proxy_y=prepare_proxy_y,
        prepare_proxy_z=prepare_proxy_z,
        prepare_sites=prepare_sites,
        prepare_sectors=prepare_sectors,
        prepare_slice_angle=prepare_slice_angle,
        prepare_seed=prepare_seed,
        prepare_mesh_occupancy=prepare_mesh_occupancy,
        prepare_proxy_backend=prepare_proxy_backend,
        prepare_coacd_threshold=prepare_coacd_threshold,
        prepare_coacd_max_hulls=prepare_coacd_max_hulls,
        prepare_coacd_preprocess_mode=prepare_coacd_preprocess_mode,
        prepare_coacd_preprocess_resolution=prepare_coacd_preprocess_resolution,
    )
    global _NATIVE_CONTEXT_NAME

    native_creator = getattr(cmds, "bfxClickFractureContext", None)
    if callable(native_creator):
        native_exists = False
        if _NATIVE_CONTEXT_NAME:
            try:
                native_exists = bool(cmds.contextInfo(_NATIVE_CONTEXT_NAME, exists=True))
            except RuntimeError:
                native_exists = False
        if not native_exists:
            created_context = native_creator()
            _NATIVE_CONTEXT_NAME = (
                str(created_context)
                if isinstance(created_context, str) and created_context
                else ""
            )
            if _NATIVE_CONTEXT_NAME:
                try:
                    native_exists = bool(
                        cmds.contextInfo(_NATIVE_CONTEXT_NAME, exists=True)
                    )
                except RuntimeError:
                    native_exists = False
        if native_exists:
            _CONTEXT_OPTIONS[context_name] = options
            _CONTEXT_OPTIONS[_NATIVE_CONTEXT_NAME] = options
            cmds.setToolTo(_NATIVE_CONTEXT_NAME)
            show_click_context_status(_NATIVE_CONTEXT_NAME)
            return _NATIVE_CONTEXT_NAME

    _CONTEXT_OPTIONS[context_name] = options

    if cmds.draggerContext(context_name, exists=True):
        cmds.deleteUI(context_name)

    command = (
        "python(\"import bfx_interactive; "
        "bfx_interactive._context_press('%s')\")"
    ) % context_name
    cmds.draggerContext(
        context_name,
        pressCommand=command,
        cursor="crossHair",
        undoMode="step",
    )
    cmds.setToolTo(context_name)
    show_click_context_status(context_name)
    return context_name


def _field_value(name: str, cast):
    if cast is bool:
        return bool(cmds.checkBox(name, query=True, value=True))
    if cast is int:
        return int(cmds.intField(name, query=True, value=True))
    return float(cmds.floatField(name, query=True, value=True))


def _option_value(name: str) -> str:
    return str(cmds.optionMenu(name, query=True, value=True))


def show_legacy_window() -> str:
    """Open the legacy command-widget UI as a compatibility fallback."""

    load_plugin()
    if cmds.window(WINDOW_NAME, exists=True):
        cmds.deleteUI(WINDOW_NAME)

    window = cmds.window(WINDOW_NAME, title="BFX Interactive Fracture", sizeable=False)
    cmds.columnLayout(adjustableColumn=True, rowSpacing=6, columnAttach=("both", 8))

    cmds.text(label="Prepare one or more meshes, then activate click fracture.")
    cmds.separator(style="in")
    cmds.text(label="Preparation")
    pattern = cmds.optionMenu(label="Pattern")
    cmds.menuItem(label="grid")
    cmds.menuItem(label="voronoi")
    cmds.menuItem(label="radial")
    cmds.menuItem(label="slice")
    cells_x = cmds.intField(value=3, minValue=1)
    cmds.text(label="Cells X")
    cells_y = cmds.intField(value=2, minValue=1)
    cmds.text(label="Cells Y")
    cells_z = cmds.intField(value=1, minValue=1)
    cmds.text(label="Cells Z")
    proxy_x = cmds.intField(value=4, minValue=1)
    cmds.text(label="Proxy X")
    proxy_y = cmds.intField(value=4, minValue=1)
    cmds.text(label="Proxy Y")
    proxy_z = cmds.intField(value=4, minValue=1)
    cmds.text(label="Proxy Z")
    sites = cmds.intField(value=12, minValue=1)
    cmds.text(label="Voronoi Sites")
    sectors = cmds.intField(value=12, minValue=2)
    cmds.text(label="Radial Sectors")
    slice_angle = cmds.floatField(value=35.0, precision=3)
    cmds.text(label="Slice Angle")
    seed = cmds.intField(value=1, minValue=0)
    cmds.text(label="Seed")
    preview_limit = cmds.intField(value=0, minValue=0)
    cmds.text(label="Preview Limit (0 = unlimited)")
    mesh_occupancy = cmds.checkBox(label="Triangle-Aware Mesh Occupancy", value=True)

    cmds.separator(style="in")
    cmds.text(label="Runtime")
    radius = cmds.floatField(value=0.5, minValue=0.0, precision=3)
    cmds.text(label="Impact Radius")
    density = cmds.floatField(value=1.0, minValue=0.0, precision=3)
    cmds.text(label="Density")
    explode = cmds.floatField(value=0.0, precision=3)
    cmds.text(label="Explode Offset")
    impulse = cmds.floatField(value=3.0, minValue=0.0, precision=3)
    cmds.text(label="Impact Impulse")
    upward_bias = cmds.floatField(value=0.35, precision=3)
    cmds.text(label="Upward Bias")
    gravity_magnitude = cmds.floatField(value=9.8, minValue=0.0, precision=3)
    cmds.text(label="Gravity Magnitude")
    friction = cmds.floatField(value=0.5, minValue=0.0, precision=3)
    cmds.text(label="Friction")
    bounciness = cmds.floatField(value=0.15, minValue=0.0, precision=3)
    cmds.text(label="Bounciness")
    ground_size = cmds.floatField(value=20.0, minValue=0.0, precision=3)
    cmds.text(label="Ground Size")
    ground_y = cmds.floatField(value=0.0, precision=3)
    cmds.text(label="Ground Y")
    max_pieces = cmds.intField(value=64, minValue=0)
    cmds.text(label="Max Pieces (0 = unlimited)")
    playback_start = cmds.floatField(value=1.0, precision=3)
    cmds.text(label="Playback Start")
    playback_end = cmds.floatField(value=120.0, minValue=1.0, precision=3)
    cmds.text(label="Playback End")
    solver_step_size = cmds.floatField(value=0.03, minValue=0.001, precision=4)
    cmds.text(label="Solver Step Size")
    collision_tolerance = cmds.floatField(value=0.02, minValue=0.0001, precision=4)
    cmds.text(label="Collision Tolerance")
    rigid = cmds.checkBox(label="Create Rigid Bodies", value=True)
    ground = cmds.checkBox(label="Create Ground Collider", value=True)
    gravity = cmds.checkBox(label="Create Gravity Field", value=True)
    setup_playback = cmds.checkBox(label="Setup Playback Timeline", value=True)
    reset_to_start = cmds.checkBox(label="Reset To Playback Start", value=True)
    hide = cmds.checkBox(label="Hide Source After Fracture", value=True)
    retire_dynamics = cmds.checkBox(label="Retire Source Rigid Body", value=True)
    auto_prepare = cmds.checkBox(label="Eagerly Prepare All Generated Pieces", value=False)
    display_materials = cmds.checkBox(label="Apply Display Materials", value=True)
    source_patches = cmds.checkBox(label="Debug Source Patch Meshes", value=False)
    source_patch_visuals = cmds.checkBox(label="Use Welded Source Visuals", value=True)
    impact_marker = cmds.checkBox(label="Show Impact Radius Marker", value=True)
    align_surface = cmds.checkBox(label="Align Pattern To Clicked Surface", value=True)
    delete_physics_helpers = cmds.checkBox(label="Delete Physics Helpers On Clear", value=True)
    delete_set_node = cmds.checkBox(label="Delete Fracture Set On Clear", value=False)

    def _prepare(*_args):
        fracture_set = ensure_fracture_set()
        prepare_selection_for_click(
            fracture_set=fracture_set,
            pattern=_option_value(pattern),
            cells_x=_field_value(cells_x, int),
            cells_y=_field_value(cells_y, int),
            cells_z=_field_value(cells_z, int),
            proxy_x=_field_value(proxy_x, int),
            proxy_y=_field_value(proxy_y, int),
            proxy_z=_field_value(proxy_z, int),
            sites=_field_value(sites, int),
            sectors=_field_value(sectors, int),
            slice_angle=_field_value(slice_angle, float),
            seed=_field_value(seed, int),
            mesh_occupancy=_field_value(mesh_occupancy, bool),
            radius=_field_value(radius, float),
            density=_field_value(density, float),
            create_ground=_field_value(ground, bool),
            ground_size=_field_value(ground_size, float),
            ground_y=_field_value(ground_y, float),
            gravity=_field_value(gravity, bool),
            gravity_magnitude=_field_value(gravity_magnitude, float),
            setup_playback=_field_value(setup_playback, bool),
            playback_start=_field_value(playback_start, float),
            playback_end=_field_value(playback_end, float),
            reset_to_start=_field_value(reset_to_start, bool),
            solver_step_size=_field_value(solver_step_size, float),
            collision_tolerance=_field_value(collision_tolerance, float),
            impulse_strength=_field_value(impulse, float),
            upward_bias=_field_value(upward_bias, float),
            align_to_surface=_field_value(align_surface, bool),
            friction=_field_value(friction, float),
            bounciness=_field_value(bounciness, float),
            max_pieces=_field_value(max_pieces, int),
            display_materials=_field_value(display_materials, bool),
            source_patches=_field_value(source_patches, bool),
            source_patch_visuals=_field_value(source_patch_visuals, bool),
            show_impact_marker=_field_value(impact_marker, bool),
            retire_source_dynamics=_field_value(retire_dynamics, bool),
        )

    def _activate(*_args):
        fracture_set = ensure_fracture_set()
        activate_click_context(
            fracture_set=fracture_set,
            radius=_field_value(radius, float),
            density=_field_value(density, float),
            explode=_field_value(explode, float),
            max_pieces=_field_value(max_pieces, int),
            rigid_bodies=_field_value(rigid, bool),
            create_ground=_field_value(ground, bool),
            ground_size=_field_value(ground_size, float),
            ground_y=_field_value(ground_y, float),
            gravity=_field_value(gravity, bool),
            gravity_magnitude=_field_value(gravity_magnitude, float),
            setup_playback=_field_value(setup_playback, bool),
            playback_start=_field_value(playback_start, float),
            playback_end=_field_value(playback_end, float),
            reset_to_start=_field_value(reset_to_start, bool),
            solver_step_size=_field_value(solver_step_size, float),
            collision_tolerance=_field_value(collision_tolerance, float),
            impulse_strength=_field_value(impulse, float),
            upward_bias=_field_value(upward_bias, float),
            align_to_surface=_field_value(align_surface, bool),
            friction=_field_value(friction, float),
            bounciness=_field_value(bounciness, float),
            hide_source=_field_value(hide, bool),
            display_materials=_field_value(display_materials, bool),
            source_patches=_field_value(source_patches, bool),
            source_patch_visuals=_field_value(source_patch_visuals, bool),
            show_impact_marker=_field_value(impact_marker, bool),
            auto_prepare_pieces=_field_value(auto_prepare, bool),
            retire_source_dynamics=_field_value(retire_dynamics, bool),
            prepare_pattern=_option_value(pattern),
            prepare_cells_x=_field_value(cells_x, int),
            prepare_cells_y=_field_value(cells_y, int),
            prepare_cells_z=_field_value(cells_z, int),
            prepare_proxy_x=_field_value(proxy_x, int),
            prepare_proxy_y=_field_value(proxy_y, int),
            prepare_proxy_z=_field_value(proxy_z, int),
            prepare_sites=_field_value(sites, int),
            prepare_sectors=_field_value(sectors, int),
            prepare_slice_angle=_field_value(slice_angle, float),
            prepare_seed=_field_value(seed, int),
            prepare_mesh_occupancy=_field_value(mesh_occupancy, bool),
        )

    def _apply_runtime(*_args):
        result = apply_runtime_scene_settings(
            fracture_set=ensure_fracture_set(),
            create_ground=_field_value(ground, bool),
            ground_size=_field_value(ground_size, float),
            ground_y=_field_value(ground_y, float),
            gravity=_field_value(gravity, bool),
            gravity_magnitude=_field_value(gravity_magnitude, float),
            setup_playback=_field_value(setup_playback, bool),
            playback_start=_field_value(playback_start, float),
            playback_end=_field_value(playback_end, float),
            reset_to_start=_field_value(reset_to_start, bool),
            solver_step_size=_field_value(solver_step_size, float),
            collision_tolerance=_field_value(collision_tolerance, float),
            friction=_field_value(friction, float),
            bounciness=_field_value(bounciness, float),
        )
        print(
            "BFX runtime scene: helpers=%d rigidBodies=%d playback=%.3f..%.3f"
            % (
                len([node for node in (result["ground"], result["gravity"]) if node]),
                len(result["rigid_bodies"]),
                result["playback"]["min_time"],
                result["playback"]["max_time"],
            )
        )

    def _reset_playback(*_args):
        result = reset_fracture_session_playback(ensure_fracture_set())
        print(
            "BFX playback reset: frame=%.3f pieces=%d"
            % (result["frame"], len(result["pieces"]))
        )

    def _advance_playback(*_args):
        result = advance_fracture_session_playback(ensure_fracture_set())
        print(
            "BFX playback advanced: frame=%.3f pieces=%d"
            % (result["frame"], len(result["pieces"]))
        )

    def _preview_pattern(*_args):
        fracture_set = ensure_fracture_set()
        preview_asset_pattern(
            fracture_set=fracture_set,
            pattern_index=0,
            limit=_field_value(preview_limit, int),
            select_preview=True,
        )

    def _preview_proxies(*_args):
        fracture_set = ensure_fracture_set()
        preview_asset_proxies(
            fracture_set=fracture_set,
            limit=_field_value(preview_limit, int),
            select_preview=True,
        )

    def _select_session(*_args):
        select_fracture_set_nodes()

    def _select_active_pieces(*_args):
        select_active_fracture_pieces()

    def _select_last_pieces(*_args):
        select_last_fracture_pieces()

    def _select_last_impact(*_args):
        select_last_impact_markers()

    def _session_status(*_args):
        print_fracture_set_summary()

    def _tool_status(*_args):
        show_click_context_status()

    def _clear_session(*_args):
        delete_fracture_set_nodes(
            delete_physics_helpers=_field_value(delete_physics_helpers, bool),
            delete_set=_field_value(delete_set_node, bool),
        )

    cmds.button(label="Prepare Selection + Activate", command=_prepare)
    cmds.button(label="Activate Click Fracture Tool", command=_activate)
    cmds.button(label="Apply Runtime Settings", command=_apply_runtime)
    cmds.button(label="Reset Playback", command=_reset_playback)
    cmds.button(label="Advance Playback", command=_advance_playback)
    cmds.button(label="Preview Pattern", command=_preview_pattern)
    cmds.button(label="Preview Proxies", command=_preview_proxies)
    cmds.button(label="Select Session Nodes", command=_select_session)
    cmds.button(label="Select Active Pieces", command=_select_active_pieces)
    cmds.button(label="Select Last Pieces", command=_select_last_pieces)
    cmds.button(label="Select Last Impact", command=_select_last_impact)
    cmds.button(label="Click Tool Status", command=_tool_status)
    cmds.button(label="Session Status", command=_session_status)
    cmds.button(label="Clear Session", command=_clear_session)
    cmds.showWindow(window)
    return window


def show_window() -> str:
    """Open the dockable PySide6 BFX fracture panel."""

    import bfx_ui

    return bfx_ui.show()


def remove_menu(menu: str = DEFAULT_MENU) -> None:
    """Remove the optional BFX main-window menu if it exists."""

    if cmds.menu(menu, exists=True):
        cmds.deleteUI(menu, menu=True)


def install_menu(menu: str = DEFAULT_MENU) -> str:
    """Install a discoverable BFX menu in Maya's main menu bar."""

    if cmds.about(batch=True):
        return ""
    import maya.mel as mel

    main_window = str(mel.eval("$bfxMainWindow = $gMainWindow"))
    if not main_window:
        return ""
    remove_menu(menu)
    cmds.menu(menu, label="BFX", parent=main_window, tearOff=True)

    def item(label: str, command: str, annotation: str = "") -> None:
        cmds.menuItem(
            label=label,
            command="import bfx_interactive; " + command,
            sourceType="python",
            annotation=annotation,
        )

    item("Open Interactive Fracture", "bfx_interactive.show_window()", "Open the dockable BFX panel")
    item("Create Demo Scene", "import bfx_demo_scene; bfx_demo_scene.create_demo_scene()")
    cmds.menuItem(divider=True)
    item("Prepare Selection + Arm", "bfx_interactive.prepare_selection_for_click()")
    item("Arm Click Tool", "bfx_interactive.activate_click_context()")
    item("Preview Pattern", "bfx_interactive.preview_asset_pattern(limit=64)")
    item("Preview Proxies", "bfx_interactive.preview_asset_proxies(limit=128)")
    cmds.menuItem(divider=True)
    item("Session Status", "bfx_interactive.print_fracture_set_summary()")
    item("Select Active Pieces", "bfx_interactive.select_active_fracture_pieces()")
    item(
        "Clear Generated Session",
        "bfx_interactive.delete_fracture_set_nodes(delete_physics_helpers=True)",
    )
    cmds.menuItem(divider=True)
    item("Install BFX Shelf", "bfx_interactive.install_shelf()")
    return menu


def bootstrap_plugin_ui() -> str:
    """Install the Maya menu and open the docked panel after plugin load."""

    if cmds.about(batch=True):
        return ""
    install_menu()
    option_name = "bfxAutoShowInteractiveUI"
    if not cmds.optionVar(exists=option_name):
        cmds.optionVar(intValue=(option_name, 1))
    if not bool(cmds.optionVar(query=option_name)):
        return DEFAULT_MENU
    return show_window()


def install_shelf(
    shelf: str = DEFAULT_SHELF,
    plugin_path: Optional[str] = None,
) -> str:
    """Create a small BFX shelf with UI, prepare, and tool activation buttons."""

    if not cmds.shelfLayout(shelf, exists=True):
        parent = "ShelfLayout"
        if cmds.control(parent, exists=True):
            cmds.shelfLayout(shelf, parent=parent)
        else:
            cmds.shelfLayout(shelf)

    prefix = _import_command_prefix(plugin_path)
    buttons = [
        (
            "BFX UI",
            "Open BFX interactive fracture controls",
            prefix + "bfx_interactive.show_window()\n",
        ),
        (
            "BFX Demo",
            "Create a ready-to-click BFX demo scene",
            prefix + "import bfx_demo_scene\nbfx_demo_scene.create_demo_scene()\n",
        ),
        (
            "BFX Prep",
            "Prepare selected mesh and activate click fracture",
            prefix + "bfx_interactive.prepare_selection_for_click()\n",
        ),
        (
            "BFX Tool",
            "Activate click fracture for prepared assets",
            prefix + "bfx_interactive.activate_click_context()\n",
        ),
        (
            "BFX Sim",
            "Apply BFX runtime physics and playback settings",
            prefix + "bfx_interactive.apply_runtime_scene_settings(fracture_set=bfx_interactive.ensure_fracture_set())\n",
        ),
        (
            "BFX Rew",
            "Reset BFX session playback to stored start frame",
            prefix + "bfx_interactive.reset_fracture_session_playback(bfx_interactive.ensure_fracture_set())\n",
        ),
        (
            "BFX End",
            "Advance BFX session playback to stored end frame",
            prefix + "bfx_interactive.advance_fracture_session_playback(bfx_interactive.ensure_fracture_set())\n",
        ),
        (
            "BFX Pat",
            "Preview selected BFX asset fracture pattern",
            prefix + "bfx_interactive.preview_asset_pattern(fracture_set=bfx_interactive.ensure_fracture_set(), limit=32)\n",
        ),
        (
            "BFX Proxy",
            "Preview selected BFX asset convex proxies",
            prefix + "bfx_interactive.preview_asset_proxies(fracture_set=bfx_interactive.ensure_fracture_set(), limit=32)\n",
        ),
        (
            "BFX Select",
            "Select tracked BFX session nodes",
            prefix + "bfx_interactive.select_fracture_set_nodes()\n",
        ),
        (
            "BFX Live",
            "Select live BFX fracture pieces only",
            prefix + "bfx_interactive.select_active_fracture_pieces()\n",
        ),
        (
            "BFX Last",
            "Select pieces from the latest BFX fracture",
            prefix + "bfx_interactive.select_last_fracture_pieces()\n",
        ),
        (
            "BFX Hit",
            "Select latest BFX impact marker",
            prefix + "bfx_interactive.select_last_impact_markers()\n",
        ),
        (
            "BFX Status",
            "Print BFX session validation summary",
            prefix + "bfx_interactive.print_fracture_set_summary()\n",
        ),
        (
            "BFX Clear",
            "Delete tracked BFX session nodes including helper physics",
            prefix + "bfx_interactive.delete_fracture_set_nodes(delete_physics_helpers=True)\n",
        ),
    ]

    for label, annotation, command in buttons:
        existing = cmds.shelfLayout(shelf, query=True, childArray=True) or []
        for child in existing:
            if (
                cmds.shelfButton(child, exists=True)
                and cmds.shelfButton(child, query=True, label=True) == label
            ):
                cmds.deleteUI(child)
        cmds.shelfButton(
            parent=shelf,
            label=label,
            annotation=annotation,
            sourceType="python",
            command=command,
        )
    return shelf


__all__ = [
    "ClickFractureOptions",
    "activate_click_context",
    "active_pieces_for_fracture_set",
    "add_assets_to_fracture_set",
    "add_fractures_to_fracture_set",
    "add_impacts_to_fracture_set",
    "add_pieces_to_fracture_set",
    "add_physics_helpers_to_fracture_set",
    "add_previews_to_fracture_set",
    "advance_fracture_session_playback",
    "assign_exterior_material_from_source",
    "apply_display_materials",
    "apply_fracture_face_materials",
    "apply_runtime_scene_settings",
    "assets_for_fracture_set",
    "assign_material",
    "bootstrap_plugin_ui",
    "create_fracture_set",
    "create_impact_marker",
    "click_context_status",
    "fracture_asset_at_point",
    "fracture_group_summaries",
    "fracture_group_summary",
    "fracture_result_feedback",
    "fracture_set_summary",
    "fracture_target_hit_from_screen",
    "fracture_sets",
    "fractures_for_fracture_set",
    "delete_fracture_set_nodes",
    "configure_piece_dynamics",
    "configure_playback_scene",
    "connect_gravity_to_rigid_bodies",
    "ensure_gravity_field",
    "ensure_asset_for_fracture_target",
    "ensure_fracture_set",
    "ensure_lambert_material",
    "ensure_ground_collider",
    "ensure_physics_scene",
    "impact_from_screen",
    "impact_and_normal_from_screen",
    "interior_visual_meshes_for_piece",
    "interior_visual_meshes_for_pieces",
    "impact_marker_summaries",
    "impact_marker_summary",
    "impacts_for_fracture_group",
    "impacts_for_fracture_set",
    "impacts_for_last_fracture",
    "install_shelf",
    "install_menu",
    "last_fracture_for_fracture_set",
    "link_impact_marker_to_fracture_group",
    "load_plugin",
    "module_directory",
    "nodes_for_fracture_set",
    "pieces_for_fracture_set",
    "pieces_for_last_fracture",
    "physics_helpers_for_fracture_set",
    "playback_settings_summary",
    "prepare_selected",
    "prepare_generated_pieces",
    "prepare_selection_for_click",
    "validated_recursive_source_for_piece",
    "prepared_assets",
    "print_fracture_set_summary",
    "preview_asset_pattern",
    "preview_asset_proxies",
    "previews_for_fracture_set",
    "refresh_fracture_set",
    "rebuild_rigid_bodies_for_pieces",
    "reset_fracture_session_playback",
    "retired_pieces_for_fracture_set",
    "retire_rigid_bodies_for_nodes",
    "rigid_bodies_for_nodes",
    "restore_piece_initial_transforms",
    "runtime_settings_for_fracture_set",
    "selected_asset",
    "select_active_fracture_pieces",
    "select_fracture_set_nodes",
    "select_last_impact_markers",
    "select_last_fracture_pieces",
    "set_fracture_set_physics_expectations",
    "set_fracture_set_runtime_settings",
    "show_window",
    "remove_menu",
    "show_click_context_status",
    "show_legacy_window",
    "solver_settings_summary",
    "store_piece_initial_transforms",
    "source_patch_debug_meshes_for_piece",
    "source_patch_debug_meshes_for_pieces",
    "set_source_patch_visuals_for_piece",
    "set_source_patch_visuals_for_pieces",
    "source_patch_area",
    "source_patch_visual_pieces",
    "source_patch_visual_warnings",
    "source_exterior_shading_group",
    "asset_for_source_object",
    "asset_hit_from_screen",
    "asset_info_lines",
    "asset_pattern_name",
    "asset_proxy_count",
    "source_object_for_asset",
]
