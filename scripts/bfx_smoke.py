"""Headless smoke test for the BFX remake Maya plugin.

Run with Maya's Python interpreter, for example:

    E:/Maya2025/Maya2025/bin/mayapy.exe scripts/bfx_smoke.py --plugin build_maya_physics_nmake/bin/BFXMaya.mll
"""

from __future__ import annotations

import argparse
import os
import sys

import maya.standalone


def _repo_root() -> str:
    return os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def _default_plugin_path() -> str:
    return os.path.join(_repo_root(), "build_maya_physics_nmake", "bin", "BFXMaya.mll")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Run a BFX Maya plugin smoke test.")
    parser.add_argument(
        "--plugin",
        default=_default_plugin_path(),
        help="Path to BFXMaya.mll. Defaults to build_maya_physics_nmake/bin/BFXMaya.mll.",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    script_dir = os.path.dirname(os.path.abspath(__file__))
    if script_dir not in sys.path:
        sys.path.insert(0, script_dir)

    maya.standalone.initialize(name="python")

    import maya.cmds as cmds
    from maya.api import OpenMaya as om
    import bfx_coacd
    import bfx_interactive

    plugin_path = os.path.abspath(args.plugin)
    if not os.path.exists(plugin_path):
        raise RuntimeError("BFX plugin not found: %s" % plugin_path)

    cmds.file(new=True, force=True)
    bfx_interactive.load_plugin(plugin_path)
    plugin_info = str(cmds.bfxInfo())
    if "bfx_core 0.3.0" not in plugin_info:
        raise RuntimeError("Expected BFX 0.3.0 plugin/core version, got: %s" % plugin_info)

    def make_cube(name: str, x: float, y: float, z: float) -> str:
        cube = str(cmds.polyCube(width=2, height=2, depth=2, name=name)[0])
        cmds.move(x, y, z, cube)
        return cube

    smoke_cube = make_cube("bfxSmokeCube", 0, 2, 0)
    source_exterior_group = bfx_interactive.assign_material(
        [smoke_cube],
        "bfxSmokeSourceMaterial",
        (0.24, 0.42, 0.86),
    )

    def face_indices(node: str, attr: str):
        value = cmds.getAttr(node + "." + attr) or ""
        return [int(item) for item in str(value).split() if item]
    fracture_set = bfx_interactive.create_fracture_set()
    if cmds.nodeType(fracture_set) != "bfxFractureSet":
        raise RuntimeError("Expected compiled bfxFractureSet node, got %s." % cmds.nodeType(fracture_set))
    dynamic_set_attrs = set(cmds.listAttr(fracture_set, userDefined=True) or [])
    native_set_attrs = [
        "bfxActivePieceCount",
        "bfxRetiredPieceCount",
        "bfxSourcePatchCount",
        "bfxInteriorVisualCount",
        "bfxExpectRigidBodies",
        "bfxExpectGround",
        "bfxExpectGravity",
        "bfxRuntimeGroundSize",
        "bfxRuntimeGroundY",
        "bfxRuntimeGravityMagnitude",
        "bfxRuntimePlaybackStart",
        "bfxRuntimePlaybackEnd",
        "bfxRuntimeSolverStepSize",
        "bfxRuntimeCollisionTolerance",
        "bfxRuntimeFriction",
        "bfxRuntimeBounciness",
        "bfxLastFracture",
        "bfxLastFracturePieceCount",
        "bfxLastFractureElapsedMs",
        "bfxLastImpactMarker",
        "bfxLastImpactRadius",
        "bfxLastImpactX",
        "bfxLastImpactY",
        "bfxLastImpactZ",
    ]
    for attr in native_set_attrs:
        if not cmds.attributeQuery(attr, node=fracture_set, exists=True):
            raise RuntimeError("Expected compiled bfxFractureSet to expose attribute: %s" % attr)
        if attr in dynamic_set_attrs:
            raise RuntimeError("Expected bfxFractureSet attribute to be native, not dynamic: %s" % attr)
    asset = bfx_interactive.prepare_selection_for_click(
        fracture_set=fracture_set,
        pattern="radial",
        cells_x=2,
        cells_y=1,
        cells_z=1,
        proxy_x=1,
        proxy_y=1,
        proxy_z=1,
        mesh_occupancy=False,
        sectors=8,
        radius=0.75,
        create_ground=True,
        gravity=True,
        impulse_strength=4.0,
    )
    tool_status = bfx_interactive.click_context_status()
    if not all(
        token in tool_status
        for token in ("BFX click fracture armed", "radius=0.750", "recursive=lazy", "surfaceAlign=on")
    ):
        raise RuntimeError("Expected click context status to report the armed tool configuration.")
    native_creator = getattr(cmds, "bfxClickFractureContext", None)
    if not callable(native_creator):
        raise RuntimeError("Expected the compiled BFX MPxContext command to be registered.")
    native_context = str(getattr(bfx_interactive, "_NATIVE_CONTEXT_NAME", "") or "")
    if native_context and not cmds.contextInfo(native_context, exists=True):
        raise RuntimeError("BFX reported a native context that Maya does not own.")
    if not cmds.objExists(asset) or cmds.nodeType(asset) != "bfxAsset":
        raise RuntimeError("Expected prepare helper to return a bfxAsset node, got %s." % asset)
    if cmds.getAttr(asset + ".bfxSourceMeshStatsCaptured") != 1:
        raise RuntimeError("Expected bfxPrepare to capture source mesh topology stats.")
    if cmds.getAttr(asset + ".bfxSourceVertexCount") != 8:
        raise RuntimeError("Expected cube source vertex count metadata.")
    if cmds.getAttr(asset + ".bfxSourceEdgeCount") != 12:
        raise RuntimeError("Expected cube source edge count metadata.")
    if cmds.getAttr(asset + ".bfxSourceFaceCount") != 6:
        raise RuntimeError("Expected cube source face count metadata.")
    if cmds.getAttr(asset + ".bfxSourceTriangleCount") != 12:
        raise RuntimeError("Expected cube source triangle count metadata.")
    if cmds.getAttr(asset + ".bfxProxyBackend") != "bounds":
        raise RuntimeError("Expected regular preparation to identify its bounds proxy backend.")
    tetra_payload = bfx_coacd.serialize_hulls([
        (
            ((-1.0, -1.0, -1.0), (1.0, -1.0, -1.0), (-1.0, 1.0, -1.0), (-1.0, -1.0, 1.0)),
            ((0, 2, 1), (0, 1, 3), (1, 2, 3), (2, 0, 3)),
        )
    ])
    cmds.select(smoke_cube, replace=True)
    decomposition_asset = str(cmds.bfxPrepare(
        pattern="grid",
        cellsX=2,
        cellsY=1,
        cellsZ=1,
        proxyCacheData=tetra_payload,
        proxyBackend="coacd-smoke",
    ))
    if cmds.getAttr(decomposition_asset + ".proxyCount") != 1:
        raise RuntimeError("Expected custom convex decomposition to create one cached proxy.")
    if cmds.getAttr(decomposition_asset + ".bfxProxyBackend") != "coacd-smoke":
        raise RuntimeError("Expected convex decomposition backend metadata.")
    cmds.delete(decomposition_asset)
    cmds.select(asset, replace=True)
    if cmds.getAttr(asset + ".bfxSourceShadingGroupCount") <= 0:
        raise RuntimeError("Expected source shading-group count metadata.")
    if cmds.getAttr(asset + ".bfxCoordinateSpace") != "object":
        raise RuntimeError("Expected new prepared assets to use object-space caches.")
    if abs(cmds.getAttr(asset + ".bfxSourceBoundsMinY") - -1.0) > 1.0e-6:
        raise RuntimeError("Expected source bounds min Y metadata in object space.")
    if abs(cmds.getAttr(asset + ".bfxSourceBoundsMaxY") - 1.0) > 1.0e-6:
        raise RuntimeError("Expected source bounds max Y metadata in object space.")
    if abs(cmds.getAttr(asset + ".bfxSourceExtentX") - 2.0) > 1.0e-6:
        raise RuntimeError("Expected source extent X metadata.")
    if abs(cmds.getAttr(asset + ".bfxSourceExtentY") - 2.0) > 1.0e-6:
        raise RuntimeError("Expected source extent Y metadata.")
    if abs(cmds.getAttr(asset + ".bfxSourceExtentZ") - 2.0) > 1.0e-6:
        raise RuntimeError("Expected source extent Z metadata.")
    if abs(cmds.getAttr(asset + ".bfxSourceBoundsDiagonal") - (12.0 ** 0.5)) > 1.0e-6:
        raise RuntimeError("Expected source bounds diagonal metadata.")
    source_snapshot = cmds.getAttr(asset + ".bfxSourceMeshSnapshot") or ""
    if not (
        source_snapshot.startswith("BFXSRCMESH 1\n")
        or source_snapshot.startswith("BFXSRCMESH 2\n")
        or source_snapshot.startswith("BFXSRCMESH 3\n")
    ):
        raise RuntimeError("Expected source mesh snapshot header.")
    if "vertices 8\n" not in source_snapshot or "faces 6\n" not in source_snapshot:
        raise RuntimeError("Expected source mesh snapshot topology sections.")
    if (
        (source_snapshot.startswith("BFXSRCMESH 2\n") or source_snapshot.startswith("BFXSRCMESH 3\n"))
        and "vertexNormals 8\n" not in source_snapshot
    ):
        raise RuntimeError("Expected source mesh snapshot normal section.")
    if source_snapshot.startswith("BFXSRCMESH 3\n") and "faceVertexUVs 24\n" not in source_snapshot:
        raise RuntimeError("Expected source mesh snapshot UV section.")
    if "faceShadingGroups 6\n" not in source_snapshot or "shadingGroups " not in source_snapshot:
        raise RuntimeError("Expected source mesh snapshot material sections.")
    if cmds.getAttr(asset + ".bfxSourceMeshSnapshotBytes") != len(source_snapshot):
        raise RuntimeError("Expected source mesh snapshot byte count metadata.")
    if bfx_interactive.asset_pattern_name(asset) != "maya-radial":
        raise RuntimeError("Expected radial pattern to be prepared from helper options.")

    result = bfx_interactive.fracture_asset_at_point(
        asset,
        (0.0, 2.0, 0.0),
        fracture_set=fracture_set,
        radius=-1.0,
        rigid_bodies=True,
        density=1.0,
        hide_source=True,
        create_ground=True,
        ground_size=12.0,
        ground_y=0.0,
        gravity=True,
        gravity_magnitude=12.5,
        impulse_strength=4.0,
        upward_bias=0.85,
        friction=0.6,
        bounciness=0.2,
        auto_prepare_pieces=True,
        source_patches=True,
        source_patch_visuals=True,
    )

    if len(result) < 3:
        raise RuntimeError("Expected at least two generated pieces, got %d" % max(len(result) - 1, 0))
    source_asset_metadata = cmds.getAttr(result[0] + ".bfxSourceAsset")
    source_object_metadata = cmds.getAttr(result[0] + ".bfxSourceObject")
    if source_asset_metadata != asset:
        raise RuntimeError("Expected fracture group to record source asset metadata.")
    if source_object_metadata != smoke_cube:
        raise RuntimeError("Expected fracture group to record source object metadata.")
    if cmds.getAttr(result[0] + ".bfxSourcePatchCount") <= 0:
        raise RuntimeError("Expected fracture group to record source patch count metadata.")
    if cmds.getAttr(result[0] + ".bfxSourcePatchArea") <= 0.0:
        raise RuntimeError("Expected fracture group to record source patch area metadata.")
    if abs(cmds.getAttr(result[0] + ".bfxImpactRadius") - -1.0) > 1.0e-6:
        raise RuntimeError("Expected fracture group to record full-fracture radius metadata.")
    if cmds.getAttr(result[0] + ".bfxMaxPieces") != 0:
        raise RuntimeError("Expected fracture group to record max-piece cap metadata.")
    if abs(cmds.getAttr(result[0] + ".bfxExplode") - 0.0) > 1.0e-6:
        raise RuntimeError("Expected fracture group to record explode metadata.")
    if cmds.getAttr(result[0] + ".bfxHideSource") != 1:
        raise RuntimeError("Expected fracture group to record hide-source metadata.")
    if cmds.getAttr(result[1] + ".bfxSourceAsset") != asset:
        raise RuntimeError("Expected piece to record source asset metadata.")
    if cmds.getAttr(result[1] + ".bfxSourceObject") != smoke_cube:
        raise RuntimeError("Expected piece to record source object metadata.")
    if cmds.getAttr(result[1] + ".bfxSourceSnapshotUsed") != 1:
        raise RuntimeError("Expected generated piece to report source snapshot usage.")
    if cmds.getAttr(result[1] + ".bfxSourceFaceCount") <= 0:
        raise RuntimeError("Expected generated piece to report source-face ownership.")
    if not cmds.getAttr(result[1] + ".bfxSourceFaces"):
        raise RuntimeError("Expected generated piece to store source face indices.")
    source_faces = face_indices(result[1], "bfxSourceFaces")
    source_face_material_indices = face_indices(result[1], "bfxSourceFaceMaterialIndices")
    if len(source_face_material_indices) != len(source_faces):
        raise RuntimeError("Expected source face material indices to match source face ownership.")
    if cmds.getAttr(result[1] + ".bfxSourceMaterialCount") <= 0:
        raise RuntimeError("Expected generated piece to report source material ownership.")
    if cmds.getAttr(result[1] + ".bfxSourcePatchFaceCount") <= 0:
        raise RuntimeError("Expected generated piece to report clipped source patch faces.")
    if cmds.getAttr(result[1] + ".bfxSourcePatchVertexCount") <= 0:
        raise RuntimeError("Expected generated piece to report source patch vertices.")
    if cmds.getAttr(result[1] + ".bfxSourcePatchMaterialCount") <= 0:
        raise RuntimeError("Expected generated piece to report source patch materials.")
    if cmds.getAttr(result[1] + ".bfxSourcePatchNormalCount") != cmds.getAttr(result[1] + ".bfxSourcePatchVertexCount"):
        raise RuntimeError("Expected generated piece to report one source patch normal per patch vertex.")
    if cmds.getAttr(result[1] + ".bfxSourcePatchUvCount") != cmds.getAttr(result[1] + ".bfxSourcePatchVertexCount"):
        raise RuntimeError("Expected generated piece to report one source patch UV per patch vertex.")
    if cmds.getAttr(result[1] + ".bfxSourcePatchClipped") != 1:
        raise RuntimeError("Expected generated piece to report clipped source patch metadata.")
    if cmds.getAttr(result[1] + ".bfxSourcePatchClipMode") != "convex":
        raise RuntimeError("Expected generated piece source patches to use exact convex clipping.")
    if cmds.getAttr(result[1] + ".bfxSourcePatchArea") <= 0.0:
        raise RuntimeError("Expected generated piece to report positive source patch area.")
    source_patch_faces = face_indices(result[1], "bfxSourcePatchFaces")
    source_patch_material_indices = face_indices(result[1], "bfxSourcePatchFaceMaterialIndices")
    if len(source_patch_faces) != cmds.getAttr(result[1] + ".bfxSourcePatchFaceCount"):
        raise RuntimeError("Expected source patch face source-index list to match patch face count.")
    if len(source_patch_material_indices) != len(source_patch_faces):
        raise RuntimeError("Expected source patch material indices to match source patch faces.")
    linked_pieces = set(cmds.listConnections(result[0] + ".bfxPieces", source=True, destination=False, type="transform") or [])
    if linked_pieces != set(result[1:]):
        raise RuntimeError("Expected fracture group bfxPieces message links to match generated pieces.")
    linked_source_asset = cmds.listConnections(
        result[0] + ".bfxSourceAssetLink",
        source=False,
        destination=True,
        type="bfxAsset",
    ) or []
    if linked_source_asset != [asset]:
        raise RuntimeError("Expected fracture group source asset message link to target the prepared asset.")
    linked_source_object = cmds.listConnections(
        result[0] + ".bfxSourceObjectLink",
        source=False,
        destination=True,
        type="transform",
    ) or []
    if linked_source_object != [smoke_cube]:
        raise RuntimeError("Expected fracture group source object message link to target the source transform.")

    rigid_bodies = bfx_interactive.rigid_bodies_for_nodes(result[1:])
    if len(rigid_bodies) != len(result) - 1:
        raise RuntimeError("Expected one rigidBody per piece.")

    if not cmds.objExists("bfxGround"):
        raise RuntimeError("Expected bfxGround passive collider.")
    if not cmds.objExists("bfxGravity"):
        raise RuntimeError("Expected bfxGravity field.")

    prepared_assets = bfx_interactive.prepared_assets()
    if len(prepared_assets) < 3:
        raise RuntimeError("Expected generated pieces to be auto-prepared.")

    set_assets = bfx_interactive.assets_for_fracture_set(fracture_set)
    set_pieces = bfx_interactive.pieces_for_fracture_set(fracture_set)
    set_fractures = bfx_interactive.fractures_for_fracture_set(fracture_set)
    set_physics_helpers = bfx_interactive.physics_helpers_for_fracture_set(fracture_set)
    if len(set_assets) < 3:
        raise RuntimeError("Expected fracture set to track prepared assets.")
    if len(set_pieces) != len(result) - 1:
        raise RuntimeError("Expected fracture set to track generated pieces.")
    if result[0] not in set_fractures:
        raise RuntimeError("Expected fracture set to track output fracture group.")
    if "bfxGround" not in set_physics_helpers or "bfxGravity" not in set_physics_helpers:
        raise RuntimeError("Expected fracture set to track physics helper nodes.")
    recovery_set = bfx_interactive.create_fracture_set("bfxRecoverySet#")
    bfx_interactive.add_fractures_to_fracture_set(recovery_set, [result[0]])
    recovered_assets = set(bfx_interactive.assets_for_fracture_set(recovery_set))
    if recovered_assets != {asset}:
        raise RuntimeError("Expected fracture set to recover source asset from native group links.")
    recovered_pieces = set(bfx_interactive.pieces_for_fracture_set(recovery_set))
    if recovered_pieces != set(result[1:]):
        raise RuntimeError("Expected fracture set to recover pieces from native bfxPieces group links.")
    if cmds.getAttr(recovery_set + ".bfxAssetCount") != 1:
        raise RuntimeError("Expected recovered fracture set asset count to include native group source asset.")
    if cmds.getAttr(recovery_set + ".bfxPieceCount") != len(result) - 1:
        raise RuntimeError("Expected recovered fracture set piece count to include native group pieces.")
    cmds.delete(recovery_set)

    recovery_cleanup_cube = make_cube("bfxRecoveredCleanupCube", -4, 2, 0)
    cmds.select(recovery_cleanup_cube, replace=True)
    recovery_cleanup_asset = bfx_interactive.prepare_selected(cells_x=2, cells_y=1, cells_z=1)
    recovery_cleanup_result = cmds.bfxFracture(radius=-1.0, rigidBodies=False, hideSource=False)
    recovery_cleanup_set = bfx_interactive.create_fracture_set("bfxRecoveryCleanupSet#")
    bfx_interactive.add_fractures_to_fracture_set(recovery_cleanup_set, [recovery_cleanup_result[0]])
    if set(bfx_interactive.assets_for_fracture_set(recovery_cleanup_set)) != {recovery_cleanup_asset}:
        raise RuntimeError("Expected cleanup recovery set to recover source asset from fracture group.")
    if set(bfx_interactive.pieces_for_fracture_set(recovery_cleanup_set)) != set(recovery_cleanup_result[1:]):
        raise RuntimeError("Expected cleanup recovery set to recover pieces from fracture group.")
    recovered_cleanup_deleted = bfx_interactive.delete_fracture_set_nodes(
        recovery_cleanup_set,
        delete_assets=True,
        delete_pieces=True,
        delete_fractures=True,
        delete_set=True,
    )
    for node in [recovery_cleanup_asset] + list(recovery_cleanup_result):
        if cmds.objExists(node):
            raise RuntimeError("Expected recovered cleanup to delete node: %s" % node)
    if cmds.objExists(recovery_cleanup_set):
        raise RuntimeError("Expected recovered cleanup to delete recovery fracture set.")
    if len(recovered_cleanup_deleted) < len(recovery_cleanup_result) + 1:
        raise RuntimeError("Expected recovered cleanup delete list to include recovered asset, group, and pieces.")

    if cmds.getAttr(fracture_set + ".bfxAssetCount") != len(set_assets):
        raise RuntimeError("Expected bfxFractureSet asset count to match tracked assets.")
    if cmds.getAttr(fracture_set + ".bfxPieceCount") != len(set_pieces):
        raise RuntimeError("Expected bfxFractureSet piece count to match tracked pieces.")
    if cmds.getAttr(fracture_set + ".bfxActivePieceCount") != len(set_pieces):
        raise RuntimeError("Expected initial active piece count to match tracked pieces.")
    if cmds.getAttr(fracture_set + ".bfxRetiredPieceCount") != 0:
        raise RuntimeError("Expected initial retired piece count to be zero.")
    if cmds.getAttr(fracture_set + ".bfxFractureCount") != len(set_fractures):
        raise RuntimeError("Expected bfxFractureSet fracture count to match tracked groups.")
    if cmds.getAttr(fracture_set + ".bfxPhysicsHelperCount") != len(set_physics_helpers):
        raise RuntimeError("Expected bfxFractureSet physics helper count to match tracked helpers.")

    first_rb = rigid_bodies[0]
    if cmds.getAttr(result[1] + ".bfxRigidBodyNode") != first_rb:
        raise RuntimeError("Expected native piece metadata to cache its rigid-body node.")
    if abs(cmds.getAttr(first_rb + ".mass") - cmds.getAttr(result[1] + ".bfxRigidBodyMass")) > 1.0e-6:
        raise RuntimeError("Expected batch rigid-body creation to preserve per-piece mass.")
    velocity = (
        cmds.getAttr(first_rb + ".initialVelocityX"),
        cmds.getAttr(first_rb + ".initialVelocityY"),
        cmds.getAttr(first_rb + ".initialVelocityZ"),
    )
    if sum(component * component for component in velocity) <= 1.0e-8:
        raise RuntimeError("Expected nonzero impact velocity on generated rigid body.")
    if velocity[1] <= 0.0:
        raise RuntimeError("Expected upward bias to add positive vertical impact velocity.")
    if abs(cmds.getAttr("bfxGravity.magnitude") - 12.5) > 1.0e-6:
        raise RuntimeError("Expected custom gravity magnitude to be applied.")
    if abs(cmds.getAttr(first_rb + ".staticFriction") - 0.6) > 1.0e-6:
        raise RuntimeError("Expected custom static friction on generated rigid body.")
    if abs(cmds.getAttr(first_rb + ".dynamicFriction") - 0.6) > 1.0e-6:
        raise RuntimeError("Expected custom dynamic friction on generated rigid body.")
    if abs(cmds.getAttr(first_rb + ".bounciness") - 0.2) > 1.0e-6:
        raise RuntimeError("Expected custom bounciness on generated rigid body.")

    piece_shapes = cmds.listRelatives(result[1], shapes=True, fullPath=True, type="mesh") or []
    if not piece_shapes:
        raise RuntimeError("Expected generated piece to have a mesh shape.")
    if cmds.getAttr(piece_shapes[0] + ".visibility") != 0:
        raise RuntimeError("Expected source-patch visual mode to hide the proxy mesh shape.")
    if cmds.getAttr(result[1] + ".bfxSourcePatchVisuals") != 1:
        raise RuntimeError("Expected generated piece to record source-patch visual mode.")
    if cmds.getAttr(result[1] + ".bfxProxyShapeHiddenForSourcePatchVisuals") != 1:
        raise RuntimeError("Expected generated piece to record hidden proxy visual state.")
    piece_shading = cmds.listConnections(piece_shapes[0], type="shadingEngine") if piece_shapes else []
    if source_exterior_group not in (piece_shading or []):
        raise RuntimeError("Expected generated exterior faces to preserve the source shading group.")
    if cmds.getAttr(result[1] + ".bfxExteriorMaterialSG") != source_exterior_group:
        raise RuntimeError("Expected generated piece to report preserved exterior shading group.")
    if cmds.getAttr(result[1] + ".bfxHardEdges") != 1:
        raise RuntimeError("Expected generated piece to report hard-edge output.")
    first_piece_edge_count = cmds.getAttr(result[1] + ".bfxEdgeCount")
    if first_piece_edge_count <= 0:
        raise RuntimeError("Expected generated piece to report edge count.")
    selection = om.MSelectionList()
    selection.add(piece_shapes[0])
    piece_mesh = om.MFnMesh(selection.getDagPath(0))
    api_edge_count = piece_mesh.numEdges
    if callable(api_edge_count):
        api_edge_count = api_edge_count()
    smooth_edges = [edge_id for edge_id in range(api_edge_count) if piece_mesh.isEdgeSmooth(edge_id)]
    if smooth_edges:
        raise RuntimeError("Expected generated piece edges to be hard.")
    first_piece_interior_faces = cmds.getAttr(result[1] + ".bfxInteriorFaceCount")
    if first_piece_interior_faces <= 0:
        raise RuntimeError("Expected generated piece to report interior fracture faces.")
    if cmds.getAttr(result[1] + ".bfxExteriorFaceCount") <= 0:
        raise RuntimeError("Expected generated piece to report exterior faces.")
    exterior_faces = face_indices(result[1], "bfxExteriorFaces")
    interior_faces = face_indices(result[1], "bfxInteriorFaces")
    if not exterior_faces:
        raise RuntimeError("Expected generated piece to store exterior face indices.")
    if not interior_faces:
        raise RuntimeError("Expected generated piece to store interior face indices.")
    exterior_component = "%s.f[%d]" % (result[1], exterior_faces[0])
    interior_component = "%s.f[%d]" % (result[1], interior_faces[0])
    if not cmds.sets(exterior_component, isMember=source_exterior_group):
        raise RuntimeError("Expected generated exterior face component to use source material.")
    if cmds.sets(interior_component, isMember=source_exterior_group):
        raise RuntimeError("Expected generated interior face component to avoid source exterior material.")
    if "bfxInteriorMaterialSG" not in (piece_shading or []):
        raise RuntimeError("Expected generated interior faces to use bfxInteriorMaterialSG.")
    if not cmds.sets(interior_component, isMember="bfxInteriorMaterialSG"):
        raise RuntimeError("Expected generated interior face component to use interior material.")
    if cmds.getAttr(result[1] + ".bfxInteriorMaterialSG") != "bfxInteriorMaterialSG":
        raise RuntimeError("Expected generated piece to report interior shading group.")
    source_patch_debug_mesh = cmds.getAttr(result[1] + ".bfxSourcePatchDebugMesh") or ""
    if not source_patch_debug_mesh or not cmds.objExists(source_patch_debug_mesh):
        raise RuntimeError("Expected source-patch debug mesh for material preservation test.")
    if cmds.getAttr(source_patch_debug_mesh + ".visibility") != 1:
        raise RuntimeError("Expected source-patch visual mesh to remain visible.")
    if cmds.getAttr(source_patch_debug_mesh + ".bfxSourcePatchVisualMesh") != 1:
        raise RuntimeError("Expected source-patch mesh to record visual mesh mode.")
    source_patch_shapes = cmds.listRelatives(source_patch_debug_mesh, shapes=True, fullPath=True, type="mesh") or []
    if not source_patch_shapes:
        raise RuntimeError("Expected source-patch visual mesh to have a mesh shape.")
    visible_hit_meshes = bfx_interactive._visible_mesh_dags_for_object(result[1])
    if source_patch_shapes[0] not in visible_hit_meshes:
        raise RuntimeError("Expected click hit-testing to include the visible source-patch mesh.")
    if piece_shapes[0] in visible_hit_meshes:
        raise RuntimeError("Expected click hit-testing to skip the hidden proxy mesh shape.")
    if bfx_interactive._mesh_dag_for_object(result[1]) != source_patch_shapes[0]:
        raise RuntimeError("Expected click hit-testing to prefer the source-patch visual mesh.")
    interior_visual_meshes = bfx_interactive.interior_visual_meshes_for_piece(result[1])
    if len(interior_visual_meshes) != 1:
        raise RuntimeError("Expected source-patch visual mode to create one interior visual mesh.")
    interior_visual = interior_visual_meshes[0]
    if cmds.getAttr(result[1] + ".bfxInteriorVisualEnabled") != 1:
        raise RuntimeError("Expected generated piece to report an enabled interior visual mesh.")
    if cmds.getAttr(result[1] + ".bfxInteriorVisualMesh") != interior_visual:
        raise RuntimeError("Expected generated piece to store interior visual mesh name.")
    if cmds.getAttr(interior_visual + ".bfxInteriorVisualMesh") != 1:
        raise RuntimeError("Expected interior visual mesh to record its marker metadata.")
    interior_visual_mode = cmds.getAttr(result[1] + ".bfxInteriorVisualMode")
    expected_interior_visual_faces = cmds.getAttr(
        result[1]
        + (
            ".bfxSourceCapFaceCount"
            if interior_visual_mode in ("sourceCaps", "combinedSourceCaps")
            else ".bfxInteriorFaceCount"
        )
    )
    if cmds.getAttr(interior_visual + ".bfxInteriorVisualFaceCount") != expected_interior_visual_faces:
        raise RuntimeError("Expected interior visual face count to match its selected cap source.")
    if interior_visual not in (
        cmds.listConnections(
            result[1] + ".bfxInteriorVisualMeshLink",
            source=True,
            destination=False,
            type="transform",
        )
        or []
    ):
        raise RuntimeError("Expected piece interior visual message link to target the child mesh.")
    interior_owner = cmds.listConnections(
        interior_visual + ".bfxInteriorVisualOwner",
        source=True,
        destination=False,
        type="transform",
    ) or []
    if interior_owner != [result[1]]:
        raise RuntimeError("Expected interior visual owner link to target the piece.")
    interior_visual_shapes = cmds.listRelatives(interior_visual, shapes=True, fullPath=True, type="mesh") or []
    if not interior_visual_shapes or cmds.getAttr(interior_visual_shapes[0] + ".visibility") != 1:
        raise RuntimeError("Expected interior visual mesh shape to be visible.")
    if interior_visual_shapes[0] not in visible_hit_meshes:
        raise RuntimeError("Expected click hit-testing to include the visible interior cut mesh.")
    if "bfxInteriorMaterialSG" not in (cmds.listConnections(interior_visual_shapes[0], type="shadingEngine") or []):
        raise RuntimeError("Expected interior visual mesh to use the interior display material.")
    linked_source_patch_debug_meshes = cmds.listConnections(
        result[1] + ".bfxSourcePatchDebugMeshLink",
        source=True,
        destination=False,
        type="transform",
    ) or []
    if linked_source_patch_debug_meshes != [source_patch_debug_mesh]:
        raise RuntimeError("Expected piece source-patch message link to target the debug mesh.")
    linked_source_patch_owner = cmds.listConnections(
        source_patch_debug_mesh + ".bfxSourcePatchOwner",
        source=True,
        destination=False,
        type="transform",
    ) or []
    if linked_source_patch_owner != [result[1]]:
        raise RuntimeError("Expected source-patch debug mesh owner link to target the piece.")
    if bfx_interactive.source_patch_debug_meshes_for_piece(result[1]) != [source_patch_debug_mesh]:
        raise RuntimeError("Expected Python helper to recover source-patch debug mesh from native links.")
    debug_patch_faces = face_indices(source_patch_debug_mesh, "bfxSourcePatchFaces")
    debug_patch_materials = face_indices(source_patch_debug_mesh, "bfxSourcePatchFaceMaterialIndices")
    if not debug_patch_faces or len(debug_patch_faces) != len(debug_patch_materials):
        raise RuntimeError("Expected source-patch debug material metadata.")
    if cmds.getAttr(source_patch_debug_mesh + ".bfxSourcePatchArea") <= 0.0:
        raise RuntimeError("Expected source-patch debug mesh to report positive area.")
    debug_patch_component = "%s.f[0]" % source_patch_debug_mesh
    if not cmds.sets(debug_patch_component, isMember=source_exterior_group):
        raise RuntimeError("Expected source-patch debug face to preserve the source shading group.")
    if not cmds.objExists("bfxGroundMaterialSG"):
        raise RuntimeError("Expected ground display material to be created.")

    repeat_source = result[1]
    repeat_asset = bfx_interactive.asset_for_source_object(repeat_source)
    if not repeat_asset:
        raise RuntimeError("Expected generated piece to have an auto-prepared asset.")
    repeat_source_rigid_bodies = bfx_interactive.rigid_bodies_for_nodes([repeat_source])
    if not repeat_source_rigid_bodies:
        raise RuntimeError("Expected generated source piece to have a rigid body before repeat fracture.")
    repeat_bbox = cmds.exactWorldBoundingBox(repeat_source)
    repeat_point = (
        (repeat_bbox[0] + repeat_bbox[3]) * 0.5,
        (repeat_bbox[1] + repeat_bbox[4]) * 0.5,
        (repeat_bbox[2] + repeat_bbox[5]) * 0.5,
    )
    repeat_result = bfx_interactive.fracture_asset_at_point(
        repeat_asset,
        repeat_point,
        fracture_set=fracture_set,
        radius=-1.0,
        rigid_bodies=True,
        hide_source=True,
        create_ground=False,
        gravity=True,
        impulse_strength=2.0,
        auto_prepare_pieces=False,
    )
    if len(repeat_result) < 3:
        raise RuntimeError("Expected repeated fracture to create at least two replacement pieces.")
    if cmds.getAttr(repeat_source + ".visibility"):
        raise RuntimeError("Expected repeated-fracture source piece to be hidden.")
    for old_rb in repeat_source_rigid_bodies:
        if cmds.objExists(old_rb):
            raise RuntimeError("Expected repeated-fracture source rigid body to be retired.")
    if len(bfx_interactive.rigid_bodies_for_nodes(repeat_result[1:])) != len(repeat_result) - 1:
        raise RuntimeError("Expected repeated-fracture pieces to receive rigid bodies.")

    session_summary = bfx_interactive.fracture_set_summary(fracture_set)
    if not session_summary["valid"]:
        raise RuntimeError("Expected repeated-fracture session summary to be valid: %s" % session_summary["warnings"])
    if session_summary["source_patch_visual_warnings"]:
        raise RuntimeError(
            "Expected source-patch visual session validation to be clean: %s"
            % session_summary["source_patch_visual_warnings"]
        )
    if cmds.getAttr(fracture_set + ".bfxExpectRigidBodies") != 1:
        raise RuntimeError("Expected compiled fracture set to record rigid-body validation intent.")
    if cmds.getAttr(fracture_set + ".bfxExpectGround") != 1:
        raise RuntimeError("Expected compiled fracture set to record ground validation intent.")
    if cmds.getAttr(fracture_set + ".bfxExpectGravity") != 1:
        raise RuntimeError("Expected compiled fracture set to record gravity validation intent.")
    if repeat_source not in session_summary["retired_pieces"]:
        raise RuntimeError("Expected repeated-fracture source piece to be reported as retired.")
    for repeat_piece in repeat_result[1:]:
        if repeat_piece not in session_summary["active_pieces"]:
            raise RuntimeError("Expected repeated-fracture replacement piece to be reported as active.")
    if set(session_summary["active_pieces"]) != set(bfx_interactive.active_pieces_for_fracture_set(fracture_set)):
        raise RuntimeError("Expected active piece helper to match session summary.")
    if set(session_summary["retired_pieces"]) != set(bfx_interactive.retired_pieces_for_fracture_set(fracture_set)):
        raise RuntimeError("Expected retired piece helper to match session summary.")
    if cmds.getAttr(fracture_set + ".bfxActivePieceCount") != len(session_summary["active_pieces"]):
        raise RuntimeError("Expected bfxFractureSet active piece count to match session summary.")
    if cmds.getAttr(fracture_set + ".bfxRetiredPieceCount") != len(session_summary["retired_pieces"]):
        raise RuntimeError("Expected bfxFractureSet retired piece count to match session summary.")
    if session_summary["last_fracture"] != repeat_result[0]:
        raise RuntimeError("Expected session summary to report the repeated fracture as last fracture.")
    if session_summary["last_fracture_group"]["piece_count"] != len(repeat_result) - 1:
        raise RuntimeError("Expected last fracture summary to report repeated-fracture piece count.")
    if bfx_interactive.pieces_for_last_fracture(fracture_set) != list(repeat_result[1:]):
        raise RuntimeError("Expected last-fracture piece helper to return repeated-fracture pieces.")
    selected_last_pieces = bfx_interactive.select_last_fracture_pieces(fracture_set)
    if selected_last_pieces != list(repeat_result[1:]):
        raise RuntimeError("Expected last-fracture selection to select repeated-fracture pieces.")
    if result[1] in selected_last_pieces:
        raise RuntimeError("Expected last-fracture selection to skip older fracture pieces.")
    if cmds.getAttr(fracture_set + ".bfxLastFracture") != repeat_result[0]:
        raise RuntimeError("Expected fracture set node to store last fracture name.")
    if cmds.getAttr(fracture_set + ".bfxLastFracturePieceCount") != len(repeat_result) - 1:
        raise RuntimeError("Expected fracture set node to store last fracture piece count.")
    if cmds.getAttr(fracture_set + ".bfxLastFractureElapsedMs") <= 0.0:
        raise RuntimeError("Expected fracture set node to store last fracture elapsed time.")
    if result[1] not in session_summary["source_patch_visual_pieces"]:
        raise RuntimeError("Expected session summary to include source-patch visual pieces.")
    if result[1] not in bfx_interactive.source_patch_visual_pieces(result[1:]):
        raise RuntimeError("Expected helper to report source-patch visual pieces.")
    direct_visual_warnings = bfx_interactive.source_patch_visual_warnings(result[1:])
    if direct_visual_warnings:
        raise RuntimeError("Expected direct visual validation to be clean: %s" % direct_visual_warnings)
    feedback = bfx_interactive.fracture_result_feedback(result, fracture_set)
    if "BFX fracture: 8 piece(s)" not in feedback or "active=9" not in feedback or "retired=1" not in feedback:
        raise RuntimeError("Expected fracture feedback to include piece and session counts: %s" % feedback)
    if "warnings=0" not in feedback or "clips=" not in feedback:
        raise RuntimeError("Expected fracture feedback to include warning and clip stats: %s" % feedback)
    if len(session_summary["fracture_groups"]) != len(session_summary["fractures"]):
        raise RuntimeError("Expected session summary to expose fracture group metadata records.")
    first_fracture_summary = next(
        (item for item in session_summary["fracture_groups"] if item["node"] == result[0]),
        None,
    )
    if not first_fracture_summary:
        raise RuntimeError("Expected session summary to include first fracture group metadata.")
    if first_fracture_summary["impact"] != (0.0, 2.0, 0.0):
        raise RuntimeError("Expected session summary to report fracture impact point.")
    if abs(first_fracture_summary["impact_radius"] - -1.0) > 1.0e-6:
        raise RuntimeError("Expected session summary to report fracture impact radius.")
    if not first_fracture_summary["hide_source"] or not first_fracture_summary["rigid_bodies"]:
        raise RuntimeError("Expected session summary to report fracture hide/rigid flags.")
    if first_fracture_summary["source_patch_count"] != cmds.getAttr(result[0] + ".bfxSourcePatchCount"):
        raise RuntimeError("Expected session summary to report native source patch count.")
    if abs(first_fracture_summary["source_patch_area"] - cmds.getAttr(result[0] + ".bfxSourcePatchArea")) > 1.0e-6:
        raise RuntimeError("Expected session summary to report native source patch area.")
    if len(session_summary["piece_rigid_bodies"]) != len(bfx_interactive.rigid_bodies_for_nodes(session_summary["pieces"])):
        raise RuntimeError("Expected session summary rigid-body count to match tracked pieces.")
    if not session_summary["ground_helpers"] or not session_summary["gravity_helpers"]:
        raise RuntimeError("Expected session summary to report tracked ground and gravity helpers.")
    if source_patch_debug_mesh not in session_summary["source_patches"]:
        raise RuntimeError("Expected session summary to include linked source-patch debug meshes.")
    if interior_visual not in session_summary["interior_visuals"]:
        raise RuntimeError("Expected session summary to include linked interior visual meshes.")
    if cmds.getAttr(fracture_set + ".bfxSourcePatchCount") != len(session_summary["source_patches"]):
        raise RuntimeError("Expected bfxFractureSet source patch count to match recovered patch meshes.")
    if cmds.getAttr(fracture_set + ".bfxInteriorVisualCount") != len(session_summary["interior_visuals"]):
        raise RuntimeError("Expected bfxFractureSet interior visual count to match recovered visual meshes.")
    if session_summary["source_patch_area"] <= 0.0:
        raise RuntimeError("Expected session summary to report positive source patch area.")
    if abs(
        session_summary["source_patch_area"]
        - bfx_interactive.source_patch_area(session_summary["source_patches"])
    ) > 1.0e-6:
        raise RuntimeError("Expected session source patch area to match linked patch meshes.")
    selected_nodes = bfx_interactive.select_fracture_set_nodes(fracture_set, include_source_patches=True)
    if source_patch_debug_mesh not in selected_nodes:
        raise RuntimeError("Expected session selection helper to include linked source-patch debug meshes.")
    if interior_visual not in selected_nodes:
        raise RuntimeError("Expected session selection helper to include linked interior visual meshes.")
    active_selected_nodes = bfx_interactive.select_fracture_set_nodes(
        fracture_set,
        include_source_patches=True,
        include_retired_pieces=False,
    )
    if repeat_source in active_selected_nodes:
        raise RuntimeError("Expected active-only session selection to skip retired source piece.")
    for repeat_piece in repeat_result[1:]:
        if repeat_piece not in active_selected_nodes:
            raise RuntimeError("Expected active-only session selection to include replacement pieces.")
    live_piece_selection = bfx_interactive.select_active_fracture_pieces(fracture_set)
    if set(live_piece_selection) != set(session_summary["active_pieces"]):
        raise RuntimeError("Expected live-piece selection helper to select active pieces only.")
    if repeat_source in live_piece_selection:
        raise RuntimeError("Expected live-piece selection helper to skip retired source piece.")
    cmds.select(clear=True)

    set_assets = bfx_interactive.assets_for_fracture_set(fracture_set)
    set_pieces = bfx_interactive.pieces_for_fracture_set(fracture_set)
    set_fractures = bfx_interactive.fractures_for_fracture_set(fracture_set)
    set_physics_helpers = bfx_interactive.physics_helpers_for_fracture_set(fracture_set)

    impact_marker = bfx_interactive.create_impact_marker((0.0, 2.0, 0.0), 0.75)
    bfx_interactive.add_impacts_to_fracture_set(fracture_set, [impact_marker])
    set_impacts = bfx_interactive.impacts_for_fracture_set(fracture_set)
    if impact_marker not in set_impacts:
        raise RuntimeError("Expected fracture set to track impact marker.")
    if cmds.getAttr(fracture_set + ".bfxImpactCount") != len(set_impacts):
        raise RuntimeError("Expected bfxFractureSet impact count to match tracked markers.")
    if abs(cmds.getAttr(impact_marker + ".bfxImpactRadius") - 0.75) > 1.0e-6:
        raise RuntimeError("Expected impact marker radius metadata.")
    if abs(cmds.getAttr(impact_marker + ".bfxImpactDiameter") - 1.5) > 1.0e-6:
        raise RuntimeError("Expected impact marker diameter metadata.")
    if cmds.getAttr(impact_marker + ".bfxImpactPosition") != "0.000000 2.000000 0.000000":
        raise RuntimeError("Expected impact marker readable position metadata.")
    impact_session_summary = bfx_interactive.fracture_set_summary(fracture_set)
    if len(impact_session_summary["impact_markers"]) != len(set_impacts):
        raise RuntimeError("Expected session summary to expose tracked impact marker records.")
    first_impact_summary = impact_session_summary["impact_markers"][0]
    if abs(first_impact_summary["radius"] - 0.75) > 1.0e-6:
        raise RuntimeError("Expected session summary to report impact marker radius.")
    if first_impact_summary["position"] != (0.0, 2.0, 0.0):
        raise RuntimeError("Expected session summary to report impact marker position.")
    if not first_impact_summary["valid"]:
        raise RuntimeError("Expected impact marker summary metadata to be valid.")
    marker_shapes = cmds.listRelatives(impact_marker, shapes=True, fullPath=True, type="mesh") or []
    marker_shading = cmds.listConnections(marker_shapes[0], type="shadingEngine") if marker_shapes else []
    if "bfxImpactMaterialSG" not in (marker_shading or []):
        raise RuntimeError("Expected impact marker to use bfxImpactMaterialSG.")

    tracked_pattern_preview = bfx_interactive.preview_asset_pattern(asset, fracture_set=fracture_set, limit=3)
    tracked_proxy_preview = bfx_interactive.preview_asset_proxies(asset, fracture_set=fracture_set, limit=1)
    set_previews = bfx_interactive.previews_for_fracture_set(fracture_set)
    if tracked_pattern_preview[0] not in set_previews or tracked_proxy_preview[0] not in set_previews:
        raise RuntimeError("Expected fracture set to track preview groups.")
    if cmds.getAttr(fracture_set + ".bfxPreviewCount") != len(set_previews):
        raise RuntimeError("Expected bfxFractureSet preview count to match tracked previews.")

    selected = bfx_interactive.select_fracture_set_nodes(fracture_set)
    if (
        fracture_set not in selected
        or result[0] not in selected
        or impact_marker not in selected
        or "bfxGround" not in selected
        or "bfxGravity" not in selected
        or tracked_pattern_preview[0] not in selected
        or tracked_proxy_preview[0] not in selected
    ):
        raise RuntimeError("Expected select_fracture_set_nodes to select tracked session nodes.")

    cleanup_rigid_bodies = bfx_interactive.rigid_bodies_for_nodes(set_pieces)
    if not cleanup_rigid_bodies:
        raise RuntimeError("Expected cleanup test to find tracked rigid bodies.")
    deleted = bfx_interactive.delete_fracture_set_nodes(
        fracture_set,
        delete_physics_helpers=True,
    )
    if len(deleted) < 6:
        raise RuntimeError("Expected cleanup to delete tracked assets, pieces, fractures, markers, and physics.")
    for rb in cleanup_rigid_bodies:
        if cmds.objExists(rb):
            raise RuntimeError("Expected cleanup to delete tracked rigid bodies.")
    if cmds.objExists("bfxGround"):
        raise RuntimeError("Expected cleanup to delete bfxGround when requested.")
    if cmds.objExists("bfxGravity"):
        raise RuntimeError("Expected cleanup to delete bfxGravity when requested.")
    snapshot = bfx_interactive.refresh_fracture_set(fracture_set)
    if (
        snapshot["assets"]
        or snapshot["pieces"]
        or snapshot["fractures"]
        or snapshot["impacts"]
        or snapshot["physics_helpers"]
        or snapshot["previews"]
    ):
        raise RuntimeError("Expected fracture set to be empty after cleanup.")
    if not cmds.objExists(fracture_set):
        raise RuntimeError("Expected cleanup to keep the fracture set node by default.")
    cleanup_summary = bfx_interactive.fracture_set_summary(fracture_set)
    if not cleanup_summary["valid"]:
        raise RuntimeError("Expected cleaned fracture set summary to be valid.")
    if cleanup_summary["assets"] or cleanup_summary["pieces"] or cleanup_summary["physics_helpers"]:
        raise RuntimeError("Expected cleaned fracture set summary to be empty.")
    if cleanup_summary["previews"]:
        raise RuntimeError("Expected cleaned fracture set summary to have no previews.")
    for preview in set_previews:
        if cmds.objExists(preview):
            raise RuntimeError("Expected cleanup to delete tracked preview nodes.")

    cmds.currentTime(1, edit=True)
    drop_cube = make_cube("bfxDropCube", 0, 4, 0)
    cmds.select(drop_cube, replace=True)
    drop_asset = bfx_interactive.prepare_selected(
        pattern="grid",
        cells_x=2,
        cells_y=1,
        cells_z=1,
    )
    drop_fracture_set = bfx_interactive.create_fracture_set("bfxDropSet#")
    drop_result = bfx_interactive.fracture_asset_at_point(
        drop_asset,
        (0.0, 4.0, 0.0),
        fracture_set=drop_fracture_set,
        radius=-1.0,
        rigid_bodies=True,
        hide_source=True,
        create_ground=True,
        ground_size=10.0,
        ground_y=0.0,
        gravity=True,
        playback_start=1.0,
        playback_end=48.0,
        solver_step_size=0.02,
        collision_tolerance=0.015,
        impulse_strength=0.0,
        auto_prepare_pieces=False,
    )
    if len(drop_result) != 3:
        raise RuntimeError("Expected drop playback fracture to create two pieces.")
    if abs(cmds.playbackOptions(query=True, minTime=True) - 1.0) > 1.0e-6:
        raise RuntimeError("Expected playback start frame to be configured by BFX helper.")
    if abs(cmds.playbackOptions(query=True, maxTime=True) - 48.0) > 1.0e-6:
        raise RuntimeError("Expected playback end frame to be configured by BFX helper.")
    if abs(cmds.currentTime(query=True) - 1.0) > 1.0e-6:
        raise RuntimeError("Expected BFX helper to reset current time to playback start.")
    solvers = cmds.ls(type="rigidSolver") or []
    if not solvers:
        raise RuntimeError("Expected Maya rigid solver after creating BFX rigid bodies.")
    solver = solvers[0]
    if abs(cmds.getAttr(solver + ".startTime") - 1.0) > 1.0e-6:
        raise RuntimeError("Expected BFX helper to configure rigid solver start time.")
    if abs(cmds.getAttr(solver + ".stepSize") - 0.02) > 1.0e-6:
        raise RuntimeError("Expected BFX helper to configure rigid solver step size.")
    if abs(cmds.getAttr(solver + ".collisionTolerance") - 0.015) > 1.0e-6:
        raise RuntimeError("Expected BFX helper to configure rigid solver collision tolerance.")
    drop_piece = drop_result[1]
    drop_start_y = cmds.xform(drop_piece, query=True, worldSpace=True, translation=True)[1]
    drop_initial_positions = bfx_interactive._piece_positions(drop_result[1:])
    drop_advance = bfx_interactive.advance_fracture_session_playback(drop_fracture_set)
    if abs(drop_advance["frame"] - 48.0) > 1.0e-6:
        raise RuntimeError("Expected BFX playback advance helper to use the stored initial playback end.")
    drop_end_y = cmds.xform(drop_piece, query=True, worldSpace=True, translation=True)[1]
    moved_pieces = [
        piece
        for piece in drop_initial_positions
        if piece in drop_advance["positions"]
        and drop_advance["positions"][piece][1] < drop_initial_positions[piece][1] - 0.1
    ]
    if drop_end_y >= drop_start_y - 0.25 or not moved_pieces:
        raise RuntimeError("Expected rigid-body playback to move fractured piece downward.")
    runtime_settings = bfx_interactive.apply_runtime_scene_settings(
        drop_fracture_set,
        create_ground=True,
        ground_size=12.0,
        ground_y=-0.25,
        gravity=True,
        gravity_magnitude=6.5,
        setup_playback=True,
        playback_start=3.0,
        playback_end=36.0,
        reset_to_start=True,
        solver_step_size=0.015,
        collision_tolerance=0.012,
        friction=0.7,
        bounciness=0.05,
    )
    if runtime_settings["fracture_set"] != drop_fracture_set:
        raise RuntimeError("Expected runtime scene setup to target the requested fracture set.")
    if runtime_settings["ground"] != "bfxGround" or runtime_settings["gravity"] != "bfxGravity":
        raise RuntimeError("Expected runtime scene setup to return tracked default helper names.")
    if not runtime_settings["rigid_bodies"]:
        raise RuntimeError("Expected runtime scene setup to retune active piece rigid bodies.")
    if abs(cmds.getAttr("bfxGravity.magnitude") - 6.5) > 1.0e-6:
        raise RuntimeError("Expected runtime scene setup to retune gravity magnitude.")
    if abs(cmds.getAttr("bfxGround.translateY") - -0.25) > 1.0e-6:
        raise RuntimeError("Expected runtime scene setup to retune ground height.")
    if abs(cmds.getAttr(drop_fracture_set + ".bfxRuntimeGroundSize") - 12.0) > 1.0e-6:
        raise RuntimeError("Expected fracture set to store runtime ground size.")
    if abs(cmds.getAttr(drop_fracture_set + ".bfxRuntimeGroundY") - -0.25) > 1.0e-6:
        raise RuntimeError("Expected fracture set to store runtime ground height.")
    if abs(cmds.getAttr(drop_fracture_set + ".bfxRuntimeGravityMagnitude") - 6.5) > 1.0e-6:
        raise RuntimeError("Expected fracture set to store runtime gravity magnitude.")
    if abs(cmds.getAttr(drop_fracture_set + ".bfxRuntimePlaybackStart") - 3.0) > 1.0e-6:
        raise RuntimeError("Expected fracture set to store runtime playback start.")
    if abs(cmds.getAttr(drop_fracture_set + ".bfxRuntimePlaybackEnd") - 36.0) > 1.0e-6:
        raise RuntimeError("Expected fracture set to store runtime playback end.")
    if abs(cmds.getAttr(drop_fracture_set + ".bfxRuntimeSolverStepSize") - 0.015) > 1.0e-6:
        raise RuntimeError("Expected fracture set to store runtime solver step size.")
    if abs(cmds.getAttr(drop_fracture_set + ".bfxRuntimeCollisionTolerance") - 0.012) > 1.0e-6:
        raise RuntimeError("Expected fracture set to store runtime collision tolerance.")
    if abs(cmds.getAttr(drop_fracture_set + ".bfxRuntimeFriction") - 0.7) > 1.0e-6:
        raise RuntimeError("Expected fracture set to store runtime friction.")
    if abs(cmds.getAttr(drop_fracture_set + ".bfxRuntimeBounciness") - 0.05) > 1.0e-6:
        raise RuntimeError("Expected fracture set to store runtime bounciness.")
    tuned_rb = runtime_settings["rigid_bodies"][0]
    if abs(cmds.getAttr(tuned_rb + ".dynamicFriction") - 0.7) > 1.0e-6:
        raise RuntimeError("Expected runtime scene setup to retune rigid-body friction.")
    if abs(cmds.getAttr(tuned_rb + ".bounciness") - 0.05) > 1.0e-6:
        raise RuntimeError("Expected runtime scene setup to retune rigid-body bounciness.")
    runtime_summary = bfx_interactive.fracture_set_summary(drop_fracture_set)
    if not runtime_summary["physics_expectations"]["rigid_bodies"]:
        raise RuntimeError("Expected runtime summary to preserve rigid-body validation intent.")
    if not runtime_summary["physics_expectations"]["ground"]:
        raise RuntimeError("Expected runtime summary to preserve ground validation intent.")
    if not runtime_summary["physics_expectations"]["gravity"]:
        raise RuntimeError("Expected runtime summary to preserve gravity validation intent.")
    if abs(runtime_summary["playback"]["min_time"] - 3.0) > 1.0e-6:
        raise RuntimeError("Expected runtime summary to report updated playback start.")
    if abs(runtime_summary["playback"]["max_time"] - 36.0) > 1.0e-6:
        raise RuntimeError("Expected runtime summary to report updated playback end.")
    if abs(runtime_summary["runtime_settings"]["gravity_magnitude"] - 6.5) > 1.0e-6:
        raise RuntimeError("Expected runtime summary to report stored gravity magnitude.")
    if abs(runtime_summary["runtime_settings"]["ground_y"] - -0.25) > 1.0e-6:
        raise RuntimeError("Expected runtime summary to report stored ground height.")
    if abs(runtime_summary["runtime_settings"]["friction"] - 0.7) > 1.0e-6:
        raise RuntimeError("Expected runtime summary to report stored friction.")
    if abs(runtime_summary["runtime_settings"]["bounciness"] - 0.05) > 1.0e-6:
        raise RuntimeError("Expected runtime summary to report stored bounciness.")
    if not runtime_summary["solvers"]:
        raise RuntimeError("Expected runtime summary to report Maya rigid solver settings.")
    if abs(runtime_summary["solvers"][0]["step_size"] - 0.015) > 1.0e-6:
        raise RuntimeError("Expected runtime summary to report updated solver step size.")
    if abs(runtime_summary["solvers"][0]["collision_tolerance"] - 0.012) > 1.0e-6:
        raise RuntimeError("Expected runtime summary to report updated solver collision tolerance.")
    reset_playback = bfx_interactive.reset_fracture_session_playback(drop_fracture_set)
    if abs(reset_playback["frame"] - 3.0) > 1.0e-6:
        raise RuntimeError("Expected BFX playback reset helper to use stored runtime start frame.")
    if not reset_playback["restored_pieces"]:
        raise RuntimeError("Expected BFX playback reset helper to restore captured piece transforms.")
    if not reset_playback["rebuilt_rigid_bodies"]:
        raise RuntimeError("Expected BFX playback reset helper to rebuild active piece rigid bodies.")
    if abs(reset_playback["playback"]["min_time"] - 3.0) > 1.0e-6:
        raise RuntimeError("Expected BFX playback reset helper to preserve stored playback start.")
    if abs(reset_playback["playback"]["max_time"] - 36.0) > 1.0e-6:
        raise RuntimeError("Expected BFX playback reset helper to preserve stored playback end.")
    advanced_playback = bfx_interactive.advance_fracture_session_playback(drop_fracture_set)
    if abs(advanced_playback["frame"] - 36.0) > 1.0e-6:
        raise RuntimeError("Expected BFX playback advance helper to use stored runtime end frame.")

    local_radius_cube = make_cube("bfxLocalRadiusCube", -4, 2, 0)
    cmds.select(local_radius_cube, replace=True)
    local_asset = bfx_interactive.prepare_selected(
        pattern="grid",
        cells_x=2,
        cells_y=1,
        cells_z=1,
        proxy_x=4,
        proxy_y=1,
        proxy_z=1,
    )
    if bfx_interactive.asset_proxy_count(local_asset) != 4:
        raise RuntimeError("Expected local-radius test asset to use four proxy cells.")
    local_fracture_set = bfx_interactive.create_fracture_set("bfxLocalRadiusSet#")
    local_result = bfx_interactive.fracture_asset_at_point(
        local_asset,
        (-4.75, 2.0, 0.0),
        fracture_set=local_fracture_set,
        radius=0.35,
        rigid_bodies=False,
        hide_source=True,
        display_materials=True,
        show_impact_marker=True,
        auto_prepare_pieces=False,
    )
    if len(local_result) < 3:
        raise RuntimeError("Expected local-radius fracture to create fractured and preserved pieces.")
    local_convex_counts = [
        cmds.getAttr(piece + ".bfxConvexCount")
        for piece in local_result[1:]
        if cmds.objExists(piece + ".bfxConvexCount")
    ]
    if not any(count > 1 for count in local_convex_counts):
        raise RuntimeError("Expected local-radius fracture to preserve an outside multi-convex piece.")
    local_hidden_internal_faces = [
        cmds.getAttr(piece + ".bfxHiddenInternalFaceCount")
        for piece in local_result[1:]
        if cmds.objExists(piece + ".bfxHiddenInternalFaceCount")
    ]
    if not any(count > 0 for count in local_hidden_internal_faces):
        raise RuntimeError("Expected multi-convex piece output to hide internal contact faces.")
    if not cmds.objExists("bfxImpactMarker1") and not cmds.ls("bfxImpactMarker*"):
        raise RuntimeError("Expected local-radius fracture to create an impact marker.")
    local_summary = bfx_interactive.fracture_set_summary(local_fracture_set)
    if any(local_summary["physics_expectations"].values()):
        raise RuntimeError("Expected non-rigid local-radius fracture to disable physics validation intent.")
    if cmds.getAttr(local_fracture_set + ".bfxExpectRigidBodies") != 0:
        raise RuntimeError("Expected non-rigid local-radius set to store disabled rigid-body validation intent.")
    if cmds.getAttr(local_fracture_set + ".bfxExpectGround") != 0:
        raise RuntimeError("Expected non-rigid local-radius set to store disabled ground validation intent.")
    if cmds.getAttr(local_fracture_set + ".bfxExpectGravity") != 0:
        raise RuntimeError("Expected non-rigid local-radius set to store disabled gravity validation intent.")
    if local_summary["warnings"]:
        raise RuntimeError("Expected non-rigid local-radius fracture summary to avoid physics warnings: %s" % local_summary["warnings"])
    if len(local_summary["fracture_groups"]) != 1:
        raise RuntimeError("Expected local-radius fracture set to summarize one fracture group.")
    if abs(local_summary["fracture_groups"][0]["impact_radius"] - 0.35) > 1.0e-6:
        raise RuntimeError("Expected local-radius fracture group summary to report customized radius.")
    if local_summary["fracture_groups"][0]["impact"] != (-4.75, 2.0, 0.0):
        raise RuntimeError("Expected local-radius fracture group summary to report impact point.")
    if len(local_summary["impact_markers"]) != 1:
        raise RuntimeError("Expected local-radius fracture set to summarize one impact marker.")
    if abs(local_summary["impact_markers"][0]["radius"] - 0.35) > 1.0e-6:
        raise RuntimeError("Expected local-radius summary to report customized impact radius.")
    if local_summary["impact_markers"][0]["position"] != (-4.75, 2.0, 0.0):
        raise RuntimeError("Expected local-radius summary to report clicked impact point.")
    if not local_summary["impact_markers"][0]["valid"]:
        raise RuntimeError("Expected local-radius impact marker metadata to be valid.")
    local_impact_marker = local_summary["impact_markers"][0]["node"]
    if local_summary["last_impacts"] != [local_impact_marker]:
        raise RuntimeError("Expected local-radius summary to report latest impact marker.")
    if local_summary["last_impact_markers"][0]["node"] != local_impact_marker:
        raise RuntimeError("Expected local-radius summary to expose latest impact marker metadata.")
    if bfx_interactive.impacts_for_last_fracture(local_fracture_set) != [local_impact_marker]:
        raise RuntimeError("Expected latest-fracture impact helper to recover marker.")
    if bfx_interactive.select_last_impact_markers(local_fracture_set) != [local_impact_marker]:
        raise RuntimeError("Expected latest-impact selection helper to select marker.")
    if cmds.getAttr(local_fracture_set + ".bfxLastImpactMarker") != local_impact_marker:
        raise RuntimeError("Expected fracture set node to store latest impact marker name.")
    if abs(cmds.getAttr(local_fracture_set + ".bfxLastImpactRadius") - 0.35) > 1.0e-6:
        raise RuntimeError("Expected fracture set node to store latest impact radius.")
    if abs(cmds.getAttr(local_fracture_set + ".bfxLastImpactX") - -4.75) > 1.0e-6:
        raise RuntimeError("Expected fracture set node to store latest impact X.")
    if abs(cmds.getAttr(local_fracture_set + ".bfxLastImpactY") - 2.0) > 1.0e-6:
        raise RuntimeError("Expected fracture set node to store latest impact Y.")
    if abs(cmds.getAttr(local_fracture_set + ".bfxLastImpactZ") - 0.0) > 1.0e-6:
        raise RuntimeError("Expected fracture set node to store latest impact Z.")
    local_feedback = bfx_interactive.fracture_result_feedback(local_result, local_fracture_set)
    if "radius=0.350" not in local_feedback or "hit=(-4.750,2.000,0.000)" not in local_feedback:
        raise RuntimeError("Expected local fracture feedback to include latest impact radius/position: %s" % local_feedback)
    if "warnings=0" not in local_feedback:
        raise RuntimeError("Expected non-rigid local fracture feedback to be warning-free: %s" % local_feedback)
    if set(bfx_interactive.impacts_for_fracture_group(local_result[0])) != {local_impact_marker}:
        raise RuntimeError("Expected fracture group to recover its linked impact marker.")
    local_recovery_set = bfx_interactive.create_fracture_set("bfxLocalRecoverySet#")
    bfx_interactive.add_fractures_to_fracture_set(local_recovery_set, [local_result[0]])
    local_recovered_impacts = set(bfx_interactive.impacts_for_fracture_set(local_recovery_set))
    if local_recovered_impacts != {local_impact_marker}:
        raise RuntimeError("Expected group-only fracture set to recover linked impact marker.")
    if cmds.getAttr(local_recovery_set + ".bfxImpactCount") != 1:
        raise RuntimeError("Expected recovered impact count to include linked marker.")
    cmds.delete(local_recovery_set)

    cmds.polySphere(radius=1.0, subdivisionsX=12, subdivisionsY=8, name="bfxOccupancySphere")
    occupancy_asset = bfx_interactive.prepare_selected(
        cells_x=2,
        cells_y=2,
        cells_z=2,
        proxy_x=5,
        proxy_y=5,
        proxy_z=5,
        mesh_occupancy=True,
    )
    occupancy_proxy_count = bfx_interactive.asset_proxy_count(occupancy_asset)
    if occupancy_proxy_count <= 0 or occupancy_proxy_count >= 125:
        raise RuntimeError("Expected mesh occupancy to create a partial proxy grid.")
    if cmds.getAttr(occupancy_asset + ".bfxMeshOccupancyMethod") != "triangleSAT+bidirectionalRay":
        raise RuntimeError("Expected triangle-aware mesh occupancy metadata.")
    if cmds.getAttr(occupancy_asset + ".bfxOccupiedProxyCellCount") != occupancy_proxy_count:
        raise RuntimeError("Expected occupied-cell metadata to match cached proxy count.")
    if cmds.getAttr(occupancy_asset + ".bfxTotalProxyCellCount") != 125:
        raise RuntimeError("Expected total occupancy-grid cell metadata.")
    proxy_preview = bfx_interactive.preview_asset_proxies(occupancy_asset, limit=5)
    if len(proxy_preview) != 6:
        raise RuntimeError("Expected proxy preview group plus five proxy meshes.")
    if not cmds.objExists(proxy_preview[0]):
        raise RuntimeError("Expected proxy preview group to exist.")

    thin_surface = str(cmds.polyPlane(width=2.0, height=2.0, subdivisionsX=1, subdivisionsY=1, name="bfxThinSurface")[0])
    cmds.select(thin_surface, replace=True)
    thin_surface_asset = bfx_interactive.prepare_selected(
        cells_x=2,
        cells_y=1,
        cells_z=1,
        proxy_x=5,
        proxy_y=1,
        proxy_z=5,
        mesh_occupancy=True,
    )
    if bfx_interactive.asset_proxy_count(thin_surface_asset) != 25:
        raise RuntimeError("Expected triangle-aware occupancy to cover every proxy cell crossed by a thin surface.")
    if cmds.getAttr(thin_surface_asset + ".bfxMeshOccupancyMethod") != "triangleSAT+bidirectionalRay":
        raise RuntimeError("Expected thin-surface preparation to use triangle-aware occupancy.")

    slice_cube = make_cube("bfxSliceCube", 4, 2, 0)
    cmds.select(slice_cube, replace=True)
    slice_asset = bfx_interactive.prepare_selected(
        pattern="slice",
        cells_x=4,
        slice_angle=25.0,
    )
    if bfx_interactive.asset_pattern_name(slice_asset) != "maya-slice":
        raise RuntimeError("Expected slice pattern to be prepared from helper options.")
    slice_preview = bfx_interactive.preview_asset_pattern(slice_asset, limit=4)
    if len(slice_preview) != 5:
        raise RuntimeError("Expected slice pattern preview group plus four slice cells.")
    cmds.select(slice_asset, replace=True)
    slice_result = cmds.bfxFracture(radius=-1.0, rigidBodies=False, hideSource=True)
    if len(slice_result) != 5:
        raise RuntimeError("Expected slice fracture group plus four pieces.")

    cmds.undoInfo(state=True)
    undo_cube = make_cube("bfxUndoCube", 8, 2, 0)
    cmds.select(undo_cube, replace=True)
    undo_asset = bfx_interactive.prepare_selected(
        pattern="grid",
        cells_x=2,
        cells_y=1,
        cells_z=1,
    )
    pre_undo_groups = set(cmds.ls("bfxFracture*", type="transform") or [])
    cmds.select(undo_asset, replace=True)
    undo_result = cmds.bfxFracture(radius=-1.0, rigidBodies=False, hideSource=True)
    if len(undo_result) != 3:
        raise RuntimeError("Expected undo test fracture group plus two pieces.")
    if cmds.getAttr(undo_cube + ".visibility"):
        raise RuntimeError("Expected undo test source to be hidden after fracture.")
    cmds.undo()
    for node in undo_result:
        if cmds.objExists(node):
            raise RuntimeError("Expected bfxFracture undo to delete generated output node: %s" % node)
    if not cmds.getAttr(undo_cube + ".visibility"):
        raise RuntimeError("Expected bfxFracture undo to restore source visibility.")
    cmds.redo()
    if cmds.getAttr(undo_cube + ".visibility"):
        raise RuntimeError("Expected bfxFracture redo to hide source again.")
    post_redo_groups = set(cmds.ls("bfxFracture*", type="transform") or [])
    if not (post_redo_groups - pre_undo_groups):
        raise RuntimeError("Expected bfxFracture redo to recreate an output group.")

    prepare_undo_cube = make_cube("bfxPrepareUndoCube", 11, 2, 0)
    cmds.select(prepare_undo_cube, replace=True)
    prepare_undo_result = cmds.bfxPrepare(pattern="voronoi", sites=5, seed=17)
    prepare_undo_asset = str(bfx_interactive._as_list(prepare_undo_result)[0])
    if not cmds.objExists(prepare_undo_asset):
        raise RuntimeError("Expected bfxPrepare to create an undo test asset.")
    if cmds.nodeType(prepare_undo_asset) != "bfxAsset":
        raise RuntimeError("Expected bfxPrepare undo test result to be a bfxAsset.")
    cmds.undo()
    if cmds.objExists(prepare_undo_asset):
        raise RuntimeError("Expected bfxPrepare undo to delete created asset: %s" % prepare_undo_asset)
    if (cmds.ls(selection=True) or []) != [prepare_undo_cube]:
        raise RuntimeError("Expected bfxPrepare undo to restore source selection.")
    cmds.redo()
    prepare_redo_selection = cmds.ls(selection=True) or []
    if len(prepare_redo_selection) != 1 or cmds.nodeType(prepare_redo_selection[0]) != "bfxAsset":
        raise RuntimeError("Expected bfxPrepare redo to select the recreated bfxAsset.")
    if bfx_interactive.asset_pattern_name(prepare_redo_selection[0]) != "maya-voronoi":
        raise RuntimeError("Expected bfxPrepare redo to preserve prepared pattern options.")

    source_select_cube = make_cube("bfxSourceSelectCube", 14, 2, 0)
    cmds.select(source_select_cube, replace=True)
    source_select_asset = bfx_interactive.prepare_selected(cells_x=2, cells_y=1, cells_z=1)
    if not cmds.objExists(source_select_asset):
        raise RuntimeError("Expected source-selection test asset to exist.")
    cmds.select(source_select_cube, replace=True)
    newest_source_select_asset = bfx_interactive.prepare_selected(pattern="voronoi", sites=5, seed=19)
    if not cmds.objExists(newest_source_select_asset):
        raise RuntimeError("Expected second source-selection asset to exist.")
    if bfx_interactive.asset_for_source_object(source_select_cube) != newest_source_select_asset:
        raise RuntimeError("Expected Python source lookup to prefer the newest connected bfxAsset.")
    cmds.select(source_select_cube, replace=True)
    source_info = [str(line) for line in bfx_interactive._as_list(cmds.bfxAssetInfo())]
    if ("asset=%s" % newest_source_select_asset) not in source_info:
        raise RuntimeError("Expected bfxAssetInfo to resolve source selection to the newest connected asset.")
    if "sourceVertices=8" not in source_info or "sourceTriangles=12" not in source_info:
        raise RuntimeError("Expected bfxAssetInfo to report prepared source topology metadata.")
    source_info_values = dict(line.split("=", 1) for line in source_info if "=" in line)
    if abs(float(source_info_values.get("sourceExtentX", "0")) - 2.0) > 1.0e-6:
        raise RuntimeError("Expected bfxAssetInfo to report source extent metadata.")
    if abs(float(source_info_values.get("sourceBoundsDiagonal", "0")) - (12.0 ** 0.5)) > 1.0e-4:
        raise RuntimeError("Expected bfxAssetInfo to report source diagonal metadata.")
    if int(source_info_values.get("sourceMeshSnapshotBytes", "0")) <= 0:
        raise RuntimeError("Expected bfxAssetInfo to report source mesh snapshot size.")
    if source_info_values.get("sourceMeshSnapshotParsed") != "1":
        raise RuntimeError("Expected bfxAssetInfo to parse source mesh snapshot.")
    if source_info_values.get("sourceSnapshotVertices") != "8":
        raise RuntimeError("Expected bfxAssetInfo to report parsed snapshot vertices.")
    if source_info_values.get("sourceSnapshotVertexNormals") != "8":
        raise RuntimeError("Expected bfxAssetInfo to report parsed snapshot vertex normals.")
    if source_info_values.get("sourceSnapshotFaceVertexUvs") != "24":
        raise RuntimeError("Expected bfxAssetInfo to report parsed snapshot face-vertex UVs.")
    if source_info_values.get("sourceSnapshotFaces") != "6":
        raise RuntimeError("Expected bfxAssetInfo to report parsed snapshot faces.")
    if int(source_info_values.get("sourceSnapshotShadingGroups", "0")) <= 0:
        raise RuntimeError("Expected bfxAssetInfo to report parsed snapshot shading groups.")
    cmds.select(source_select_cube, replace=True)
    pre_pattern_preview_groups = set(cmds.ls("bfxPatternPreview*", type="transform") or [])
    source_pattern_preview = bfx_interactive._as_list(cmds.bfxPreviewPattern(limit=2))
    if len(source_pattern_preview) != 3 or not cmds.objExists(str(source_pattern_preview[0])):
        raise RuntimeError("Expected bfxPreviewPattern to accept a connected source transform selection.")
    cmds.undo()
    for node in source_pattern_preview:
        if cmds.objExists(str(node)):
            raise RuntimeError("Expected bfxPreviewPattern undo to delete preview node: %s" % node)
    if (cmds.ls(selection=True) or []) != [source_select_cube]:
        raise RuntimeError("Expected bfxPreviewPattern undo to restore source selection.")
    cmds.redo()
    redone_pattern_groups = set(cmds.ls("bfxPatternPreview*", type="transform") or []) - pre_pattern_preview_groups
    if not redone_pattern_groups:
        raise RuntimeError("Expected bfxPreviewPattern redo to recreate a preview group.")
    cmds.undo()
    cmds.select(source_select_cube, replace=True)
    pre_proxy_preview_groups = set(cmds.ls("bfxProxyPreview*", type="transform") or [])
    source_proxy_preview = bfx_interactive._as_list(cmds.bfxPreviewProxies(limit=1))
    if len(source_proxy_preview) != 2 or not cmds.objExists(str(source_proxy_preview[0])):
        raise RuntimeError("Expected bfxPreviewProxies to accept a connected source transform selection.")
    cmds.undo()
    for node in source_proxy_preview:
        if cmds.objExists(str(node)):
            raise RuntimeError("Expected bfxPreviewProxies undo to delete preview node: %s" % node)
    if (cmds.ls(selection=True) or []) != [source_select_cube]:
        raise RuntimeError("Expected bfxPreviewProxies undo to restore source selection.")
    cmds.redo()
    redone_proxy_groups = set(cmds.ls("bfxProxyPreview*", type="transform") or []) - pre_proxy_preview_groups
    if not redone_proxy_groups:
        raise RuntimeError("Expected bfxPreviewProxies redo to recreate a preview group.")
    cmds.undo()
    cmds.select(source_select_cube, replace=True)
    source_select_result = cmds.bfxFracture(
        radius=-1.0,
        rigidBodies=False,
        hideSource=False,
        sourcePatches=True,
    )
    if len(source_select_result) != 6:
        raise RuntimeError("Expected bfxFracture to use the newest connected source asset.")
    debug_piece = str(source_select_result[1])
    if cmds.getAttr(debug_piece + ".bfxSourcePatchDebugEnabled") != 1:
        raise RuntimeError("Expected source-patch debug mesh to be enabled on generated piece.")
    source_patch_debug_mesh = cmds.getAttr(debug_piece + ".bfxSourcePatchDebugMesh") or ""
    if not source_patch_debug_mesh or not cmds.objExists(source_patch_debug_mesh):
        raise RuntimeError("Expected source-patch debug mesh transform to exist.")
    if bfx_interactive.source_patch_debug_meshes_for_piece(debug_piece) != [source_patch_debug_mesh]:
        raise RuntimeError("Expected source-patch helper to recover raw-command debug mesh.")
    if (cmds.listRelatives(source_patch_debug_mesh, parent=True, fullPath=False) or []) != [debug_piece]:
        raise RuntimeError("Expected source-patch debug mesh to be parented under its piece.")
    if cmds.getAttr(source_patch_debug_mesh + ".bfxSourcePatchDebugMesh") != 1:
        raise RuntimeError("Expected source-patch debug transform metadata.")
    if cmds.getAttr(source_patch_debug_mesh + ".bfxSourcePatchClipped") != 1:
        raise RuntimeError("Expected source-patch debug transform to report clipped source geometry.")
    if cmds.getAttr(source_patch_debug_mesh + ".bfxSourcePatchClipMode") != "convex":
        raise RuntimeError("Expected source-patch debug transform to report exact convex clipping.")
    if cmds.getAttr(source_patch_debug_mesh + ".bfxSourcePatchFaceCount") != cmds.getAttr(debug_piece + ".bfxSourcePatchFaceCount"):
        raise RuntimeError("Expected source-patch debug face count to match the owning piece.")
    if cmds.getAttr(source_patch_debug_mesh + ".bfxSourcePatchNormalCount") != cmds.getAttr(debug_piece + ".bfxSourcePatchNormalCount"):
        raise RuntimeError("Expected source-patch debug normal count to match the owning piece.")
    if cmds.getAttr(source_patch_debug_mesh + ".bfxSourcePatchUvCount") != cmds.getAttr(debug_piece + ".bfxSourcePatchUvCount"):
        raise RuntimeError("Expected source-patch debug UV count to match the owning piece.")
    debug_patch_faces = face_indices(source_patch_debug_mesh, "bfxSourcePatchFaces")
    debug_patch_materials = face_indices(source_patch_debug_mesh, "bfxSourcePatchFaceMaterialIndices")
    if debug_patch_faces != face_indices(debug_piece, "bfxSourcePatchFaces"):
        raise RuntimeError("Expected source-patch debug source faces to match the owning piece.")
    if debug_patch_materials != face_indices(debug_piece, "bfxSourcePatchFaceMaterialIndices"):
        raise RuntimeError("Expected source-patch debug material indices to match the owning piece.")
    if abs(
        cmds.getAttr(source_patch_debug_mesh + ".bfxSourcePatchArea")
        - cmds.getAttr(debug_piece + ".bfxSourcePatchArea")
    ) > 1.0e-6:
        raise RuntimeError("Expected source-patch debug area to match the owning piece.")
    if not (cmds.listRelatives(source_patch_debug_mesh, shapes=True, type="mesh") or []):
        raise RuntimeError("Expected source-patch debug transform to contain a mesh shape.")
    cmds.undo()
    if (cmds.ls(selection=True) or []) != [source_select_cube]:
        raise RuntimeError("Expected source-selection fracture undo to restore source selection.")
    for node in source_select_result:
        if cmds.objExists(node):
            raise RuntimeError("Expected source-selection fracture undo to delete output node: %s" % node)
    if cmds.objExists(source_patch_debug_mesh):
        raise RuntimeError("Expected source-selection fracture undo to delete source-patch debug mesh.")

    # Prepared fragment caches must remain in object space so a later fracture
    # follows the fragment's current transform instead of its preparation pose.
    moving_source = make_cube("bfxMovingRecursiveCube", 8, 4, 0)
    cmds.select(moving_source, replace=True)
    moving_asset = bfx_interactive.prepare_selected(
        pattern="grid",
        cells_x=2,
        cells_y=1,
        cells_z=1,
        proxy_x=2,
        proxy_y=1,
        proxy_z=1,
    )
    moving_first = bfx_interactive.fracture_asset_at_point(
        moving_asset,
        (8.0, 4.0, 0.0),
        radius=-1.0,
        rigid_bodies=False,
        hide_source=True,
        display_materials=False,
        show_impact_marker=False,
        auto_prepare_pieces=True,
        select_result=False,
    )
    moving_piece = str(moving_first[1])
    moving_piece_asset = bfx_interactive.asset_for_source_object(moving_piece)
    if not moving_piece_asset:
        raise RuntimeError("Expected a recursively prepared asset for the moving fragment.")
    if cmds.getAttr(moving_piece_asset + ".bfxCoordinateSpace") != "object":
        raise RuntimeError("Expected recursively prepared fragment caches to use object coordinates.")
    moving_info = {
        line.split("=", 1)[0]: line.split("=", 1)[1]
        for line in bfx_interactive.asset_info_lines(moving_piece_asset)
        if "=" in line
    }
    if moving_info.get("coordinateSpace") != "object":
        raise RuntimeError("Expected bfxAssetInfo to report object-space fragment caches.")

    cmds.move(0.0, -3.0, 0.0, moving_piece, relative=True, worldSpace=True)
    cmds.rotate(17.0, 31.0, -9.0, moving_piece, relative=True, objectSpace=True)
    moved_bounds = cmds.exactWorldBoundingBox(moving_piece)
    moved_center = (
        (moved_bounds[0] + moved_bounds[3]) * 0.5,
        (moved_bounds[1] + moved_bounds[4]) * 0.5,
        (moved_bounds[2] + moved_bounds[5]) * 0.5,
    )
    moving_preview = bfx_interactive.preview_asset_proxies(
        moving_piece_asset,
        limit=1,
        select_preview=False,
    )
    moving_preview_bounds = cmds.exactWorldBoundingBox(moving_preview[0])
    if any(abs(moving_preview_bounds[i] - moved_bounds[i]) > 1.0e-4 for i in range(6)):
        raise RuntimeError("Expected object-space proxy previews at the fragment's current transform.")
    cmds.delete(moving_preview[0])
    moving_second = bfx_interactive.fracture_asset_at_point(
        moving_piece_asset,
        moved_center,
        radius=-1.0,
        rigid_bodies=False,
        hide_source=False,
        setup_playback=False,
        display_materials=False,
        source_patch_visuals=True,
        show_impact_marker=False,
        auto_prepare_pieces=False,
        select_result=False,
    )
    moved_output_bounds = cmds.exactWorldBoundingBox(moving_second[1:])
    moved_output_center = (
        (moved_output_bounds[0] + moved_output_bounds[3]) * 0.5,
        (moved_output_bounds[1] + moved_output_bounds[4]) * 0.5,
        (moved_output_bounds[2] + moved_output_bounds[5]) * 0.5,
    )
    if any(abs(moved_output_center[i] - moved_center[i]) > 1.0e-5 for i in range(3)):
        raise RuntimeError(
            "Expected recursive fracture output at the fragment's current pose: source=%s output=%s"
            % (moved_center, moved_output_center)
        )
    if any(abs(moved_output_bounds[i] - moved_bounds[i]) > 1.0e-4 for i in range(6)):
        raise RuntimeError(
            "Expected recursive fracture output to preserve the fragment's rotated world bounds: source=%s output=%s"
            % (moved_bounds, moved_output_bounds)
        )
    if cmds.getAttr(str(moving_second[0]) + ".bfxCoordinateSpace") != "object":
        raise RuntimeError("Expected recursive fracture metadata to report object coordinates.")
    recorded_moving_impact = (
        cmds.getAttr(str(moving_second[0]) + ".bfxImpactX"),
        cmds.getAttr(str(moving_second[0]) + ".bfxImpactY"),
        cmds.getAttr(str(moving_second[0]) + ".bfxImpactZ"),
    )
    if any(abs(recorded_moving_impact[i] - moved_center[i]) > 1.0e-5 for i in range(3)):
        raise RuntimeError("Expected recursive fracture metadata to retain the world-space click position.")

    # Replacing a dynamic source must preserve its motion on the generated
    # rigid bodies instead of visibly stopping at fracture time.
    cmds.currentTime(3.0, edit=True)
    momentum_source = make_cube("bfxMomentumSource", 12, 4, 0)
    momentum_source_rb = str(bfx_interactive._as_list(cmds.rigidBody(momentum_source, active=True))[0])
    inherited_linear_velocity = (1.25, 2.5, -0.75)
    inherited_angular_velocity = (0.2, -0.4, 0.6)
    for axis, value in zip("XYZ", inherited_linear_velocity):
        cmds.setAttr(momentum_source_rb + ".initialVelocity" + axis, value)
    for axis, value in zip("XYZ", inherited_angular_velocity):
        cmds.setAttr(momentum_source_rb + ".initialSpin" + axis, value)
    cmds.select(momentum_source, replace=True)
    momentum_asset = bfx_interactive.prepare_selected(
        pattern="grid",
        cells_x=2,
        proxy_x=2,
    )
    momentum_result = bfx_interactive.fracture_asset_at_point(
        momentum_asset,
        (12.0, 4.0, 0.0),
        radius=-1.0,
        rigid_bodies=True,
        hide_source=True,
        retire_source_dynamics=True,
        create_ground=False,
        gravity=False,
        setup_playback=False,
        impulse_strength=0.0,
        display_materials=False,
        show_impact_marker=False,
        auto_prepare_pieces=False,
        select_result=False,
    )
    if bfx_interactive.rigid_bodies_for_nodes([momentum_source]):
        raise RuntimeError("Expected momentum source rigid body connection to be retired during replacement.")
    momentum_rigid_bodies = bfx_interactive.rigid_bodies_for_nodes(momentum_result[1:])
    if len(momentum_rigid_bodies) != len(momentum_result) - 1:
        raise RuntimeError("Expected one generated rigid body per momentum-preserving piece.")
    for rigid_body in momentum_rigid_bodies:
        inherited_linear = tuple(
            cmds.getAttr(rigid_body + ".initialVelocity" + axis) for axis in "XYZ"
        )
        inherited_angular = tuple(
            cmds.getAttr(rigid_body + ".initialSpin" + axis) for axis in "XYZ"
        )
        if any(abs(inherited_linear[i] - inherited_linear_velocity[i]) > 1.0e-6 for i in range(3)):
            raise RuntimeError("Expected generated pieces to inherit source linear velocity.")
        if any(abs(inherited_angular[i] - inherited_angular_velocity[i]) > 1.0e-6 for i in range(3)):
            raise RuntimeError("Expected generated pieces to inherit source angular velocity.")

    # A fracture of an already-simulating fragment should remain on the
    # current frame even when reset-to-start is the general session default.
    cmds.currentTime(1.0, edit=True)
    live_source = make_cube("bfxLiveRecursiveSource", 16, 7, 0)
    cmds.select(live_source, replace=True)
    live_asset = bfx_interactive.prepare_selected(pattern="grid", cells_x=2, proxy_x=2)
    live_set = bfx_interactive.create_fracture_set("bfxLiveRecursiveSet#")
    live_first = bfx_interactive.fracture_asset_at_point(
        live_asset,
        (16.0, 7.0, 0.0),
        fracture_set=live_set,
        radius=-1.0,
        rigid_bodies=True,
        hide_source=True,
        create_ground=True,
        gravity=True,
        playback_start=1.0,
        playback_end=30.0,
        reset_to_start=True,
        impulse_strength=0.0,
        display_materials=False,
        show_impact_marker=False,
        auto_prepare_pieces=False,
        select_result=False,
    )
    live_piece = str(live_first[1])
    if bfx_interactive.asset_for_source_object(live_piece):
        raise RuntimeError("Expected lazy click mode to avoid eagerly preparing every live fragment.")
    live_piece_asset = bfx_interactive.ensure_asset_for_fracture_target(
        live_piece,
        bfx_interactive.ClickFractureOptions(
            fracture_set=live_set,
            prepare_pattern="grid",
            prepare_cells_x=2,
            prepare_proxy_x=1,
        ),
    )
    if not live_piece_asset:
        raise RuntimeError("Expected lazy preparation to create an asset for the clicked live fragment.")
    if live_piece_asset not in bfx_interactive.assets_for_fracture_set(live_set):
        raise RuntimeError("Expected lazy preparation to track the clicked fragment asset in its fracture set.")
    bfx_interactive.advance_fracture_session_playback(live_set, frame=10.0)
    live_frame_before = float(cmds.currentTime(query=True))
    live_motion_before = bfx_interactive.rigid_body_motion_for_nodes([live_piece])
    if live_motion_before["linear_velocity"][1] >= -1.0e-4:
        raise RuntimeError("Expected the live fragment to have downward velocity before recursive fracture.")
    live_bounds = cmds.exactWorldBoundingBox(live_piece)
    live_hit = (
        (live_bounds[0] + live_bounds[3]) * 0.5,
        (live_bounds[1] + live_bounds[4]) * 0.5,
        (live_bounds[2] + live_bounds[5]) * 0.5,
    )
    live_second = bfx_interactive.fracture_asset_at_point(
        live_piece_asset,
        live_hit,
        fracture_set=live_set,
        radius=-1.0,
        rigid_bodies=True,
        hide_source=True,
        create_ground=True,
        gravity=True,
        playback_start=1.0,
        playback_end=30.0,
        reset_to_start=True,
        impulse_strength=0.0,
        display_materials=False,
        show_impact_marker=False,
        auto_prepare_pieces=False,
        select_result=False,
    )
    live_frame_after = float(cmds.currentTime(query=True))
    if abs(live_frame_after - live_frame_before) > 1.0e-6:
        raise RuntimeError("Expected dynamic recursive fracture to preserve the current playback frame.")
    live_output_bounds = cmds.exactWorldBoundingBox(live_second[1:])
    live_output_center = (
        (live_output_bounds[0] + live_output_bounds[3]) * 0.5,
        (live_output_bounds[1] + live_output_bounds[4]) * 0.5,
        (live_output_bounds[2] + live_output_bounds[5]) * 0.5,
    )
    if any(abs(live_output_center[i] - live_hit[i]) > 1.0e-4 for i in range(3)):
        raise RuntimeError("Expected live recursive output at the moving fragment's current pose.")
    for rigid_body in bfx_interactive.rigid_bodies_for_nodes(live_second[1:]):
        inherited_live_velocity = tuple(
            cmds.getAttr(rigid_body + ".initialVelocity" + axis) for axis in "XYZ"
        )
        if any(
            abs(inherited_live_velocity[i] - live_motion_before["linear_velocity"][i]) > 1.0e-5
            for i in range(3)
        ):
            raise RuntimeError("Expected live recursive pieces to inherit current source velocity.")

    # The clicked surface normal rotates the prepared pattern before clipping.
    aligned_source = make_cube("bfxSurfaceAlignedSource", 20, 2, 0)
    cmds.select(aligned_source, replace=True)
    aligned_asset = bfx_interactive.prepare_selected(
        pattern="grid",
        cells_x=2,
        cells_y=1,
        cells_z=1,
        proxy_x=1,
        proxy_y=1,
        proxy_z=1,
    )
    aligned_result = bfx_interactive.fracture_asset_at_point(
        aligned_asset,
        (20.0, 2.0, 0.0),
        impact_normal=(1.0, 0.0, 0.0),
        radius=-1.0,
        rigid_bodies=False,
        hide_source=False,
        setup_playback=False,
        display_materials=False,
        source_patch_visuals=True,
        show_impact_marker=False,
        auto_prepare_pieces=False,
        select_result=False,
    )
    if len(aligned_result) != 3:
        raise RuntimeError("Expected surface-aligned grid fracture to create two pieces.")
    aligned_group = str(aligned_result[0])
    aligned_world_normal = tuple(
        cmds.getAttr(aligned_group + ".bfxImpactNormal" + axis) for axis in "XYZ"
    )
    aligned_local_normal = tuple(
        cmds.getAttr(aligned_group + ".bfxImpactNormalLocal" + axis) for axis in "XYZ"
    )
    if aligned_world_normal != (1.0, 0.0, 0.0) or aligned_local_normal != (1.0, 0.0, 0.0):
        raise RuntimeError("Expected fracture metadata to retain world/local impact normals.")
    for aligned_piece in aligned_result[1:]:
        aligned_bounds = cmds.exactWorldBoundingBox(aligned_piece)
        extent_x = aligned_bounds[3] - aligned_bounds[0]
        extent_z = aligned_bounds[5] - aligned_bounds[2]
        if abs(extent_x - 2.0) > 1.0e-5 or abs(extent_z - 1.0) > 1.0e-5:
            raise RuntimeError("Expected surface normal to rotate the X split onto the world Z axis.")
        if cmds.getAttr(aligned_piece + ".bfxInteriorVisualMode") != "combinedSourceCaps":
            raise RuntimeError(
                "Expected simple closed fracture to use source-derived cap visuals; mode=%s faces=%s open=%s omitted=%s."
                % (
                    cmds.getAttr(aligned_piece + ".bfxInteriorVisualMode"),
                    cmds.getAttr(aligned_piece + ".bfxSourceCapFaceCount"),
                    cmds.getAttr(aligned_piece + ".bfxSourceCapOpenChainCount"),
                    cmds.getAttr(aligned_piece + ".bfxSourceCapOmittedSiblingFaceCount"),
                )
            )
        if cmds.getAttr(aligned_piece + ".bfxSourceCapFaceCount") != 1:
            raise RuntimeError("Expected one source-derived cap on each aligned half.")
        if cmds.getAttr(aligned_piece + ".bfxSourceCapOpenChainCount") != 0:
            raise RuntimeError("Expected closed source-derived cap contours.")
        if cmds.getAttr(aligned_piece + ".bfxSourceCapAmbiguousLoopSetCount") != 0:
            raise RuntimeError("Expected unambiguous source-derived cap contours.")
        if cmds.getAttr(aligned_piece + ".bfxSourceCapHoledLoopSetCount") != 0:
            raise RuntimeError("Expected simple source-derived caps without nested hole loops.")
        if cmds.getAttr(aligned_piece + ".bfxSourceCapNonManifoldVertexCount") != 0:
            raise RuntimeError("Expected manifold source-derived cap contours.")
        aligned_caps = bfx_interactive.interior_visual_meshes_for_piece(aligned_piece)
        if len(aligned_caps) != 1 or cmds.getAttr(aligned_caps[0] + ".bfxSourceDerivedCaps") != 1:
            raise RuntimeError("Expected linked Maya interior visual to use source-derived caps.")
        aligned_patches = bfx_interactive.source_patch_debug_meshes_for_piece(aligned_piece)
        if aligned_caps != aligned_patches or cmds.getAttr(aligned_caps[0] + ".bfxCombinedVisualMesh") != 1:
            raise RuntimeError("Expected exterior surface and source cap to share one combined visual mesh.")
        if cmds.getAttr(aligned_caps[0] + ".bfxVisualBoundaryEdgeCount") != 0:
            raise RuntimeError("Expected welded combined shard visual to have no boundary edges.")
        if cmds.getAttr(aligned_caps[0] + ".bfxVisualWatertight") != 1:
            raise RuntimeError("Expected welded combined shard visual to report watertight topology.")
        if cmds.getAttr(aligned_caps[0] + ".bfxVisualWeldedVertexCount") >= cmds.getAttr(
            aligned_caps[0] + ".bfxVisualInputVertexCount"
        ):
            raise RuntimeError("Expected combined shard visual to weld coincident source/cap vertices.")
        if cmds.getAttr(aligned_caps[0] + ".bfxInteriorVisualFaceCount") != 1:
            raise RuntimeError("Expected source-derived cap visual to contain one face.")

    print("BFX_SMOKE_ASSET=%s" % asset)
    print("BFX_SMOKE_SOURCE_VERTICES=%d" % cmds.getAttr(asset + ".bfxSourceVertexCount"))
    print("BFX_SMOKE_SOURCE_TRIANGLES=%d" % cmds.getAttr(asset + ".bfxSourceTriangleCount"))
    print("BFX_SMOKE_SOURCE_DIAGONAL=%.6f" % cmds.getAttr(asset + ".bfxSourceBoundsDiagonal"))
    print("BFX_SMOKE_SOURCE_SNAPSHOT_BYTES=%d" % cmds.getAttr(asset + ".bfxSourceMeshSnapshotBytes"))
    print("BFX_SMOKE_GROUP=%s" % result[0])
    print("BFX_SMOKE_PIECES=%d" % (len(result) - 1))
    print("BFX_SMOKE_SOURCE_ASSET=%s" % source_asset_metadata)
    print("BFX_SMOKE_SOURCE_OBJECT=%s" % source_object_metadata)
    print("BFX_SMOKE_PIECE_SOURCE_FACES=%d" % cmds.getAttr(result[1] + ".bfxSourceFaceCount"))
    print("BFX_SMOKE_PIECE_SOURCE_MATERIALS=%d" % cmds.getAttr(result[1] + ".bfxSourceMaterialCount"))
    print("BFX_SMOKE_GROUP_LINKED_PIECES=%d" % len(linked_pieces))
    print("BFX_SMOKE_GROUP_SOURCE_LINKS_OK")
    print("BFX_SMOKE_RECOVERED_GROUP_ASSETS=%d" % len(recovered_assets))
    print("BFX_SMOKE_RECOVERED_GROUP_PIECES=%d" % len(recovered_pieces))
    print("BFX_SMOKE_RECOVERED_CLEANUP_DELETED=%d" % len(recovered_cleanup_deleted))
    print("BFX_SMOKE_GROUP_RADIUS=%.3f" % cmds.getAttr(result[0] + ".bfxImpactRadius"))
    print("BFX_SMOKE_RIGIDBODIES=%d" % len(rigid_bodies))
    print("BFX_SMOKE_INTERIOR_FACES=%d" % first_piece_interior_faces)
    print("BFX_SMOKE_HARD_EDGES=%d" % first_piece_edge_count)
    print("BFX_SMOKE_EXTERIOR_MATERIAL=%s" % source_exterior_group)
    print("BFX_SMOKE_REPEAT_PIECES=%d" % (len(repeat_result) - 1))
    print("BFX_SMOKE_PREPARED_ASSETS=%d" % len(prepared_assets))
    print("BFX_SMOKE_SET=%s" % fracture_set)
    print("BFX_SMOKE_SET_ASSETS=%d" % len(set_assets))
    print("BFX_SMOKE_SET_PIECES=%d" % len(set_pieces))
    print("BFX_SMOKE_SET_ACTIVE_PIECES=%d" % len(session_summary["active_pieces"]))
    print("BFX_SMOKE_SET_RETIRED_PIECES=%d" % len(session_summary["retired_pieces"]))
    print("BFX_SMOKE_SET_LAST_FRACTURE=%s" % session_summary["last_fracture"])
    print("BFX_SMOKE_SET_FRACTURES=%d" % len(set_fractures))
    print("BFX_SMOKE_SET_IMPACTS=%d" % len(set_impacts))
    print("BFX_SMOKE_SET_PHYSICS_HELPERS=%d" % len(set_physics_helpers))
    print("BFX_SMOKE_SET_PREVIEWS=%d" % len(set_previews))
    print("BFX_SMOKE_SOURCE_PATCH_VISUAL_PIECES=%d" % len(session_summary["source_patch_visual_pieces"]))
    print("BFX_SMOKE_SOURCE_PATCH_VISUAL_WARNINGS=%d" % len(session_summary["source_patch_visual_warnings"]))
    print("BFX_SMOKE_FEEDBACK=%s" % feedback)
    print("BFX_SMOKE_SESSION_VALID=%s" % session_summary["valid"])
    print("BFX_SMOKE_CLEANUP_DELETED=%d" % len(deleted))
    print("BFX_SMOKE_DROP_DELTA_Y=%.6f" % (drop_end_y - drop_start_y))
    print("BFX_SMOKE_RUNTIME_HELPERS=%d" % len([node for node in (runtime_settings["ground"], runtime_settings["gravity"]) if node]))
    print("BFX_SMOKE_RUNTIME_RIGIDBODIES=%d" % len(runtime_settings["rigid_bodies"]))
    print("BFX_SMOKE_RUNTIME_PLAYBACK=%.3f..%.3f" % (
        runtime_summary["playback"]["min_time"],
        runtime_summary["playback"]["max_time"],
    ))
    print("BFX_SMOKE_PLAYBACK_RESET_FRAME=%.3f" % reset_playback["frame"])
    print("BFX_SMOKE_PLAYBACK_ADVANCE_FRAME=%.3f" % advanced_playback["frame"])
    print("BFX_SMOKE_PLAYBACK_MOVED_PIECES=%d" % len(moved_pieces))
    print("BFX_SMOKE_LOCAL_RADIUS_PIECES=%d" % (len(local_result) - 1))
    print("BFX_SMOKE_LOCAL_RADIUS_MAX_CONVEX=%d" % max(local_convex_counts))
    print("BFX_SMOKE_LOCAL_RADIUS_GROUPS=%d" % len(local_summary["fracture_groups"]))
    print("BFX_SMOKE_LOCAL_RADIUS_MARKERS=%d" % len(local_summary["impact_markers"]))
    print("BFX_SMOKE_LOCAL_RADIUS_FEEDBACK=%s" % local_feedback)
    print("BFX_SMOKE_RECOVERED_IMPACT_MARKERS=%d" % len(local_recovered_impacts))
    print("BFX_SMOKE_HIDDEN_INTERNAL_FACES=%d" % max(local_hidden_internal_faces))
    print("BFX_SMOKE_OCCUPANCY_PROXIES=%d" % occupancy_proxy_count)
    print("BFX_SMOKE_PROXY_PREVIEW=%d" % (len(proxy_preview) - 1))
    print("BFX_SMOKE_SLICE_ASSET=%s" % slice_asset)
    print("BFX_SMOKE_SLICE_PIECES=%d" % (len(slice_result) - 1))
    print("BFX_SMOKE_UNDO_OK")
    print("BFX_SMOKE_PREPARE_UNDO_OK")
    print("BFX_SMOKE_SOURCE_SELECTION_OK")
    print("BFX_SMOKE_SOURCE_INSPECTION_OK")
    print("BFX_SMOKE_PREVIEW_UNDO_OK")
    print("BFX_SMOKE_MATERIALS_OK")
    print("BFX_SMOKE_MOVING_RECURSIVE_SOURCE_Y=%.6f" % moved_center[1])
    print("BFX_SMOKE_MOVING_RECURSIVE_OUTPUT_Y=%.6f" % moved_output_center[1])
    print("BFX_SMOKE_INHERITED_LINEAR_VELOCITY=%s" % (inherited_linear_velocity,))
    print("BFX_SMOKE_INHERITED_ANGULAR_VELOCITY=%s" % (inherited_angular_velocity,))
    print("BFX_SMOKE_LIVE_RECURSIVE_FRAME=%.6f" % live_frame_after)
    print("BFX_SMOKE_LIVE_RECURSIVE_VELOCITY=%s" % (live_motion_before["linear_velocity"],))
    print("BFX_SMOKE_SURFACE_ALIGNED_NORMAL=%s" % (aligned_world_normal,))
    print("BFX_SMOKE_OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
