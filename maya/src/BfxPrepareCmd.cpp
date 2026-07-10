#include "bfx/maya/BfxPrepareCmd.h"

#include "bfx/AssetBuilder.h"
#include "bfx/AssetCache.h"
#include "bfx/maya/BfxAssetNode.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

#include <maya/MArgDatabase.h>
#include <maya/MBoundingBox.h>
#include <maya/MDGModifier.h>
#include <maya/MDagPath.h>
#include <maya/MFn.h>
#include <maya/MFnDagNode.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnMesh.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnNumericData.h>
#include <maya/MFnStringData.h>
#include <maya/MFnTypedAttribute.h>
#include <maya/MFloatPoint.h>
#include <maya/MFloatVector.h>
#include <maya/MFloatVectorArray.h>
#include <maya/MGlobal.h>
#include <maya/MIntArray.h>
#include <maya/MMatrix.h>
#include <maya/MObjectArray.h>
#include <maya/MPlug.h>
#include <maya/MPoint.h>
#include <maya/MPointArray.h>
#include <maya/MSelectionList.h>
#include <maya/MString.h>

namespace bfx::maya {
namespace {

constexpr const char* kCellsXFlag = "-cx";
constexpr const char* kCellsXLongFlag = "-cellsX";
constexpr const char* kCellsYFlag = "-cy";
constexpr const char* kCellsYLongFlag = "-cellsY";
constexpr const char* kCellsZFlag = "-cz";
constexpr const char* kCellsZLongFlag = "-cellsZ";
constexpr const char* kProxyXFlag = "-px";
constexpr const char* kProxyXLongFlag = "-proxyX";
constexpr const char* kProxyYFlag = "-py";
constexpr const char* kProxyYLongFlag = "-proxyY";
constexpr const char* kProxyZFlag = "-pz";
constexpr const char* kProxyZLongFlag = "-proxyZ";
constexpr const char* kSingleGroupFlag = "-sg";
constexpr const char* kSingleGroupLongFlag = "-singleGroup";
constexpr const char* kPatternFlag = "-pt";
constexpr const char* kPatternLongFlag = "-pattern";
constexpr const char* kSitesFlag = "-s";
constexpr const char* kSitesLongFlag = "-sites";
constexpr const char* kSectorsFlag = "-sec";
constexpr const char* kSectorsLongFlag = "-sectors";
constexpr const char* kSeedFlag = "-sd";
constexpr const char* kSeedLongFlag = "-seed";
constexpr const char* kSliceAngleFlag = "-sa";
constexpr const char* kSliceAngleLongFlag = "-sliceAngle";
constexpr const char* kMeshOccupancyFlag = "-mo";
constexpr const char* kMeshOccupancyLongFlag = "-meshOccupancy";
constexpr const char* kProxyCacheDataFlag = "-pcd";
constexpr const char* kProxyCacheDataLongFlag = "-proxyCacheData";
constexpr const char* kProxyBackendFlag = "-pb";
constexpr const char* kProxyBackendLongFlag = "-proxyBackend";
constexpr double kPi = 3.141592653589793238462643383279502884;

std::uint32_t readCellFlag(const MArgDatabase& args, const char* flag, std::uint32_t fallback)
{
    if (!args.isFlagSet(flag)) {
        return fallback;
    }

    int value = static_cast<int>(fallback);
    args.getFlagArgument(flag, 0, value);
    return static_cast<std::uint32_t>(std::max(value, 1));
}

std::uint32_t readUnsignedFlag(const MArgDatabase& args, const char* flag, std::uint32_t fallback, int minimum)
{
    if (!args.isFlagSet(flag)) {
        return fallback;
    }

    int value = static_cast<int>(fallback);
    args.getFlagArgument(flag, 0, value);
    return static_cast<std::uint32_t>(std::max(value, minimum));
}

bool readBoolFlag(const MArgDatabase& args, const char* flag, bool fallback)
{
    if (!args.isFlagSet(flag)) {
        return fallback;
    }

    bool value = fallback;
    args.getFlagArgument(flag, 0, value);
    return value;
}

double readDoubleFlag(const MArgDatabase& args, const char* flag, double fallback)
{
    if (!args.isFlagSet(flag)) {
        return fallback;
    }

    double value = fallback;
    args.getFlagArgument(flag, 0, value);
    return value;
}

std::string toLowerAscii(const MString& value)
{
    std::string lowered = value.asChar();
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return lowered;
}

bfx::Bounds toBounds(const MBoundingBox& box)
{
    const MPoint min = box.min();
    const MPoint max = box.max();
    return {
        {min.x, min.y, min.z},
        {max.x, max.y, max.z},
    };
}

struct SourceMeshStats {
    int vertices = 0;
    int edges = 0;
    int faces = 0;
    int triangles = 0;
    int shadingGroups = 0;
    bool captured = false;
};

MStatus addIntAttribute(
    MObject node,
    const char* longName,
    const char* shortName,
    int value)
{
    MStatus status;
    MFnNumericAttribute attrFn;
    const MObject attr = attrFn.create(longName, shortName, MFnNumericData::kInt, value, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    attrFn.setStorable(true);
    attrFn.setKeyable(false);
    attrFn.setReadable(true);
    attrFn.setWritable(true);

    MFnDependencyNode depNode(node, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = depNode.addAttribute(attr);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    return depNode.findPlug(longName, true, &status).setInt(value);
}

MStatus addDoubleAttribute(
    MObject node,
    const char* longName,
    const char* shortName,
    double value)
{
    MStatus status;
    MFnNumericAttribute attrFn;
    const MObject attr = attrFn.create(longName, shortName, MFnNumericData::kDouble, value, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    attrFn.setStorable(true);
    attrFn.setKeyable(false);
    attrFn.setReadable(true);
    attrFn.setWritable(true);

    MFnDependencyNode depNode(node, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = depNode.addAttribute(attr);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    return depNode.findPlug(longName, true, &status).setDouble(value);
}

MStatus addStringAttribute(
    MObject node,
    const char* longName,
    const char* shortName,
    const MString& value)
{
    MStatus status;
    MFnStringData stringData;
    const MObject defaultValue = stringData.create(value, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnTypedAttribute attrFn;
    const MObject attr = attrFn.create(longName, shortName, MFnData::kString, defaultValue, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    attrFn.setStorable(true);
    attrFn.setKeyable(false);
    attrFn.setReadable(true);
    attrFn.setWritable(true);

    MFnDependencyNode depNode(node, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = depNode.addAttribute(attr);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    return depNode.findPlug(longName, true, &status).setString(value);
}

MStatus meshDagPath(const MDagPath& selectedPath, MDagPath& meshPath)
{
    meshPath = selectedPath;
    if (meshPath.node().hasFn(MFn::kTransform)) {
        MStatus status;
        MFnDagNode transformNode(meshPath, &status);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        for (unsigned int i = 0; i < transformNode.childCount(&status); ++i) {
            CHECK_MSTATUS_AND_RETURN_IT(status);
            const MObject child = transformNode.child(i, &status);
            CHECK_MSTATUS_AND_RETURN_IT(status);
            if (!child.hasFn(MFn::kMesh)) {
                continue;
            }
            MFnDagNode childNode(child, &status);
            CHECK_MSTATUS_AND_RETURN_IT(status);
            if (childNode.isIntermediateObject()) {
                continue;
            }
            meshPath = selectedPath;
            status = meshPath.push(child);
            CHECK_MSTATUS_AND_RETURN_IT(status);
            return MS::kSuccess;
        }
        return MS::kNotFound;
    }
    return meshPath.node().hasFn(MFn::kMesh) ? MS::kSuccess : MS::kInvalidParameter;
}

MDagPath sourceTransformDagPath(const MDagPath& meshPath)
{
    MDagPath sourcePath = meshPath;
    if (sourcePath.length() > 0) {
        sourcePath.pop();
    }
    return sourcePath;
}

SourceMeshStats sourceMeshStats(const MDagPath& selectedPath)
{
    SourceMeshStats stats;
    MDagPath meshPath = selectedPath;
    if (meshPath.node().hasFn(MFn::kTransform)) {
        if (meshPath.extendToShape() != MS::kSuccess) {
            return stats;
        }
    }
    if (!meshPath.node().hasFn(MFn::kMesh)) {
        return stats;
    }

    MStatus status;
    MFnMesh meshFn(meshPath, &status);
    if (!status) {
        return stats;
    }

    stats.vertices = meshFn.numVertices(&status);
    if (!status) {
        return {};
    }
    stats.edges = meshFn.numEdges(&status);
    if (!status) {
        return {};
    }
    stats.faces = meshFn.numPolygons(&status);
    if (!status) {
        return {};
    }

    MIntArray triangleCounts;
    MIntArray triangleVertices;
    status = meshFn.getTriangles(triangleCounts, triangleVertices);
    if (status) {
        for (unsigned int i = 0; i < triangleCounts.length(); ++i) {
            stats.triangles += triangleCounts[i];
        }
    }

    MObjectArray shaders;
    MIntArray shaderIndices;
    status = meshFn.getConnectedShaders(meshPath.instanceNumber(), shaders, shaderIndices);
    if (status) {
        stats.shadingGroups = static_cast<int>(shaders.length());
    }
    stats.captured = true;
    return stats;
}

struct SnapshotUv {
    double u = 0.0;
    double v = 0.0;
};

std::string sourceMeshSnapshot(const MDagPath& selectedPath)
{
    MDagPath meshPath = selectedPath;
    if (meshPath.node().hasFn(MFn::kTransform)) {
        if (meshPath.extendToShape() != MS::kSuccess) {
            return {};
        }
    }
    if (!meshPath.node().hasFn(MFn::kMesh)) {
        return {};
    }

    MStatus status;
    MFnMesh meshFn(meshPath, &status);
    if (!status) {
        return {};
    }

    MPointArray points;
    status = meshFn.getPoints(points, MSpace::kObject);
    if (!status) {
        return {};
    }

    MFloatVectorArray vertexNormals;
    const bool hasVertexNormals =
        meshFn.getVertexNormals(false, vertexNormals, MSpace::kObject) == MS::kSuccess
        && vertexNormals.length() == points.length();

    MIntArray faceCounts;
    MIntArray faceConnects;
    status = meshFn.getVertices(faceCounts, faceConnects);
    if (!status) {
        return {};
    }

    std::vector<SnapshotUv> faceVertexUvs;
    MString uvSetName;
    const bool hasUvSet = meshFn.getCurrentUVSetName(uvSetName) == MS::kSuccess
        && uvSetName.length() > 0
        && meshFn.numUVs(uvSetName, &status) > 0
        && status;
    bool hasFaceVertexUvs = hasUvSet;
    if (hasFaceVertexUvs) {
        unsigned int cursor = 0;
        for (unsigned int faceIndex = 0; faceIndex < faceCounts.length(); ++faceIndex) {
            const int count = faceCounts[faceIndex];
            for (int i = 0; i < count; ++i) {
                ++cursor;
                float u = 0.0f;
                float v = 0.0f;
                if (meshFn.getPolygonUV(static_cast<int>(faceIndex), i, u, v, &uvSetName) != MS::kSuccess) {
                    hasFaceVertexUvs = false;
                    break;
                }
                faceVertexUvs.push_back({u, v});
            }
            if (!hasFaceVertexUvs) {
                break;
            }
        }
    }
    if (!hasFaceVertexUvs) {
        faceVertexUvs.clear();
    }

    MObjectArray shaders;
    MIntArray shaderIndices;
    meshFn.getConnectedShaders(meshPath.instanceNumber(), shaders, shaderIndices);

    std::ostringstream out;
    out << std::setprecision(17);
    const int snapshotVersion = hasVertexNormals ? (hasFaceVertexUvs ? 3 : 2) : 1;
    out << "BFXSRCMESH " << snapshotVersion << "\n";
    out << "vertices " << points.length() << "\n";
    for (unsigned int i = 0; i < points.length(); ++i) {
        const MPoint& point = points[i];
        out << "v " << point.x << ' ' << point.y << ' ' << point.z << "\n";
    }

    if (hasVertexNormals) {
        out << "vertexNormals " << vertexNormals.length() << "\n";
        for (unsigned int i = 0; i < vertexNormals.length(); ++i) {
            const MFloatVector& normal = vertexNormals[i];
            out << "vn " << normal.x << ' ' << normal.y << ' ' << normal.z << "\n";
        }
    }

    out << "faces " << faceCounts.length() << "\n";
    unsigned int cursor = 0;
    for (unsigned int faceIndex = 0; faceIndex < faceCounts.length(); ++faceIndex) {
        const int count = faceCounts[faceIndex];
        out << "f " << count;
        for (int i = 0; i < count; ++i) {
            out << ' ' << faceConnects[cursor++];
        }
        out << "\n";
    }

    if (hasFaceVertexUvs) {
        out << "faceVertexUVs " << faceVertexUvs.size() << "\n";
        for (const SnapshotUv& uv : faceVertexUvs) {
            out << "uv " << uv.u << ' ' << uv.v << "\n";
        }
    }

    out << "faceShadingGroups " << shaderIndices.length() << "\n";
    out << "m";
    for (unsigned int i = 0; i < shaderIndices.length(); ++i) {
        out << ' ' << shaderIndices[i];
    }
    out << "\n";

    out << "shadingGroups " << shaders.length() << "\n";
    for (unsigned int i = 0; i < shaders.length(); ++i) {
        MFnDependencyNode shaderNode(shaders[i], &status);
        out << "sg " << (status ? shaderNode.name().asChar() : "") << "\n";
    }
    return out.str();
}

std::size_t linearProxyIndex(
    std::uint32_t x,
    std::uint32_t y,
    std::uint32_t z,
    std::uint32_t countX,
    std::uint32_t countY)
{
    return static_cast<std::size_t>(x)
        + static_cast<std::size_t>(countX) * (
            static_cast<std::size_t>(y)
            + static_cast<std::size_t>(countY) * static_cast<std::size_t>(z));
}

std::uint32_t coordinateToCell(double value, double low, double high, std::uint32_t count)
{
    if (count <= 1 || high <= low) {
        return 0;
    }

    const double normalized = (value - low) / (high - low);
    const double scaled = std::floor(normalized * static_cast<double>(count));
    return static_cast<std::uint32_t>(std::clamp<int>(
        static_cast<int>(scaled),
        0,
        static_cast<int>(count) - 1));
}

MPoint proxyCellCenter(
    const bfx::Bounds& bounds,
    std::uint32_t x,
    std::uint32_t y,
    std::uint32_t z,
    std::uint32_t countX,
    std::uint32_t countY,
    std::uint32_t countZ)
{
    const auto center = [](double low, double high, std::uint32_t index, std::uint32_t count) {
        const double step = (high - low) / static_cast<double>(std::max<std::uint32_t>(count, 1));
        return low + (static_cast<double>(index) + 0.5) * step;
    };

    return {
        center(bounds.min.x, bounds.max.x, x, countX),
        center(bounds.min.y, bounds.max.y, y, countY),
        center(bounds.min.z, bounds.max.z, z, countZ),
    };
}

bfx::Bounds proxyCellBounds(
    const bfx::Bounds& bounds,
    std::uint32_t x,
    std::uint32_t y,
    std::uint32_t z,
    std::uint32_t countX,
    std::uint32_t countY,
    std::uint32_t countZ)
{
    const auto edge = [](double low, double high, std::uint32_t index, std::uint32_t count) {
        const double step = (high - low) / static_cast<double>(std::max<std::uint32_t>(count, 1));
        return low + static_cast<double>(index) * step;
    };
    return {
        {
            edge(bounds.min.x, bounds.max.x, x, countX),
            edge(bounds.min.y, bounds.max.y, y, countY),
            edge(bounds.min.z, bounds.max.z, z, countZ),
        },
        {
            edge(bounds.min.x, bounds.max.x, x + 1, countX),
            edge(bounds.min.y, bounds.max.y, y + 1, countY),
            edge(bounds.min.z, bounds.max.z, z + 1, countZ),
        },
    };
}

bool rayHitsMesh(
    MFnMesh& meshFn,
    const MPoint& source,
    const MFloatVector& direction,
    float maxParam)
{
    MFloatPoint hitPoint;
    MStatus status;
    return meshFn.closestIntersection(
        MFloatPoint(source),
        direction,
        nullptr,
        nullptr,
        false,
        MSpace::kObject,
        maxParam,
        false,
        nullptr,
        hitPoint,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        1.0e-6f,
        &status) && status;
}

std::vector<bool> makeMeshOccupancyMask(
    const MDagPath& selectedPath,
    const bfx::Bounds& bounds,
    std::uint32_t countX,
    std::uint32_t countY,
    std::uint32_t countZ)
{
    const std::size_t cellCount =
        static_cast<std::size_t>(countX) * static_cast<std::size_t>(countY) * static_cast<std::size_t>(countZ);
    std::vector<bool> mask(cellCount, false);

    MDagPath meshPath = selectedPath;
    if (meshPath.node().hasFn(MFn::kTransform)) {
        MStatus extendStatus = meshPath.extendToShape();
        if (!extendStatus) {
            return {};
        }
    }

    MStatus status;
    MFnMesh meshFn(meshPath, &status);
    if (!status) {
        return {};
    }

    MPointArray points;
    status = meshFn.getPoints(points, MSpace::kObject);
    if (!status) {
        return {};
    }

    MIntArray triangleCounts;
    MIntArray triangleVertices;
    status = meshFn.getTriangles(triangleCounts, triangleVertices);
    if (!status) {
        return {};
    }

    const double cellEpsilon = std::max({
        (bounds.max.x - bounds.min.x) / static_cast<double>(std::max<std::uint32_t>(countX, 1)),
        (bounds.max.y - bounds.min.y) / static_cast<double>(std::max<std::uint32_t>(countY, 1)),
        (bounds.max.z - bounds.min.z) / static_cast<double>(std::max<std::uint32_t>(countZ, 1)),
    }) * 1.0e-7;
    for (unsigned int index = 0; index + 2 < triangleVertices.length(); index += 3) {
        const int ia = triangleVertices[index];
        const int ib = triangleVertices[index + 1];
        const int ic = triangleVertices[index + 2];
        if (ia < 0 || ib < 0 || ic < 0
            || static_cast<unsigned int>(ia) >= points.length()
            || static_cast<unsigned int>(ib) >= points.length()
            || static_cast<unsigned int>(ic) >= points.length()) {
            continue;
        }
        const bfx::Vec3 a{points[ia].x, points[ia].y, points[ia].z};
        const bfx::Vec3 b{points[ib].x, points[ib].y, points[ib].z};
        const bfx::Vec3 c{points[ic].x, points[ic].y, points[ic].z};
        const bfx::Vec3 triangleMin{
            std::min({a.x, b.x, c.x}),
            std::min({a.y, b.y, c.y}),
            std::min({a.z, b.z, c.z}),
        };
        const bfx::Vec3 triangleMax{
            std::max({a.x, b.x, c.x}),
            std::max({a.y, b.y, c.y}),
            std::max({a.z, b.z, c.z}),
        };
        const std::uint32_t minX = coordinateToCell(
            triangleMin.x - cellEpsilon,
            bounds.min.x,
            bounds.max.x,
            countX);
        const std::uint32_t maxX = coordinateToCell(
            triangleMax.x + cellEpsilon,
            bounds.min.x,
            bounds.max.x,
            countX);
        const std::uint32_t minY = coordinateToCell(
            triangleMin.y - cellEpsilon,
            bounds.min.y,
            bounds.max.y,
            countY);
        const std::uint32_t maxY = coordinateToCell(
            triangleMax.y + cellEpsilon,
            bounds.min.y,
            bounds.max.y,
            countY);
        const std::uint32_t minZ = coordinateToCell(
            triangleMin.z - cellEpsilon,
            bounds.min.z,
            bounds.max.z,
            countZ);
        const std::uint32_t maxZ = coordinateToCell(
            triangleMax.z + cellEpsilon,
            bounds.min.z,
            bounds.max.z,
            countZ);
        for (std::uint32_t z = minZ; z <= maxZ; ++z) {
            for (std::uint32_t y = minY; y <= maxY; ++y) {
                for (std::uint32_t x = minX; x <= maxX; ++x) {
                    const std::size_t cellIndex = linearProxyIndex(x, y, z, countX, countY);
                    if (mask[cellIndex]) {
                        continue;
                    }
                    const bfx::Bounds cellBounds = proxyCellBounds(
                        bounds,
                        x,
                        y,
                        z,
                        countX,
                        countY,
                        countZ);
                    if (bfx::triangleIntersectsBounds(a, b, c, cellBounds, cellEpsilon)) {
                        mask[cellIndex] = true;
                    }
                }
            }
        }
    }

    const float maxRayDistance = static_cast<float>(std::max({
        bounds.max.x - bounds.min.x,
        bounds.max.y - bounds.min.y,
        bounds.max.z - bounds.min.z,
    }) + 1.0);

    for (unsigned int i = 0; i < points.length(); ++i) {
        const MPoint& point = points[i];
        if (point.x < bounds.min.x || point.x > bounds.max.x
            || point.y < bounds.min.y || point.y > bounds.max.y
            || point.z < bounds.min.z || point.z > bounds.max.z) {
            continue;
        }

        const std::uint32_t x = coordinateToCell(point.x, bounds.min.x, bounds.max.x, countX);
        const std::uint32_t y = coordinateToCell(point.y, bounds.min.y, bounds.max.y, countY);
        const std::uint32_t z = coordinateToCell(point.z, bounds.min.z, bounds.max.z, countZ);
        mask[linearProxyIndex(x, y, z, countX, countY)] = true;
    }

    const MFloatVector positiveX(1.0f, 0.0f, 0.0f);
    const MFloatVector negativeX(-1.0f, 0.0f, 0.0f);
    for (std::uint32_t z = 0; z < countZ; ++z) {
        for (std::uint32_t y = 0; y < countY; ++y) {
            for (std::uint32_t x = 0; x < countX; ++x) {
                const std::size_t index = linearProxyIndex(x, y, z, countX, countY);
                if (mask[index]) {
                    continue;
                }

                const MPoint center = proxyCellCenter(bounds, x, y, z, countX, countY, countZ);
                if (rayHitsMesh(meshFn, center, positiveX, maxRayDistance)
                    && rayHitsMesh(meshFn, center, negativeX, maxRayDistance)) {
                    mask[index] = true;
                }
            }
        }
    }

    if (std::none_of(mask.begin(), mask.end(), [](bool occupied) { return occupied; })) {
        return {};
    }
    return mask;
}

void deleteNodeIfExists(const MString& nodeName)
{
    if (nodeName.length() == 0) {
        return;
    }

    MSelectionList selection;
    if (selection.add(nodeName) != MS::kSuccess) {
        return;
    }

    MString command = "delete \"";
    command += nodeName;
    command += "\"";
    MGlobal::executeCommand(command, false, false);
}

} // namespace

void* BfxPrepareCmd::creator()
{
    return new BfxPrepareCmd();
}

void BfxPrepareCmd::clearUndoState()
{
    previousSelection_.clear();
    sourceNodeName_ = "";
    assetNodeName_ = "";
}

MSyntax BfxPrepareCmd::newSyntax()
{
    MSyntax syntax;
    syntax.addFlag(kCellsXFlag, kCellsXLongFlag, MSyntax::kLong);
    syntax.addFlag(kCellsYFlag, kCellsYLongFlag, MSyntax::kLong);
    syntax.addFlag(kCellsZFlag, kCellsZLongFlag, MSyntax::kLong);
    syntax.addFlag(kProxyXFlag, kProxyXLongFlag, MSyntax::kLong);
    syntax.addFlag(kProxyYFlag, kProxyYLongFlag, MSyntax::kLong);
    syntax.addFlag(kProxyZFlag, kProxyZLongFlag, MSyntax::kLong);
    syntax.addFlag(kSingleGroupFlag, kSingleGroupLongFlag, MSyntax::kBoolean);
    syntax.addFlag(kPatternFlag, kPatternLongFlag, MSyntax::kString);
    syntax.addFlag(kSitesFlag, kSitesLongFlag, MSyntax::kLong);
    syntax.addFlag(kSectorsFlag, kSectorsLongFlag, MSyntax::kLong);
    syntax.addFlag(kSeedFlag, kSeedLongFlag, MSyntax::kLong);
    syntax.addFlag(kSliceAngleFlag, kSliceAngleLongFlag, MSyntax::kDouble);
    syntax.addFlag(kMeshOccupancyFlag, kMeshOccupancyLongFlag, MSyntax::kBoolean);
    syntax.addFlag(kProxyCacheDataFlag, kProxyCacheDataLongFlag, MSyntax::kString);
    syntax.addFlag(kProxyBackendFlag, kProxyBackendLongFlag, MSyntax::kString);
    return syntax;
}

MStatus BfxPrepareCmd::doIt(const MArgList& args)
{
    clearUndoState();

    MStatus status;
    MArgDatabase argData(syntax(), args, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MSelectionList selection;
    MGlobal::getActiveSelectionList(selection);
    previousSelection_ = selection;
    if (selection.length() != 1) {
        MGlobal::displayError("bfxPrepare requires exactly one selected mesh or transform.");
        return MS::kFailure;
    }

    MDagPath selectedPath;
    status = selection.getDagPath(0, selectedPath);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MDagPath meshPath;
    status = meshDagPath(selectedPath, meshPath);
    if (!status) {
        MGlobal::displayError("bfxPrepare selection must resolve to a polygon mesh shape.");
        return status;
    }
    const MDagPath sourcePath = sourceTransformDagPath(meshPath);
    sourceNodeName_ = sourcePath.fullPathName();

    MFnMesh sourceMesh(meshPath, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    const MBoundingBox selectedBounds = sourceMesh.boundingBox(&status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    const SourceMeshStats meshStats = sourceMeshStats(meshPath);
    const std::string meshSnapshot = sourceMeshSnapshot(meshPath);

    bool singleGroup = false;
    if (argData.isFlagSet(kSingleGroupFlag)) {
        argData.getFlagArgument(kSingleGroupFlag, 0, singleGroup);
    }
    singleGroup_ = singleGroup;

    MString patternValue = "grid";
    if (argData.isFlagSet(kPatternFlag)) {
        argData.getFlagArgument(kPatternFlag, 0, patternValue);
    }
    pattern_ = patternValue;

    const std::string patternKind = toLowerAscii(patternValue);
    if (patternKind != "grid" && patternKind != "voronoi" && patternKind != "radial" && patternKind != "slice") {
        MGlobal::displayError("bfxPrepare -pattern must be \"grid\", \"voronoi\", \"radial\", or \"slice\".");
        return MS::kFailure;
    }

    bfx::BoundsAssetOptions options;
    options.proxyBounds = toBounds(selectedBounds);
    if (patternKind == "voronoi") {
        options.patternKind = bfx::PreparedPatternKind::Voronoi;
        options.patternName = "maya-voronoi";
    } else if (patternKind == "radial") {
        options.patternKind = bfx::PreparedPatternKind::Radial;
        options.patternName = "maya-radial";
    } else if (patternKind == "slice") {
        options.patternKind = bfx::PreparedPatternKind::Slice;
        options.patternName = "maya-slice";
    } else {
        options.patternKind = bfx::PreparedPatternKind::Grid;
        options.patternName = "maya-grid";
    }
    options.cellsX = readCellFlag(argData, kCellsXFlag, 2);
    options.cellsY = readCellFlag(argData, kCellsYFlag, 1);
    options.cellsZ = readCellFlag(argData, kCellsZFlag, 1);
    options.proxyCellsX = readCellFlag(argData, kProxyXFlag, 1);
    options.proxyCellsY = readCellFlag(argData, kProxyYFlag, 1);
    options.proxyCellsZ = readCellFlag(argData, kProxyZFlag, 1);
    options.siteCount = readUnsignedFlag(argData, kSitesFlag, 8, 1);
    options.sectorCount = readUnsignedFlag(argData, kSectorsFlag, 8, 2);
    const double sliceAngle = readDoubleFlag(argData, kSliceAngleFlag, 35.0);
    options.sliceAngleRadians = sliceAngle * kPi / 180.0;
    options.seed = readUnsignedFlag(argData, kSeedFlag, 1, 0);
    options.grouping = singleGroup ? bfx::GridPatternGrouping::SingleGroup : bfx::GridPatternGrouping::PerCell;
    const bool meshOccupancy = readBoolFlag(argData, kMeshOccupancyFlag, false);
    std::size_t totalProxyCellCount =
        static_cast<std::size_t>(options.proxyCellsX)
        * static_cast<std::size_t>(options.proxyCellsY)
        * static_cast<std::size_t>(options.proxyCellsZ);
    std::size_t occupiedProxyCellCount = totalProxyCellCount;
    MString meshOccupancyMethod = "disabled";
    cellsX_ = static_cast<int>(options.cellsX);
    cellsY_ = static_cast<int>(options.cellsY);
    cellsZ_ = static_cast<int>(options.cellsZ);
    proxyX_ = static_cast<int>(options.proxyCellsX);
    proxyY_ = static_cast<int>(options.proxyCellsY);
    proxyZ_ = static_cast<int>(options.proxyCellsZ);
    sites_ = static_cast<int>(options.siteCount);
    sectors_ = static_cast<int>(options.sectorCount);
    seed_ = static_cast<int>(options.seed);
    sliceAngle_ = sliceAngle;
    meshOccupancy_ = meshOccupancy;
    if (meshOccupancy) {
        options.occupiedProxyCells = makeMeshOccupancyMask(
            meshPath,
            options.proxyBounds,
            options.proxyCellsX,
            options.proxyCellsY,
            options.proxyCellsZ);
        if (options.occupiedProxyCells.empty()) {
            meshOccupancyMethod = "fallbackBounds";
            MGlobal::displayWarning("bfxPrepare -meshOccupancy could not sample mesh triangles; using full proxy bounds.");
        } else {
            occupiedProxyCellCount = static_cast<std::size_t>(std::count(
                options.occupiedProxyCells.begin(),
                options.occupiedProxyCells.end(),
                true));
            meshOccupancyMethod = "triangleSAT+bidirectionalRay";
        }
    }

    MString proxyCacheData;
    if (argData.isFlagSet(kProxyCacheDataFlag)) {
        argData.getFlagArgument(kProxyCacheDataFlag, 0, proxyCacheData);
    }
    MString proxyBackend = proxyCacheData.length() > 0
        ? "coacd"
        : (meshOccupancy ? "meshOccupancy" : "bounds");
    if (argData.isFlagSet(kProxyBackendFlag)) {
        argData.getFlagArgument(kProxyBackendFlag, 0, proxyBackend);
    }
    proxyCacheData_ = proxyCacheData;
    proxyBackend_ = proxyBackend;

    bfx::AssetCache cache;
    if (proxyCacheData.length() > 0) {
        bfx::AssetCacheParseResult parsed = bfx::deserializeAssetCache(proxyCacheData.asChar());
        if (!parsed.ok || parsed.cache.proxies.empty()) {
            MString message = "bfxPrepare -proxyCacheData is not a valid non-empty BFX cache payload.";
            if (!parsed.errors.empty()) {
                message += " ";
                message += parsed.errors.front().c_str();
            }
            MGlobal::displayError(message);
            return MS::kFailure;
        }
        std::vector<bfx::ConvexPolyhedron> convexShapes;
        convexShapes.reserve(parsed.cache.proxies.size());
        for (bfx::ConvexProxy& proxy : parsed.cache.proxies) {
            convexShapes.push_back(std::move(proxy.shape));
        }
        cache = bfx::makeConvexAssetCache(options, std::move(convexShapes));
        if (cache.proxies.empty()) {
            MGlobal::displayError("bfxPrepare decomposition payload contained no usable convex hulls.");
            return MS::kFailure;
        }
        totalProxyCellCount = cache.proxies.size();
        occupiedProxyCellCount = cache.proxies.size();
        meshOccupancyMethod = "convexDecomposition";
    } else {
        cache = bfx::makeBoundsAssetCache(options);
    }
    const MString coreData(bfx::serializeAssetCache(cache).c_str());

    MDGModifier dg;
    const MObject assetObj = dg.createNode(BfxAssetNode::kTypeId, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = dg.doIt();
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDependencyNode assetNode(assetObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MPlug(assetObj, BfxAssetNode::aProxyCount).setInt(static_cast<int>(cache.proxies.size()));
    MPlug(assetObj, BfxAssetNode::aCompoundCount).setInt(static_cast<int>(cache.compounds.size()));
    MPlug(assetObj, BfxAssetNode::aPatternCount).setInt(static_cast<int>(cache.patterns.size()));
    MPlug(assetObj, BfxAssetNode::aPrepared).setBool(true);
    MPlug(assetObj, BfxAssetNode::aCoreData).setString(coreData);
    status = addStringAttribute(assetObj, "bfxCoordinateSpace", "bfxCsp", "object");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(assetObj, "bfxMeshOccupancyEnabled", "bfxMoe", meshOccupancy ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(assetObj, "bfxMeshOccupancyMethod", "bfxMom", meshOccupancyMethod);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(assetObj, "bfxProxyBackend", "bfxPbe", proxyBackend);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        assetObj,
        "bfxTotalProxyCellCount",
        "bfxTpcc",
        static_cast<int>(totalProxyCellCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        assetObj,
        "bfxOccupiedProxyCellCount",
        "bfxOpcc",
        static_cast<int>(occupiedProxyCellCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(assetObj, "bfxSourceMeshStatsCaptured", "bfxSms", meshStats.captured ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(assetObj, "bfxSourceVertexCount", "bfxSvc", meshStats.vertices);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(assetObj, "bfxSourceEdgeCount", "bfxSec", meshStats.edges);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(assetObj, "bfxSourceFaceCount", "bfxSfc", meshStats.faces);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(assetObj, "bfxSourceTriangleCount", "bfxStc", meshStats.triangles);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(assetObj, "bfxSourceShadingGroupCount", "bfxSsg", meshStats.shadingGroups);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    const MPoint sourceBoundsMin = selectedBounds.min();
    const MPoint sourceBoundsMax = selectedBounds.max();
    const double sourceExtentX = sourceBoundsMax.x - sourceBoundsMin.x;
    const double sourceExtentY = sourceBoundsMax.y - sourceBoundsMin.y;
    const double sourceExtentZ = sourceBoundsMax.z - sourceBoundsMin.z;
    status = addDoubleAttribute(assetObj, "bfxSourceBoundsMinX", "bfxSbnx", sourceBoundsMin.x);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(assetObj, "bfxSourceBoundsMinY", "bfxSbny", sourceBoundsMin.y);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(assetObj, "bfxSourceBoundsMinZ", "bfxSbnz", sourceBoundsMin.z);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(assetObj, "bfxSourceBoundsMaxX", "bfxSbxx", sourceBoundsMax.x);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(assetObj, "bfxSourceBoundsMaxY", "bfxSbxy", sourceBoundsMax.y);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(assetObj, "bfxSourceBoundsMaxZ", "bfxSbxz", sourceBoundsMax.z);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(assetObj, "bfxSourceExtentX", "bfxSex", sourceExtentX);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(assetObj, "bfxSourceExtentY", "bfxSey", sourceExtentY);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(assetObj, "bfxSourceExtentZ", "bfxSez", sourceExtentZ);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(
        assetObj,
        "bfxSourceBoundsDiagonal",
        "bfxSbd",
        std::sqrt(sourceExtentX * sourceExtentX + sourceExtentY * sourceExtentY + sourceExtentZ * sourceExtentZ));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(assetObj, "bfxSourceMeshSnapshot", "bfxSmsh", MString(meshSnapshot.c_str()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        assetObj,
        "bfxSourceMeshSnapshotBytes",
        "bfxSmb",
        static_cast<int>(meshSnapshot.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDependencyNode sourceNode(sourcePath.node(), &status);
    if (status) {
        MPlug sourceMessage = sourceNode.findPlug("message", true, &status);
        MPlug assetSource = MPlug(assetObj, BfxAssetNode::aSourceMesh);
        if (status) {
            MDGModifier connectModifier;
            connectModifier.connect(sourceMessage, assetSource);
            connectModifier.doIt();
        }
    }

    MString result = assetNode.name();
    assetNodeName_ = result;
    MSelectionList newSelection;
    newSelection.add(assetObj);
    MGlobal::setActiveSelectionList(newSelection);

    setResult(result);

    MString info = "bfxPrepare created ";
    info += result;
    info += " with ";
    info += static_cast<int>(cache.proxies.size());
    info += " proxy and ";
    info += static_cast<int>(cache.patterns.front().cells.size());
    info += " ";
    info += patternKind.c_str();
    info += " cells.";
    MGlobal::displayInfo(info);

    return MS::kSuccess;
}

MStatus BfxPrepareCmd::undoIt()
{
    deleteNodeIfExists(assetNodeName_);
    MGlobal::setActiveSelectionList(previousSelection_);
    return MS::kSuccess;
}

MStatus BfxPrepareCmd::redoIt()
{
    if (sourceNodeName_.length() == 0) {
        return MS::kFailure;
    }

    MSelectionList selection;
    MStatus status = selection.add(sourceNodeName_);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MGlobal::setActiveSelectionList(selection);

    MArgList replayArgs;
    replayArgs.addArg(MString(kCellsXLongFlag));
    replayArgs.addArg(cellsX_);
    replayArgs.addArg(MString(kCellsYLongFlag));
    replayArgs.addArg(cellsY_);
    replayArgs.addArg(MString(kCellsZLongFlag));
    replayArgs.addArg(cellsZ_);
    replayArgs.addArg(MString(kProxyXLongFlag));
    replayArgs.addArg(proxyX_);
    replayArgs.addArg(MString(kProxyYLongFlag));
    replayArgs.addArg(proxyY_);
    replayArgs.addArg(MString(kProxyZLongFlag));
    replayArgs.addArg(proxyZ_);
    replayArgs.addArg(MString(kSingleGroupLongFlag));
    replayArgs.addArg(singleGroup_);
    replayArgs.addArg(MString(kPatternLongFlag));
    replayArgs.addArg(pattern_);
    replayArgs.addArg(MString(kSitesLongFlag));
    replayArgs.addArg(sites_);
    replayArgs.addArg(MString(kSectorsLongFlag));
    replayArgs.addArg(sectors_);
    replayArgs.addArg(MString(kSeedLongFlag));
    replayArgs.addArg(seed_);
    replayArgs.addArg(MString(kSliceAngleLongFlag));
    replayArgs.addArg(sliceAngle_);
    replayArgs.addArg(MString(kMeshOccupancyLongFlag));
    replayArgs.addArg(meshOccupancy_);
    if (proxyCacheData_.length() > 0) {
        replayArgs.addArg(MString(kProxyCacheDataLongFlag));
        replayArgs.addArg(proxyCacheData_);
        replayArgs.addArg(MString(kProxyBackendLongFlag));
        replayArgs.addArg(proxyBackend_);
    }
    return doIt(replayArgs);
}

bool BfxPrepareCmd::isUndoable() const
{
    return true;
}

} // namespace bfx::maya
