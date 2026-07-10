"""Optional CoACD convex-decomposition preparation for BFX Maya assets."""

from __future__ import annotations

import importlib
import importlib.metadata
import os
import subprocess
import sys
from typing import Any, Callable, Dict, List, Optional, Sequence, Tuple

import maya.api.OpenMaya as om
import maya.cmds as cmds


COACD_VERSION = "1.0.11"
VENDOR_ENVIRONMENT = "BFX_COACD_PYTHON_PATH"


def vendor_directory() -> str:
    """Return the user-local directory used by the optional dependency installer."""

    overridden = os.environ.get(VENDOR_ENVIRONMENT, "").strip()
    if overridden:
        return os.path.abspath(os.path.expanduser(overridden))
    return os.path.join(str(cmds.internalVar(userAppDir=True)), "BFX", "vendor")


def _add_vendor_path() -> str:
    path = vendor_directory()
    if path not in sys.path:
        sys.path.insert(0, path)
    return path


def dependency_status() -> Dict[str, Any]:
    """Report whether NumPy and CoACD can be imported by this Maya process."""

    _add_vendor_path()
    result: Dict[str, Any] = {
        "available": False,
        "coacd_version": "",
        "numpy_version": "",
        "vendor_directory": vendor_directory(),
        "error": "",
    }
    try:
        numpy = importlib.import_module("numpy")
        coacd = importlib.import_module("coacd")
        result["numpy_version"] = str(getattr(numpy, "__version__", "unknown"))
        try:
            result["coacd_version"] = importlib.metadata.version("coacd")
        except importlib.metadata.PackageNotFoundError:
            result["coacd_version"] = str(getattr(coacd, "__version__", "unknown"))
        result["available"] = True
    except (ImportError, OSError) as exc:
        result["error"] = str(exc)
    return result


def install_dependencies() -> Dict[str, Any]:
    """Install pinned CoACD and a compatible NumPy into the BFX user folder."""

    target = vendor_directory()
    os.makedirs(target, exist_ok=True)
    command = [
        sys.executable,
        "-m",
        "pip",
        "install",
        "--upgrade",
        "--target",
        target,
        "numpy>=1.24,<3",
        "coacd==%s" % COACD_VERSION,
    ]
    subprocess.check_call(command)
    importlib.invalidate_caches()
    _add_vendor_path()
    status = dependency_status()
    if not status["available"]:
        raise RuntimeError(
            "CoACD installed but could not be imported. Restart Maya and check %s. %s"
            % (target, status["error"])
        )
    return status


def _selected_mesh_path() -> om.MDagPath:
    selection = om.MGlobal.getActiveSelectionList()
    if selection.length() != 1:
        raise RuntimeError("Select exactly one polygon mesh before CoACD preparation.")
    path = selection.getDagPath(0)
    if path.node().hasFn(om.MFn.kTransform):
        shape_count = path.numberOfShapesDirectlyBelow()
        for shape_index in range(shape_count):
            candidate = om.MDagPath(path)
            candidate.extendToShape(shape_index)
            if candidate.node().hasFn(om.MFn.kMesh) and not om.MFnDagNode(candidate).isIntermediateObject:
                return candidate
        raise RuntimeError("The selected transform has no visible polygon mesh shape.")
    if not path.node().hasFn(om.MFn.kMesh):
        raise RuntimeError("The selection is not a polygon mesh.")
    return path


def selected_triangle_mesh() -> Tuple[List[Tuple[float, float, float]], List[Tuple[int, int, int]]]:
    """Read the selected Maya mesh in object space as indexed triangles."""

    mesh = om.MFnMesh(_selected_mesh_path())
    points = mesh.getPoints(om.MSpace.kObject)
    _, triangle_vertices = mesh.getTriangles()
    vertices = [(float(point.x), float(point.y), float(point.z)) for point in points]
    triangles = [
        (
            int(triangle_vertices[index]),
            int(triangle_vertices[index + 1]),
            int(triangle_vertices[index + 2]),
        )
        for index in range(0, len(triangle_vertices), 3)
    ]
    if len(vertices) < 4 or not triangles:
        raise RuntimeError("CoACD requires a non-empty triangle mesh with at least four vertices.")
    return vertices, triangles


def decompose_selected(
    threshold: float = 0.05,
    max_convex_hulls: int = 32,
    preprocess_mode: str = "auto",
    preprocess_resolution: int = 50,
    resolution: int = 2000,
    mcts_iterations: int = 100,
    seed: int = 1,
    progress: Optional[Callable[[str], None]] = None,
) -> List[Tuple[Sequence[Sequence[float]], Sequence[Sequence[int]]]]:
    """Run CoACD for the selected mesh and return convex triangle hulls."""

    status = dependency_status()
    if not status["available"]:
        raise RuntimeError(
            "CoACD is not installed for BFX. Use 'Install CoACD' in the Prepare tab. %s"
            % status["error"]
        )
    if preprocess_mode not in {"auto", "on", "off"}:
        raise ValueError("preprocess_mode must be 'auto', 'on', or 'off'.")
    if not 0.01 <= float(threshold) <= 1.0:
        raise ValueError("CoACD threshold must be between 0.01 and 1.0.")

    if progress:
        progress("Reading selected mesh...")
    vertices, triangles = selected_triangle_mesh()
    numpy = importlib.import_module("numpy")
    coacd = importlib.import_module("coacd")
    input_mesh = coacd.Mesh(
        numpy.asarray(vertices, dtype=numpy.float64),
        numpy.asarray(triangles, dtype=numpy.int32),
    )
    if progress:
        progress("Running CoACD convex decomposition...")
    try:
        coacd.set_log_level("warn")
    except (AttributeError, RuntimeError):
        pass
    hulls = coacd.run_coacd(
        input_mesh,
        threshold=float(threshold),
        max_convex_hull=int(max_convex_hulls) if int(max_convex_hulls) > 0 else -1,
        preprocess_mode=preprocess_mode,
        preprocess_resolution=int(preprocess_resolution),
        resolution=int(resolution),
        mcts_iterations=int(mcts_iterations),
        seed=int(seed),
    )
    valid = [hull for hull in hulls if len(hull[0]) >= 4 and len(hull[1]) >= 4]
    if not valid:
        raise RuntimeError("CoACD returned no usable convex hulls for the selected mesh.")
    if progress:
        progress("CoACD produced %d convex hull%s." % (len(valid), "" if len(valid) == 1 else "s"))
    return valid


def serialize_hulls(hulls: Sequence[Tuple[Sequence[Sequence[float]], Sequence[Sequence[int]]]]) -> str:
    """Serialize CoACD hulls as a minimal BFX cache accepted by bfxPrepare."""

    lines = ["BFXCACHE 1", "PROXIES %d" % len(hulls)]
    for proxy_id, (vertices, triangles) in enumerate(hulls, 1):
        lines.append("PROXY %d 0 0 0 0 0" % proxy_id)
        lines.append("POLY %d %d" % (len(vertices), len(triangles)))
        lines.extend(
            "V %.17g %.17g %.17g" % (float(vertex[0]), float(vertex[1]), float(vertex[2]))
            for vertex in vertices
        )
        lines.extend(
            "F 3 %d %d %d" % (int(face[0]), int(face[1]), int(face[2]))
            for face in triangles
        )
    lines.extend(("COMPOUNDS 0", "PATTERNS 0"))
    return "\n".join(lines) + "\n"


def prepare_selected(
    pattern: str = "grid",
    cells_x: int = 2,
    cells_y: int = 1,
    cells_z: int = 1,
    sites: int = 8,
    sectors: int = 8,
    slice_angle: float = 35.0,
    seed: int = 1,
    threshold: float = 0.05,
    max_convex_hulls: int = 32,
    preprocess_mode: str = "auto",
    preprocess_resolution: int = 50,
    progress: Optional[Callable[[str], None]] = None,
) -> str:
    """Decompose and prepare the selected Maya mesh as a cached BFX asset."""

    hulls = decompose_selected(
        threshold=threshold,
        max_convex_hulls=max_convex_hulls,
        preprocess_mode=preprocess_mode,
        preprocess_resolution=preprocess_resolution,
        seed=seed,
        progress=progress,
    )
    if progress:
        progress("Building BFX convex proxy cache...")
    result = cmds.bfxPrepare(
        pattern=pattern,
        cellsX=int(cells_x),
        cellsY=int(cells_y),
        cellsZ=int(cells_z),
        proxyX=1,
        proxyY=1,
        proxyZ=1,
        sites=int(sites),
        sectors=int(sectors),
        sliceAngle=float(slice_angle),
        seed=int(seed),
        meshOccupancy=False,
        proxyCacheData=serialize_hulls(hulls),
        proxyBackend="coacd-%s" % COACD_VERSION,
    )
    if isinstance(result, (list, tuple)):
        return str(result[0])
    return str(result)


__all__ = [
    "COACD_VERSION",
    "VENDOR_ENVIRONMENT",
    "dependency_status",
    "decompose_selected",
    "install_dependencies",
    "prepare_selected",
    "selected_triangle_mesh",
    "serialize_hulls",
    "vendor_directory",
]
