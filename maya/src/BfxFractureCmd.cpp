#include "bfx/maya/BfxFractureCmd.h"

#include "bfx/AssetCache.h"
#include "bfx/FractureSolver.h"
#include "bfx/Geometry.h"
#include "bfx/SourceMeshSnapshot.h"
#include "bfx/SolidFracture.h"
#include "bfx/VisualSolid.h"
#include "bfx/maya/AssetSelection.h"
#include "bfx/maya/BfxAssetNode.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <tuple>
#include <unordered_map>
#include <vector>

#include <maya/MArgDatabase.h>
#include <maya/MDagModifier.h>
#include <maya/MFnDagNode.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnMessageAttribute.h>
#include <maya/MFnMesh.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnNumericData.h>
#include <maya/MFnStringData.h>
#include <maya/MFnTransform.h>
#include <maya/MFnTypedAttribute.h>
#include <maya/MFloatArray.h>
#include <maya/MGlobal.h>
#include <maya/MIntArray.h>
#include <maya/MItMeshEdge.h>
#include <maya/MMatrix.h>
#include <maya/MObject.h>
#include <maya/MPlug.h>
#include <maya/MPlugArray.h>
#include <maya/MPoint.h>
#include <maya/MPointArray.h>
#include <maya/MSelectionList.h>
#include <maya/MString.h>
#include <maya/MStringArray.h>
#include <maya/MTransformationMatrix.h>
#include <maya/MVector.h>
#include <maya/MVectorArray.h>

namespace bfx::maya {
namespace {

constexpr const char* kPatternFlag = "-p";
constexpr const char* kPatternLongFlag = "-patternIndex";
constexpr const char* kImpactXFlag = "-ix";
constexpr const char* kImpactXLongFlag = "-impactX";
constexpr const char* kImpactYFlag = "-iy";
constexpr const char* kImpactYLongFlag = "-impactY";
constexpr const char* kImpactZFlag = "-iz";
constexpr const char* kImpactZLongFlag = "-impactZ";
constexpr const char* kNormalXFlag = "-nx";
constexpr const char* kNormalXLongFlag = "-normalX";
constexpr const char* kNormalYFlag = "-ny";
constexpr const char* kNormalYLongFlag = "-normalY";
constexpr const char* kNormalZFlag = "-nz";
constexpr const char* kNormalZLongFlag = "-normalZ";
constexpr const char* kRadiusFlag = "-r";
constexpr const char* kRadiusLongFlag = "-radius";
constexpr const char* kLocalizePatternFlag = "-lp";
constexpr const char* kLocalizePatternLongFlag = "-localizePattern";
constexpr const char* kExplodeFlag = "-e";
constexpr const char* kExplodeLongFlag = "-explode";
constexpr const char* kHideSourceFlag = "-hs";
constexpr const char* kHideSourceLongFlag = "-hideSource";
constexpr const char* kMaxPiecesFlag = "-mp";
constexpr const char* kMaxPiecesLongFlag = "-maxPieces";
constexpr const char* kRigidBodiesFlag = "-rb";
constexpr const char* kRigidBodiesLongFlag = "-rigidBodies";
constexpr const char* kDensityFlag = "-den";
constexpr const char* kDensityLongFlag = "-density";
constexpr const char* kSourcePatchesFlag = "-sp";
constexpr const char* kSourcePatchesLongFlag = "-sourcePatches";
constexpr const char* kSourcePatchVisualsFlag = "-spv";
constexpr const char* kSourcePatchVisualsLongFlag = "-sourcePatchVisuals";

double readDoubleFlag(const MArgDatabase& args, const char* flag, double fallback)
{
    if (!args.isFlagSet(flag)) {
        return fallback;
    }

    double value = fallback;
    args.getFlagArgument(flag, 0, value);
    return value;
}

int readIntFlag(const MArgDatabase& args, const char* flag, int fallback)
{
    if (!args.isFlagSet(flag)) {
        return fallback;
    }

    int value = fallback;
    args.getFlagArgument(flag, 0, value);
    return value;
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

std::size_t readSizeFlag(const MArgDatabase& args, const char* flag, std::size_t fallback)
{
    if (!args.isFlagSet(flag)) {
        return fallback;
    }

    int value = static_cast<int>(fallback);
    args.getFlagArgument(flag, 0, value);
    return static_cast<std::size_t>(std::max(value, 0));
}

double compoundVolume(
    const bfx::Compound& compound,
    const std::unordered_map<bfx::Id, const bfx::ConvexProxy*>& proxyById)
{
    double totalVolume = 0.0;
    for (bfx::Id proxyId : compound.convexIds) {
        const auto found = proxyById.find(proxyId);
        if (found != proxyById.end()) {
            totalVolume += found->second->ghost ? -found->second->volume : found->second->volume;
        }
    }
    return totalVolume;
}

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

MStatus setAllEdgesHard(MFnMesh& meshFn)
{
    MStatus status;
    const int edgeCount = meshFn.numEdges(&status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    for (int edgeId = 0; edgeId < edgeCount; ++edgeId) {
        status = meshFn.setEdgeSmoothing(edgeId, false);
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }
    return meshFn.cleanupEdgeSmoothing();
}

MStatus addMessageArrayAttribute(
    MObject node,
    const char* longName,
    const char* shortName)
{
    MStatus status;
    MFnMessageAttribute attrFn;
    const MObject attr = attrFn.create(longName, shortName, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    attrFn.setArray(true);
    attrFn.setIndexMatters(false);
    attrFn.setStorable(true);
    attrFn.setWritable(true);

    MFnDependencyNode depNode(node, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = depNode.addAttribute(attr);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    return MS::kSuccess;
}

MStatus addMessageAttribute(
    MObject node,
    const char* longName,
    const char* shortName)
{
    MStatus status;
    MFnMessageAttribute attrFn;
    const MObject attr = attrFn.create(longName, shortName, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    attrFn.setStorable(true);
    attrFn.setWritable(true);

    MFnDependencyNode depNode(node, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = depNode.addAttribute(attr);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    return MS::kSuccess;
}

MStatus connectMessageToMessage(
    MObject sourceNodeObj,
    const char* sourceAttribute,
    MObject destinationNodeObj,
    const char* destinationAttribute)
{
    MStatus status;
    MFnDependencyNode sourceNode(sourceNodeObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MPlug sourcePlug = sourceNode.findPlug(sourceAttribute, true, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDependencyNode destinationNode(destinationNodeObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MPlug destinationPlug = destinationNode.findPlug(destinationAttribute, true, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MDGModifier dg;
    status = dg.connect(sourcePlug, destinationPlug);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    return dg.doIt();
}

MStatus ensureMessageArrayAttribute(
    MObject node,
    const char* longName,
    const char* shortName)
{
    MStatus status;
    MFnDependencyNode depNode(node, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    depNode.attribute(longName, &status);
    if (status) {
        return MS::kSuccess;
    }
    return addMessageArrayAttribute(node, longName, shortName);
}

bool faceOnBoundsPlane(
    const bfx::ConvexPolyhedron& polyhedron,
    const bfx::Face& face,
    const bfx::Bounds& sourceBounds,
    double epsilon)
{
    const auto onPlane = [&](char axis, double value) {
        for (std::size_t vertexIndex : face.vertices) {
            const bfx::Vec3& vertex = polyhedron.vertices[vertexIndex];
            double coordinate = vertex.z;
            if (axis == 'x') {
                coordinate = vertex.x;
            } else if (axis == 'y') {
                coordinate = vertex.y;
            }
            if (std::abs(coordinate - value) > epsilon) {
                return false;
            }
        }
        return true;
    };

    return onPlane('x', sourceBounds.min.x)
        || onPlane('x', sourceBounds.max.x)
        || onPlane('y', sourceBounds.min.y)
        || onPlane('y', sourceBounds.max.y)
        || onPlane('z', sourceBounds.min.z)
        || onPlane('z', sourceBounds.max.z);
}

bool facesShareContact(
    const bfx::ConvexPolyhedron& lhsPolyhedron,
    const bfx::Face& lhsFace,
    const bfx::ConvexPolyhedron& rhsPolyhedron,
    const bfx::Face& rhsFace,
    double epsilon)
{
    return bfx::coplanarOpposingFacesOverlapWithArea(
        lhsPolyhedron,
        lhsFace,
        rhsPolyhedron,
        rhsFace,
        epsilon);
}

bool boundsCanTouch(const bfx::Bounds& lhs, const bfx::Bounds& rhs, double epsilon)
{
    return !(lhs.max.x < rhs.min.x - epsilon || rhs.max.x < lhs.min.x - epsilon ||
        lhs.max.y < rhs.min.y - epsilon || rhs.max.y < lhs.min.y - epsilon ||
        lhs.max.z < rhs.min.z - epsilon || rhs.max.z < lhs.min.z - epsilon);
}

bool faceTouchesSiblingProxy(
    const bfx::ConvexProxy& proxy,
    const bfx::Face& face,
    const std::vector<const bfx::ConvexProxy*>& compoundProxies,
    double epsilon)
{
    for (const bfx::ConvexProxy* sibling : compoundProxies) {
        if (!sibling || sibling->id == proxy.id || !boundsCanTouch(proxy.bounds, sibling->bounds, epsilon)) {
            continue;
        }
        for (const bfx::Face& siblingFace : sibling->shape.faces) {
            if (facesShareContact(proxy.shape, face, sibling->shape, siblingFace, epsilon)) {
                return true;
            }
        }
    }
    return false;
}

int polyhedronInvalidEdgeCount(const bfx::ConvexPolyhedron& polyhedron)
{
    std::map<std::pair<std::size_t, std::size_t>, int> edgeUses;
    int invalid = 0;
    for (const bfx::Face& face : polyhedron.faces) {
        const std::set<std::size_t> uniqueVertices(face.vertices.begin(), face.vertices.end());
        if (uniqueVertices.size() != face.vertices.size() || face.vertices.size() < 3) {
            ++invalid;
        }
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            std::size_t lhs = face.vertices[i];
            std::size_t rhs = face.vertices[(i + 1) % face.vertices.size()];
            if (rhs < lhs) {
                std::swap(lhs, rhs);
            }
            ++edgeUses[{lhs, rhs}];
        }
    }
    invalid += static_cast<int>(std::count_if(
        edgeUses.begin(),
        edgeUses.end(),
        [](const auto& entry) { return entry.second != 2; }));

    std::vector<std::vector<std::size_t>> incidentFaces(polyhedron.vertices.size());
    for (std::size_t faceIndex = 0; faceIndex < polyhedron.faces.size(); ++faceIndex) {
        for (std::size_t vertex : polyhedron.faces[faceIndex].vertices) {
            if (vertex < incidentFaces.size()) {
                incidentFaces[vertex].push_back(faceIndex);
            } else {
                ++invalid;
            }
        }
    }
    for (std::size_t vertex = 0; vertex < incidentFaces.size(); ++vertex) {
        const std::vector<std::size_t>& faces = incidentFaces[vertex];
        if (faces.empty()) {
            continue;
        }
        std::set<std::size_t> visited{faces.front()};
        std::vector<std::size_t> frontier{faces.front()};
        while (!frontier.empty()) {
            const std::size_t current = frontier.back();
            frontier.pop_back();
            const bfx::Face& currentFace = polyhedron.faces[current];
            for (std::size_t candidate : faces) {
                if (visited.count(candidate) > 0) {
                    continue;
                }
                const bfx::Face& candidateFace = polyhedron.faces[candidate];
                bool sharesIncidentEdge = false;
                for (std::size_t neighbor : currentFace.vertices) {
                    if (neighbor == vertex) {
                        continue;
                    }
                    if (std::find(
                            candidateFace.vertices.begin(),
                            candidateFace.vertices.end(),
                            neighbor) != candidateFace.vertices.end()) {
                        sharesIncidentEdge = true;
                        break;
                    }
                }
                if (sharesIncidentEdge) {
                    visited.insert(candidate);
                    frontier.push_back(candidate);
                }
            }
        }
        if (visited.size() != faces.size()) {
            ++invalid;
        }
    }
    return invalid;
}

MString joinFaceIndices(const std::vector<int>& indices)
{
    std::ostringstream out;
    for (std::size_t i = 0; i < indices.size(); ++i) {
        if (i > 0) {
            out << ' ';
        }
        out << indices[i];
    }
    return out.str().c_str();
}

MString joinFaceIndices(const std::vector<std::size_t>& indices)
{
    std::ostringstream out;
    for (std::size_t i = 0; i < indices.size(); ++i) {
        if (i > 0) {
            out << ' ';
        }
        out << indices[i];
    }
    return out.str().c_str();
}

void appendPolyhedron(
    const bfx::ConvexProxy& proxy,
    const std::vector<const bfx::ConvexProxy*>& compoundProxies,
    const bfx::Vec3& localOrigin,
    bool forceTetrahedralized,
    MPointArray& points,
    MIntArray& faceCounts,
    MIntArray& faceConnects,
    std::vector<int>& exteriorFaces,
    std::vector<int>& interiorFaces,
    int& internalContactFaceCount,
    int& repairedProxyCount)
{
    const bfx::ConvexPolyhedron& polyhedron = proxy.shape;
    if (forceTetrahedralized || polyhedronInvalidEdgeCount(polyhedron) > 0) {
        bfx::Vec3 center;
        for (const bfx::Vec3& vertex : polyhedron.vertices) {
            center += vertex;
        }
        if (!polyhedron.vertices.empty()) {
            center = center / static_cast<double>(polyhedron.vertices.size());
        }
        for (const bfx::Face& face : polyhedron.faces) {
            if (face.vertices.size() < 3 || face.vertices.front() >= polyhedron.vertices.size()) {
                continue;
            }
            const bool siblingContact = faceTouchesSiblingProxy(
                proxy,
                face,
                compoundProxies,
                1.0e-6);
            if (siblingContact) {
                ++internalContactFaceCount;
            }
            const bool exterior = !siblingContact
                && faceOnBoundsPlane(polyhedron, face, proxy.sourceBounds, 1.0e-6);
            for (std::size_t index = 1; index + 1 < face.vertices.size(); ++index) {
                const std::size_t ia = face.vertices.front();
                const std::size_t ib = face.vertices[index];
                const std::size_t ic = face.vertices[index + 1];
                if (ib >= polyhedron.vertices.size() || ic >= polyhedron.vertices.size()) {
                    continue;
                }
                const bfx::Vec3& a = polyhedron.vertices[ia];
                const bfx::Vec3& b = polyhedron.vertices[ib];
                const bfx::Vec3& c = polyhedron.vertices[ic];
                if (bfx::length(bfx::cross(b - a, c - a)) <= 1.0e-12
                    || std::abs(bfx::dot(bfx::cross(b - a, c - a), center - a)) <= 1.0e-14) {
                    continue;
                }
                const int start = static_cast<int>(points.length());
                points.append(a.x - localOrigin.x, a.y - localOrigin.y, a.z - localOrigin.z);
                points.append(b.x - localOrigin.x, b.y - localOrigin.y, b.z - localOrigin.z);
                points.append(c.x - localOrigin.x, c.y - localOrigin.y, c.z - localOrigin.z);
                points.append(center.x - localOrigin.x, center.y - localOrigin.y, center.z - localOrigin.z);
                const int tetraFaces[4][3] = {
                    {0, 1, 2},
                    {0, 3, 1},
                    {1, 3, 2},
                    {2, 3, 0},
                };
                for (int tetraFace = 0; tetraFace < 4; ++tetraFace) {
                    const int outputFace = static_cast<int>(faceCounts.length());
                    faceCounts.append(3);
                    for (int corner = 0; corner < 3; ++corner) {
                        faceConnects.append(start + tetraFaces[tetraFace][corner]);
                    }
                    if (tetraFace == 0 && exterior) {
                        exteriorFaces.push_back(outputFace);
                    } else {
                        interiorFaces.push_back(outputFace);
                    }
                }
            }
        }
        ++repairedProxyCount;
        return;
    }
    const int startIndex = static_cast<int>(points.length());
    for (const bfx::Vec3& vertex : polyhedron.vertices) {
        points.append(vertex.x - localOrigin.x, vertex.y - localOrigin.y, vertex.z - localOrigin.z);
    }

    for (const bfx::Face& face : polyhedron.faces) {
        const bool siblingContact = faceTouchesSiblingProxy(proxy, face, compoundProxies, 1.0e-6);
        if (siblingContact) {
            ++internalContactFaceCount;
        }
        const int outputFaceIndex = static_cast<int>(faceCounts.length());
        faceCounts.append(static_cast<int>(face.vertices.size()));
        for (std::size_t vertexIndex : face.vertices) {
            faceConnects.append(startIndex + static_cast<int>(vertexIndex));
        }
        if (!siblingContact
            && faceOnBoundsPlane(polyhedron, face, proxy.sourceBounds, 1.0e-6)) {
            exteriorFaces.push_back(outputFaceIndex);
        } else {
            interiorFaces.push_back(outputFaceIndex);
        }
    }
}

std::string escapedMelString(const std::string& text)
{
    std::string escaped;
    escaped.reserve(text.size());
    for (char ch : text) {
        if (ch == '\\' || ch == '"') {
            escaped.push_back('\\');
        }
        escaped.push_back(ch);
    }
    return escaped;
}

MStatus assignSourcePatchDebugMaterials(
    const MString& patchTransformName,
    const bfx::SourceMeshPatch& sourcePatch,
    const std::vector<std::string>& shadingGroups)
{
    if (patchTransformName.length() == 0 || sourcePatch.faceShadingGroups.empty() || shadingGroups.empty()) {
        return MS::kSuccess;
    }

    std::map<int, std::vector<std::size_t>> facesByMaterial;
    for (std::size_t faceIndex = 0; faceIndex < sourcePatch.faceShadingGroups.size(); ++faceIndex) {
        const int materialIndex = sourcePatch.faceShadingGroups[faceIndex];
        if (materialIndex < 0 || static_cast<std::size_t>(materialIndex) >= shadingGroups.size()) {
            continue;
        }
        facesByMaterial[materialIndex].push_back(faceIndex);
    }

    for (const auto& [materialIndex, faceIndices] : facesByMaterial) {
        if (faceIndices.empty()) {
            continue;
        }

        const std::string& shadingGroup = shadingGroups[static_cast<std::size_t>(materialIndex)];
        if (shadingGroup.empty()) {
            continue;
        }

        MSelectionList selection;
        if (selection.add(shadingGroup.c_str()) != MS::kSuccess) {
            continue;
        }

        std::ostringstream command;
        command << "sets -edit -forceElement \"" << escapedMelString(shadingGroup) << "\"";
        for (std::size_t faceIndex : faceIndices) {
            command << " \"" << escapedMelString(patchTransformName.asChar()) << ".f[" << faceIndex << "]\"";
        }
        command << ";";
        MGlobal::executeCommand(command.str().c_str(), false, false);
    }

    return MS::kSuccess;
}

MStatus applySourcePatchNormals(
    MFnMesh& meshFn,
    const bfx::SourceMeshPatch& sourcePatch,
    const std::vector<int>& weldedVertexIndices)
{
    if (sourcePatch.vertexNormals.size() != sourcePatch.vertices.size()
        || weldedVertexIndices.size() != sourcePatch.vertices.size()) {
        return MS::kSuccess;
    }

    MVectorArray normalArray;
    MIntArray faceList;
    MIntArray vertexList;
    const int polygonCount = meshFn.numPolygons();
    const std::size_t faceCount = std::min(sourcePatch.faces.size(), static_cast<std::size_t>(polygonCount));
    for (std::size_t faceIndex = 0; faceIndex < faceCount; ++faceIndex) {
        MIntArray actualVertices;
        MStatus status = meshFn.getPolygonVertices(static_cast<int>(faceIndex), actualVertices);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        std::set<int> assignedVertices;
        for (std::size_t vertexIndex : sourcePatch.faces[faceIndex].vertices) {
            if (vertexIndex >= sourcePatch.vertexNormals.size()) {
                return MS::kFailure;
            }
            const int weldedVertexIndex = weldedVertexIndices[vertexIndex];
            bool belongsToFace = false;
            for (unsigned int corner = 0; corner < actualVertices.length(); ++corner) {
                if (actualVertices[corner] == weldedVertexIndex) {
                    belongsToFace = true;
                    break;
                }
            }
            if (!belongsToFace) {
                continue;
            }
            if (!assignedVertices.insert(weldedVertexIndex).second) {
                continue;
            }
            const bfx::Vec3 normal = bfx::normalized(sourcePatch.vertexNormals[vertexIndex]);
            normalArray.append(MVector(normal.x, normal.y, normal.z));
            faceList.append(static_cast<int>(faceIndex));
            vertexList.append(weldedVertexIndex);
        }
    }
    if (normalArray.length() == 0) {
        return MS::kSuccess;
    }
    return meshFn.setFaceVertexNormals(normalArray, faceList, vertexList, MSpace::kObject);
}

MStatus applySourcePatchUvs(MFnMesh& meshFn, const bfx::SourceMeshPatch& sourcePatch)
{
    if (sourcePatch.vertexUvs.size() != sourcePatch.vertices.size()) {
        return MS::kSuccess;
    }

    MFloatArray uValues;
    MFloatArray vValues;
    uValues.setLength(static_cast<unsigned int>(sourcePatch.vertexUvs.size()));
    vValues.setLength(static_cast<unsigned int>(sourcePatch.vertexUvs.size()));
    for (std::size_t i = 0; i < sourcePatch.vertexUvs.size(); ++i) {
        uValues.set(static_cast<float>(sourcePatch.vertexUvs[i].u), static_cast<unsigned int>(i));
        vValues.set(static_cast<float>(sourcePatch.vertexUvs[i].v), static_cast<unsigned int>(i));
    }

    MStatus status = meshFn.setUVs(uValues, vValues);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MIntArray uvCounts;
    MIntArray uvIds;
    for (const bfx::SourceMeshFace& face : sourcePatch.faces) {
        uvCounts.append(static_cast<int>(face.vertices.size()));
        for (std::size_t vertexIndex : face.vertices) {
            uvIds.append(static_cast<int>(vertexIndex));
        }
    }
    return meshFn.assignUVs(uvCounts, uvIds);
}

MStatus createSourcePatchDebugMesh(
    const bfx::SourceMeshPatch& sourcePatch,
    const bfx::SourceMeshCaps* sourceCaps,
    const std::vector<std::string>& shadingGroups,
    const bfx::Vec3& localOrigin,
    const MObject& pieceTransform,
    const MString& pieceName,
    bool sourcePatchVisuals,
    bool& combinedSourceCaps,
    bool& visualWatertight,
    MString& patchTransformName)
{
    patchTransformName = "";
    combinedSourceCaps = false;
    visualWatertight = false;
    if (sourcePatch.vertices.empty() || sourcePatch.faces.empty()) {
        return MS::kSuccess;
    }

    bfx::SourceMeshPatch visualPatch = sourcePatch;
    std::vector<int> combinedInteriorFaces;
    const bool hasNormals = visualPatch.vertexNormals.size() == visualPatch.vertices.size();
    const bool hasUvs = visualPatch.vertexUvs.size() == visualPatch.vertices.size();
    if (sourcePatchVisuals
        && sourceCaps
        && !sourceCaps->faces.empty()
        && sourceCaps->openChainCount == 0
        && sourceCaps->ambiguousLoopSetCount == 0
        && sourceCaps->holedLoopSetCount == 0
        && sourceCaps->nonManifoldVertexCount == 0) {
        for (const bfx::SourceMeshCapFace& cap : sourceCaps->faces) {
            if (cap.vertices.size() < 3) {
                continue;
            }
            bfx::SourceMeshFace face;
            face.vertices.reserve(cap.vertices.size());
            for (const bfx::Vec3& vertex : cap.vertices) {
                face.vertices.push_back(visualPatch.vertices.size());
                visualPatch.vertices.push_back(vertex);
                if (hasNormals) {
                    visualPatch.vertexNormals.push_back(cap.normal);
                }
                if (hasUvs) {
                    const bfx::Vec3 absNormal{
                        std::abs(cap.normal.x),
                        std::abs(cap.normal.y),
                        std::abs(cap.normal.z),
                    };
                    if (absNormal.x >= absNormal.y && absNormal.x >= absNormal.z) {
                        visualPatch.vertexUvs.push_back({vertex.y, vertex.z});
                    } else if (absNormal.y >= absNormal.z) {
                        visualPatch.vertexUvs.push_back({vertex.x, vertex.z});
                    } else {
                        visualPatch.vertexUvs.push_back({vertex.x, vertex.y});
                    }
                }
            }
            combinedInteriorFaces.push_back(static_cast<int>(visualPatch.faces.size()));
            visualPatch.faces.push_back(std::move(face));
        }
        combinedSourceCaps = !combinedInteriorFaces.empty();
    }

    MStatus status;
    MPointArray points;
    MIntArray faceCounts;
    MIntArray faceConnects;
    std::vector<int> weldedVertexIndices(visualPatch.vertices.size(), -1);
    std::map<std::tuple<std::int64_t, std::int64_t, std::int64_t>, int> weldedVertices;
    constexpr double kVisualWeldEpsilon = 1.0e-6;
    constexpr double kVisualWeldScale = 1.0 / kVisualWeldEpsilon;
    for (std::size_t vertexIndex = 0; vertexIndex < visualPatch.vertices.size(); ++vertexIndex) {
        const bfx::Vec3& vertex = visualPatch.vertices[vertexIndex];
        if (!combinedSourceCaps) {
            weldedVertexIndices[vertexIndex] = static_cast<int>(points.length());
            points.append(vertex.x - localOrigin.x, vertex.y - localOrigin.y, vertex.z - localOrigin.z);
            continue;
        }
        const auto key = std::make_tuple(
            static_cast<std::int64_t>(std::llround(vertex.x * kVisualWeldScale)),
            static_cast<std::int64_t>(std::llround(vertex.y * kVisualWeldScale)),
            static_cast<std::int64_t>(std::llround(vertex.z * kVisualWeldScale)));
        const auto found = weldedVertices.find(key);
        if (found != weldedVertices.end()) {
            weldedVertexIndices[vertexIndex] = found->second;
            continue;
        }
        const int weldedIndex = static_cast<int>(points.length());
        weldedVertices.emplace(key, weldedIndex);
        weldedVertexIndices[vertexIndex] = weldedIndex;
        points.append(vertex.x - localOrigin.x, vertex.y - localOrigin.y, vertex.z - localOrigin.z);
    }
    const std::set<int> requestedInteriorFaces(
        combinedInteriorFaces.begin(),
        combinedInteriorFaces.end());
    combinedInteriorFaces.clear();
    for (std::size_t sourceFaceIndex = 0; sourceFaceIndex < visualPatch.faces.size(); ++sourceFaceIndex) {
        const bfx::SourceMeshFace& face = visualPatch.faces[sourceFaceIndex];
        if (face.vertices.size() < 3) {
            continue;
        }
        std::vector<int> weldedFace;
        weldedFace.reserve(face.vertices.size());
        for (std::size_t vertexIndex : face.vertices) {
            if (vertexIndex >= weldedVertexIndices.size()) {
                return MS::kFailure;
            }
            const int weldedIndex = weldedVertexIndices[vertexIndex];
            if (weldedFace.empty() || weldedFace.back() != weldedIndex) {
                weldedFace.push_back(weldedIndex);
            }
        }
        if (weldedFace.size() > 1 && weldedFace.front() == weldedFace.back()) {
            weldedFace.pop_back();
        }
        const std::set<int> uniqueFaceVertices(weldedFace.begin(), weldedFace.end());
        if (weldedFace.size() < 3 || uniqueFaceVertices.size() < 3) {
            continue;
        }
        if (requestedInteriorFaces.count(static_cast<int>(sourceFaceIndex)) > 0) {
            combinedInteriorFaces.push_back(static_cast<int>(faceCounts.length()));
        }
        faceCounts.append(static_cast<int>(weldedFace.size()));
        for (int weldedIndex : weldedFace) {
            faceConnects.append(weldedIndex);
        }
    }
    if (faceCounts.length() == 0) {
        return MS::kSuccess;
    }

    MDagModifier dag;
    const MObject patchTransform = dag.createNode("transform", pieceTransform, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = dag.doIt();
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDagNode transformFn(patchTransform, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MString patchName = pieceName;
    patchName += "SourcePatch#";
    patchTransformName = transformFn.setName(patchName, false, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(patchTransform, "bfxSourcePatchDebugMesh", "bfxSpdm", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(patchTransform, "bfxSourcePatchVisualMesh", "bfxSpvm", sourcePatchVisuals ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(patchTransform, "bfxCombinedVisualMesh", "bfxCvm", combinedSourceCaps ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        patchTransform,
        "bfxVisualInputVertexCount",
        "bfxVivc",
        static_cast<int>(visualPatch.vertices.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        patchTransform,
        "bfxVisualWeldedVertexCount",
        "bfxVwvc",
        static_cast<int>(points.length()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(patchTransform, "bfxSourcePatchClipped", "bfxSpcl", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(patchTransform, "bfxSourcePatchClipMode", "bfxSpcm", "convex");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        patchTransform,
        "bfxSourcePatchVertexCount",
        "bfxSpvc",
        static_cast<int>(sourcePatch.vertices.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        patchTransform,
        "bfxSourcePatchFaceCount",
        "bfxSpfc",
        static_cast<int>(sourcePatch.faces.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        patchTransform,
        "bfxSourcePatchMaterialCount",
        "bfxSpmc",
        static_cast<int>(sourcePatch.uniqueMaterialCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        patchTransform,
        "bfxSourcePatchNormalCount",
        "bfxSpnc",
        static_cast<int>(sourcePatch.vertexNormals.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        patchTransform,
        "bfxSourcePatchUvCount",
        "bfxSpuv",
        static_cast<int>(sourcePatch.vertexUvs.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(
        patchTransform,
        "bfxSourcePatchArea",
        "bfxSpa",
        sourcePatch.surfaceArea);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        patchTransform,
        "bfxSourceCapFaceCount",
        "bfxScfc",
        static_cast<int>(combinedInteriorFaces.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(
        patchTransform,
        "bfxInteriorFaces",
        "bfxIfs",
        joinFaceIndices(combinedInteriorFaces));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(
        patchTransform,
        "bfxSourcePatchFaces",
        "bfxSpfs",
        joinFaceIndices(sourcePatch.sourceFaceIndices));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(
        patchTransform,
        "bfxSourcePatchFaceMaterialIndices",
        "bfxSpmi",
        joinFaceIndices(sourcePatch.faceShadingGroups));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addMessageAttribute(patchTransform, "bfxSourcePatchOwner", "bfxSpo");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addMessageAttribute(pieceTransform, "bfxSourcePatchDebugMeshLink", "bfxSpdl");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = connectMessageToMessage(patchTransform, "message", pieceTransform, "bfxSourcePatchDebugMeshLink");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = connectMessageToMessage(pieceTransform, "message", patchTransform, "bfxSourcePatchOwner");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    if (combinedSourceCaps) {
        status = addIntAttribute(patchTransform, "bfxInteriorVisualMesh", "bfxIvm", 1);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = addIntAttribute(patchTransform, "bfxSourceDerivedCaps", "bfxSdc", 1);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = addIntAttribute(
            patchTransform,
            "bfxInteriorVisualFaceCount",
            "bfxIvfc",
            static_cast<int>(combinedInteriorFaces.size()));
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = addMessageAttribute(patchTransform, "bfxInteriorVisualOwner", "bfxIvo");
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = addMessageAttribute(pieceTransform, "bfxInteriorVisualMeshLink", "bfxIvml");
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = connectMessageToMessage(patchTransform, "message", pieceTransform, "bfxInteriorVisualMeshLink");
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = connectMessageToMessage(pieceTransform, "message", patchTransform, "bfxInteriorVisualOwner");
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }

    MFnMesh meshFn;
    MObject mesh = meshFn.create(
        points.length(),
        faceCounts.length(),
        points,
        faceCounts,
        faceConnects,
        patchTransform,
        &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    if (combinedSourceCaps) {
        status = MS::kSuccess;
    } else {
        status = applySourcePatchNormals(meshFn, visualPatch, weldedVertexIndices);
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }
    status = addIntAttribute(
        patchTransform,
        "bfxVisualSourceNormalsApplied",
        "bfxVsna",
        combinedSourceCaps ? 0 : 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    if (!combinedSourceCaps) {
        status = applySourcePatchUvs(meshFn, visualPatch);
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }

    MFnDagNode meshDag(mesh, &status);
    if (status) {
        MString shapeName = patchTransformName;
        shapeName += "Shape";
        meshDag.setName(shapeName, false, &status);
    }

    int boundaryEdgeCount = 0;
    MItMeshEdge edgeIt(mesh, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    const std::set<int> combinedInteriorFaceSet(
        combinedInteriorFaces.begin(),
        combinedInteriorFaces.end());
    for (; !edgeIt.isDone(); edgeIt.next()) {
        if (combinedSourceCaps) {
            MIntArray connectedFaces;
            edgeIt.getConnectedFaces(connectedFaces, &status);
            CHECK_MSTATUS_AND_RETURN_IT(status);
            bool touchesInterior = false;
            for (unsigned int faceIndex = 0; faceIndex < connectedFaces.length(); ++faceIndex) {
                if (combinedInteriorFaceSet.count(connectedFaces[faceIndex]) > 0) {
                    touchesInterior = true;
                    break;
                }
            }
            status = edgeIt.setSmoothing(!touchesInterior);
            CHECK_MSTATUS_AND_RETURN_IT(status);
        }
        if (edgeIt.onBoundary(&status)) {
            ++boundaryEdgeCount;
        }
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }
    if (combinedSourceCaps) {
        status = meshFn.cleanupEdgeSmoothing();
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }
    status = addIntAttribute(patchTransform, "bfxVisualBoundaryEdgeCount", "bfxVbec", boundaryEdgeCount);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        patchTransform,
        "bfxVisualWatertight",
        "bfxVwt",
        combinedSourceCaps && boundaryEdgeCount == 0 ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    visualWatertight = combinedSourceCaps && boundaryEdgeCount == 0;

    return assignSourcePatchDebugMaterials(patchTransformName, sourcePatch, shadingGroups);
}

MStatus createInteriorVisualMesh(
    const MPointArray& sourcePoints,
    const MIntArray& sourceFaceCounts,
    const MIntArray& sourceFaceConnects,
    const std::vector<int>& interiorFaces,
    const MObject& pieceTransform,
    const MString& pieceName,
    MString& interiorTransformName)
{
    interiorTransformName = "";
    if (interiorFaces.empty()) {
        return MS::kSuccess;
    }

    std::vector<unsigned int> faceOffsets;
    faceOffsets.reserve(sourceFaceCounts.length());
    unsigned int cursor = 0;
    for (unsigned int faceIndex = 0; faceIndex < sourceFaceCounts.length(); ++faceIndex) {
        faceOffsets.push_back(cursor);
        cursor += static_cast<unsigned int>(sourceFaceCounts[faceIndex]);
    }

    MPointArray points;
    MIntArray faceCounts;
    MIntArray faceConnects;
    for (int sourceFaceIndex : interiorFaces) {
        if (sourceFaceIndex < 0 || static_cast<unsigned int>(sourceFaceIndex) >= sourceFaceCounts.length()) {
            continue;
        }

        const int count = sourceFaceCounts[static_cast<unsigned int>(sourceFaceIndex)];
        if (count < 3) {
            continue;
        }
        const unsigned int offset = faceOffsets[static_cast<unsigned int>(sourceFaceIndex)];
        faceCounts.append(count);
        for (int corner = 0; corner < count; ++corner) {
            const int sourceVertexIndex = sourceFaceConnects[offset + static_cast<unsigned int>(corner)];
            if (sourceVertexIndex < 0 || static_cast<unsigned int>(sourceVertexIndex) >= sourcePoints.length()) {
                return MS::kFailure;
            }
            faceConnects.append(static_cast<int>(points.length()));
            points.append(sourcePoints[static_cast<unsigned int>(sourceVertexIndex)]);
        }
    }

    if (points.length() == 0 || faceCounts.length() == 0) {
        return MS::kSuccess;
    }

    MStatus status;
    MDagModifier dag;
    const MObject interiorTransform = dag.createNode("transform", pieceTransform, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = dag.doIt();
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDagNode transformFn(interiorTransform, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MString interiorName = pieceName;
    interiorName += "InteriorVisual#";
    interiorTransformName = transformFn.setName(interiorName, false, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(interiorTransform, "bfxInteriorVisualMesh", "bfxIvm", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        interiorTransform,
        "bfxInteriorVisualFaceCount",
        "bfxIvfc",
        static_cast<int>(faceCounts.length()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addMessageAttribute(interiorTransform, "bfxInteriorVisualOwner", "bfxIvo");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addMessageAttribute(pieceTransform, "bfxInteriorVisualMeshLink", "bfxIvml");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = connectMessageToMessage(interiorTransform, "message", pieceTransform, "bfxInteriorVisualMeshLink");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = connectMessageToMessage(pieceTransform, "message", interiorTransform, "bfxInteriorVisualOwner");
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnMesh meshFn;
    const MObject mesh = meshFn.create(
        points.length(),
        faceCounts.length(),
        points,
        faceCounts,
        faceConnects,
        interiorTransform,
        &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = setAllEdgesHard(meshFn);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDagNode meshDag(mesh, &status);
    if (status) {
        MString shapeName = interiorTransformName;
        shapeName += "Shape";
        meshDag.setName(shapeName, false, &status);
    }

    return MS::kSuccess;
}

MStatus createSourceCapVisualMesh(
    const bfx::SourceMeshCaps& caps,
    const bfx::Vec3& localOrigin,
    const MObject& pieceTransform,
    const MString& pieceName,
    MString& interiorTransformName)
{
    interiorTransformName = "";
    if (caps.faces.empty()) {
        return MS::kSuccess;
    }

    MPointArray points;
    MIntArray faceCounts;
    MIntArray faceConnects;
    for (const bfx::SourceMeshCapFace& cap : caps.faces) {
        if (cap.vertices.size() < 3) {
            continue;
        }
        faceCounts.append(static_cast<int>(cap.vertices.size()));
        for (const bfx::Vec3& vertex : cap.vertices) {
            faceConnects.append(static_cast<int>(points.length()));
            points.append(
                vertex.x - localOrigin.x,
                vertex.y - localOrigin.y,
                vertex.z - localOrigin.z);
        }
    }
    if (points.length() == 0 || faceCounts.length() == 0) {
        return MS::kSuccess;
    }

    MStatus status;
    MDagModifier dag;
    const MObject interiorTransform = dag.createNode("transform", pieceTransform, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = dag.doIt();
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDagNode transformFn(interiorTransform, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MString interiorName = pieceName;
    interiorName += "SourceCapVisual#";
    interiorTransformName = transformFn.setName(interiorName, false, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(interiorTransform, "bfxInteriorVisualMesh", "bfxIvm", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(interiorTransform, "bfxSourceDerivedCaps", "bfxSdc", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        interiorTransform,
        "bfxInteriorVisualFaceCount",
        "bfxIvfc",
        static_cast<int>(faceCounts.length()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(interiorTransform, "bfxSourceCapArea", "bfxSca", caps.surfaceArea);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        interiorTransform,
        "bfxSourceCapOpenChainCount",
        "bfxScoc",
        static_cast<int>(caps.openChainCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addMessageAttribute(interiorTransform, "bfxInteriorVisualOwner", "bfxIvo");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addMessageAttribute(pieceTransform, "bfxInteriorVisualMeshLink", "bfxIvml");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = connectMessageToMessage(interiorTransform, "message", pieceTransform, "bfxInteriorVisualMeshLink");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = connectMessageToMessage(pieceTransform, "message", interiorTransform, "bfxInteriorVisualOwner");
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnMesh meshFn;
    const MObject mesh = meshFn.create(
        points.length(),
        faceCounts.length(),
        points,
        faceCounts,
        faceConnects,
        interiorTransform,
        &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = setAllEdgesHard(meshFn);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDagNode meshDag(mesh, &status);
    if (status) {
        MString shapeName = interiorTransformName;
        shapeName += "Shape";
        meshDag.setName(shapeName, false, &status);
    }
    return MS::kSuccess;
}

MStatus createCompoundMesh(
    int pieceId,
    const bfx::Compound& compound,
    const std::unordered_map<bfx::Id, const bfx::ConvexProxy*>& proxyById,
    const bfx::Vec3& explodeOffset,
    const MObject& parent,
    const MString& namePrefix,
    const MString& sourceAssetName,
    const MString& sourceObjectName,
    const bfx::SourceMeshSnapshot* sourceSnapshot,
    bool createSourcePatches,
    bool sourcePatchVisuals,
    MString& createdName,
    double& createdVolume,
    int& createdSourcePatchCount,
    double& createdSourcePatchArea)
{
    MStatus status;

    MPointArray points;
    MIntArray faceCounts;
    MIntArray faceConnects;
    std::vector<int> exteriorFaces;
    std::vector<int> interiorFaces;
    int internalContactFaceCount = 0;
    int repairedProxyCount = 0;

    std::vector<const bfx::ConvexProxy*> compoundProxies;
    compoundProxies.reserve(compound.convexIds.size());
    for (bfx::Id proxyId : compound.convexIds) {
        const auto found = proxyById.find(proxyId);
        if (found == proxyById.end()) {
            continue;
        }
        compoundProxies.push_back(found->second);
    }

    for (const bfx::ConvexProxy* proxy : compoundProxies) {
        if (!proxy) {
            continue;
        }
        appendPolyhedron(
            *proxy,
            compoundProxies,
            compound.centroid,
            compound.patternGroupId == 0 && compoundProxies.size() > 1,
            points,
            faceCounts,
            faceConnects,
            exteriorFaces,
            interiorFaces,
            internalContactFaceCount,
            repairedProxyCount);
    }
    std::vector<bfx::Bounds> compoundProxyBounds;
    std::vector<bfx::ConvexPolyhedron> compoundProxyShapes;
    compoundProxyBounds.reserve(compoundProxies.size());
    compoundProxyShapes.reserve(compoundProxies.size());
    for (const bfx::ConvexProxy* proxy : compoundProxies) {
        if (proxy) {
            compoundProxyBounds.push_back(proxy->bounds);
            compoundProxyShapes.push_back(proxy->shape);
        }
    }
    const bfx::SourceFaceOwnership sourceOwnership =
        sourceSnapshot ? bfx::mapSourceFacesToBounds(*sourceSnapshot, compoundProxyBounds) : bfx::SourceFaceOwnership{};
    const bfx::SourceMeshShardSurface sourceSurface =
        sourceSnapshot
        ? bfx::extractSourceMeshShardSurface(*sourceSnapshot, compoundProxyShapes)
        : bfx::SourceMeshShardSurface{};
    const bfx::SourceMeshPatch& sourcePatch = sourceSurface.exterior;
    const bfx::SourceMeshCaps& sourceCaps = sourceSurface.caps;
    createdSourcePatchCount = sourcePatch.faces.empty() ? 0 : 1;
    createdSourcePatchArea = sourcePatch.surfaceArea;

    if (points.length() == 0 || faceCounts.length() == 0) {
        return MS::kFailure;
    }

    MDagModifier dag;
    const MObject transform = dag.createNode("transform", parent, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = dag.doIt();
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDagNode transformFn(transform, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    createdName = transformFn.setName(namePrefix, false, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnTransform pieceTransform(transform, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = pieceTransform.setTranslation(
        MVector(
            compound.centroid.x + explodeOffset.x,
            compound.centroid.y + explodeOffset.y,
            compound.centroid.z + explodeOffset.z),
        MSpace::kTransform);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(transform, "bfxPieceId", "bfxPid", pieceId);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxCompoundId", "bfxCid", static_cast<int>(compound.id));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxPatternGroupId",
        "bfxPgid",
        static_cast<int>(compound.patternGroupId));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxConvexCount", "bfxCvx", static_cast<int>(compound.convexIds.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    createdVolume = compoundVolume(compound, proxyById);
    status = addDoubleAttribute(transform, "bfxVolume", "bfxVol", createdVolume);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxExteriorFaceCount", "bfxEfc", static_cast<int>(exteriorFaces.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxInteriorFaceCount", "bfxIfc", static_cast<int>(interiorFaces.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxHiddenInternalFaceCount", "bfxHif", 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxInternalContactFaceCount",
        "bfxIcfc",
        internalContactFaceCount);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxRepairedOpenProxyCount",
        "bfxRopc",
        repairedProxyCount);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxExteriorFaces", "bfxEfs", joinFaceIndices(exteriorFaces));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxInteriorFaces", "bfxIfs", joinFaceIndices(interiorFaces));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxSourceAsset", "bfxSas", sourceAssetName);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxSourceObject", "bfxSob", sourceObjectName);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxSourceSnapshotUsed", "bfxSsu", sourceSnapshot ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxSourceFaceCount", "bfxSfct", static_cast<int>(sourceOwnership.faceIndices.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxSourceFaces", "bfxSfs", joinFaceIndices(sourceOwnership.faceIndices));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourceMaterialCount",
        "bfxSmc",
        static_cast<int>(sourceOwnership.uniqueMaterialCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(
        transform,
        "bfxSourceFaceMaterialIndices",
        "bfxSfmi",
        joinFaceIndices(sourceOwnership.materialIndices));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourcePatchVertexCount",
        "bfxSpvc",
        static_cast<int>(sourcePatch.vertices.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourcePatchFaceCount",
        "bfxSpfc",
        static_cast<int>(sourcePatch.faces.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourcePatchMaterialCount",
        "bfxSpmc",
        static_cast<int>(sourcePatch.uniqueMaterialCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourcePatchNormalCount",
        "bfxSpnc",
        static_cast<int>(sourcePatch.vertexNormals.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourcePatchUvCount",
        "bfxSpuv",
        static_cast<int>(sourcePatch.vertexUvs.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(
        transform,
        "bfxSourcePatchArea",
        "bfxSpa",
        sourcePatch.surfaceArea);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourcePatchClipped",
        "bfxSpcl",
        sourcePatch.faces.empty() ? 0 : 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxSourcePatchClipMode", "bfxSpcm", "convex");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourceCapFaceCount",
        "bfxScfc",
        static_cast<int>(sourceCaps.faces.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(transform, "bfxSourceCapArea", "bfxSca", sourceCaps.surfaceArea);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourceCapOpenChainCount",
        "bfxScoc",
        static_cast<int>(sourceCaps.openChainCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourceCapAmbiguousLoopSetCount",
        "bfxScal",
        static_cast<int>(sourceCaps.ambiguousLoopSetCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourceCapHoledLoopSetCount",
        "bfxSchl",
        static_cast<int>(sourceCaps.holedLoopSetCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourceCapNonManifoldVertexCount",
        "bfxScnm",
        static_cast<int>(sourceCaps.nonManifoldVertexCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourceCapOmittedSiblingFaceCount",
        "bfxScos",
        static_cast<int>(sourceCaps.omittedSiblingFaceCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(
        transform,
        "bfxSourcePatchFaces",
        "bfxSpfs",
        joinFaceIndices(sourcePatch.sourceFaceIndices));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(
        transform,
        "bfxSourcePatchFaceMaterialIndices",
        "bfxSpmi",
        joinFaceIndices(sourcePatch.faceShadingGroups));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MString sourcePatchDebugMeshName;
    bool combinedSourceCaps = false;
    bool sourceVisualWatertight = false;
    if (createSourcePatches) {
        status = createSourcePatchDebugMesh(
            sourcePatch,
            &sourceCaps,
            sourceSnapshot ? sourceSnapshot->shadingGroups : std::vector<std::string>{},
            compound.centroid,
            transform,
            createdName,
            sourcePatchVisuals,
            combinedSourceCaps,
            sourceVisualWatertight,
            sourcePatchDebugMeshName);
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }
    const bool isRemainderCompound = compound.patternGroupId == 0;
    if (isRemainderCompound) {
        exteriorFaces.insert(exteriorFaces.end(), interiorFaces.begin(), interiorFaces.end());
        interiorFaces.clear();
        MFnDependencyNode pieceNode(transform, &status);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxExteriorFaceCount", true).setInt(
            static_cast<int>(exteriorFaces.size()));
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxInteriorFaceCount", true).setInt(0);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxExteriorFaces", true).setString(
            joinFaceIndices(exteriorFaces));
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxInteriorFaces", true).setString("");
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }
    const bool useSourceVisuals = sourcePatchVisuals
        && !isRemainderCompound
        && compound.convexIds.size() == 1
        && sourcePatchDebugMeshName.length() > 0
        && combinedSourceCaps
        && sourceVisualWatertight
        // A topologically closed mesh can still be only a microscopic clipped
        // patch when decomposition planes are numerically ill-conditioned.
        // Never hide the complete proxy unless the source-derived surface has
        // area commensurate with the piece volume.
        && (sourcePatch.surfaceArea + sourceCaps.surfaceArea)
            > std::pow(std::max(createdVolume, 1.0e-18), 2.0 / 3.0) * 1.0e-3;
    status = addIntAttribute(
        transform,
        "bfxSourceVisualCoverageValid",
        "bfxSvcv",
        useSourceVisuals ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    if (sourcePatchDebugMeshName.length() > 0 && !useSourceVisuals) {
        MSelectionList patchSelection;
        MObject patchObject;
        if (patchSelection.add(sourcePatchDebugMeshName) == MS::kSuccess
            && patchSelection.getDependNode(0, patchObject) == MS::kSuccess) {
            MFnDependencyNode patchNode(patchObject, &status);
            CHECK_MSTATUS_AND_RETURN_IT(status);
            status = patchNode.findPlug("visibility", true).setBool(false);
            CHECK_MSTATUS_AND_RETURN_IT(status);
            status = patchNode.findPlug("bfxSourcePatchVisualMesh", true).setInt(0);
            CHECK_MSTATUS_AND_RETURN_IT(status);
        }
    }
    status = addIntAttribute(
        transform,
        "bfxSourcePatchDebugEnabled",
        "bfxSpde",
        sourcePatchDebugMeshName.length() > 0 ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(
        transform,
        "bfxSourcePatchDebugMesh",
        "bfxSpd",
        sourcePatchDebugMeshName);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MString interiorVisualMeshName;
    if (useSourceVisuals) {
        interiorVisualMeshName = sourcePatchDebugMeshName;
    }
    status = addIntAttribute(
        transform,
        "bfxInteriorVisualEnabled",
        "bfxIve",
        interiorVisualMeshName.length() > 0 ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(
        transform,
        "bfxInteriorVisualMesh",
        "bfxIvmn",
        interiorVisualMeshName);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MString interiorVisualMode = "none";
    if (useSourceVisuals) {
        interiorVisualMode = "combinedSourceCaps";
    } else if (sourcePatchVisuals) {
        interiorVisualMode = "closedProxyFallback";
    }
    status = addStringAttribute(transform, "bfxInteriorVisualMode", "bfxIvmode", interiorVisualMode);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxSourcePatchVisuals",
        "bfxSpv",
        useSourceVisuals ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnMesh meshFn;
    MObject mesh = meshFn.create(
        points.length(),
        faceCounts.length(),
        points,
        faceCounts,
        faceConnects,
        transform,
        &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = setAllEdgesHard(meshFn);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxHardEdges", "bfxHe", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    int createdEdgeCount = meshFn.numEdges(&status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxEdgeCount", "bfxEc", createdEdgeCount);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    int proxyBoundaryEdgeCount = 0;
    MItMeshEdge proxyEdgeIt(mesh, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    for (; !proxyEdgeIt.isDone(); proxyEdgeIt.next()) {
        if (proxyEdgeIt.onBoundary(&status)) {
            ++proxyBoundaryEdgeCount;
        }
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }
    if (proxyBoundaryEdgeCount > 0) {
        MPointArray repairPoints;
        MIntArray repairFaceCounts;
        MIntArray repairFaceConnects;
        std::vector<int> repairedExteriorFaces;
        std::vector<int> repairedInteriorFaces;
        const std::set<int> originalExteriorFaces(exteriorFaces.begin(), exteriorFaces.end());
        MPoint center;
        for (unsigned int pointIndex = 0; pointIndex < points.length(); ++pointIndex) {
            center += points[pointIndex];
        }
        center = center / static_cast<double>(points.length());
        unsigned int connectOffset = 0;
        for (unsigned int faceIndex = 0; faceIndex < faceCounts.length(); ++faceIndex) {
            const int faceVertexCount = faceCounts[faceIndex];
            if (faceVertexCount < 3) {
                connectOffset += static_cast<unsigned int>(std::max(faceVertexCount, 0));
                continue;
            }
            const int firstIndex = faceConnects[connectOffset];
            for (int corner = 1; corner + 1 < faceVertexCount; ++corner) {
                const int secondIndex = faceConnects[connectOffset + corner];
                const int thirdIndex = faceConnects[connectOffset + corner + 1];
                if (firstIndex < 0 || secondIndex < 0 || thirdIndex < 0
                    || static_cast<unsigned int>(firstIndex) >= points.length()
                    || static_cast<unsigned int>(secondIndex) >= points.length()
                    || static_cast<unsigned int>(thirdIndex) >= points.length()) {
                    continue;
                }
                const MPoint& a = points[static_cast<unsigned int>(firstIndex)];
                const MPoint& b = points[static_cast<unsigned int>(secondIndex)];
                const MPoint& c = points[static_cast<unsigned int>(thirdIndex)];
                const MVector normal = (b - a) ^ (c - a);
                if (normal.length() <= 1.0e-12
                    || std::abs(normal * (center - a)) <= 1.0e-14) {
                    continue;
                }
                const int start = static_cast<int>(repairPoints.length());
                repairPoints.append(a);
                repairPoints.append(b);
                repairPoints.append(c);
                repairPoints.append(center);
                const int tetraFaces[4][3] = {
                    {0, 1, 2},
                    {0, 3, 1},
                    {1, 3, 2},
                    {2, 3, 0},
                };
                for (int tetraFace = 0; tetraFace < 4; ++tetraFace) {
                    const int outputFace = static_cast<int>(repairFaceCounts.length());
                    repairFaceCounts.append(3);
                    for (int tetraCorner = 0; tetraCorner < 3; ++tetraCorner) {
                        repairFaceConnects.append(start + tetraFaces[tetraFace][tetraCorner]);
                    }
                    if (tetraFace == 0
                        && originalExteriorFaces.count(static_cast<int>(faceIndex)) > 0) {
                        repairedExteriorFaces.push_back(outputFace);
                    } else {
                        repairedInteriorFaces.push_back(outputFace);
                    }
                }
            }
            connectOffset += static_cast<unsigned int>(faceVertexCount);
        }
        if (repairFaceCounts.length() == 0) {
            return MS::kFailure;
        }
        status = MGlobal::deleteNode(mesh);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        MFnMesh repairedMeshFn;
        mesh = repairedMeshFn.create(
            repairPoints.length(),
            repairFaceCounts.length(),
            repairPoints,
            repairFaceCounts,
            repairFaceConnects,
            transform,
            &status);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        meshFn.setObject(mesh);
        status = setAllEdgesHard(meshFn);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        createdEdgeCount = meshFn.numEdges(&status);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        proxyBoundaryEdgeCount = 0;
        MItMeshEdge repairedEdgeIt(mesh, &status);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        for (; !repairedEdgeIt.isDone(); repairedEdgeIt.next()) {
            if (repairedEdgeIt.onBoundary(&status)) {
                ++proxyBoundaryEdgeCount;
            }
            CHECK_MSTATUS_AND_RETURN_IT(status);
        }
        ++repairedProxyCount;

        exteriorFaces = std::move(repairedExteriorFaces);
        interiorFaces = std::move(repairedInteriorFaces);
        MFnDependencyNode pieceNode(transform, &status);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxEdgeCount", true).setInt(createdEdgeCount);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxExteriorFaceCount", true).setInt(
            static_cast<int>(exteriorFaces.size()));
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxExteriorFaces", true).setString(
            joinFaceIndices(exteriorFaces));
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxInteriorFaceCount", true).setInt(
            static_cast<int>(interiorFaces.size()));
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxInteriorFaces", true).setString(
            joinFaceIndices(interiorFaces));
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxRepairedOpenProxyCount", true).setInt(
            repairedProxyCount);
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }
    if (isRemainderCompound) {
        exteriorFaces.clear();
        interiorFaces.clear();
        const int polygonCount = meshFn.numPolygons(&status);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        for (int faceIndex = 0; faceIndex < polygonCount; ++faceIndex) {
            exteriorFaces.push_back(faceIndex);
        }
        MFnDependencyNode pieceNode(transform, &status);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxExteriorFaceCount", true).setInt(polygonCount);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxInteriorFaceCount", true).setInt(0);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxExteriorFaces", true).setString(
            joinFaceIndices(exteriorFaces));
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = pieceNode.findPlug("bfxInteriorFaces", true).setString("");
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }
    status = addIntAttribute(
        transform,
        "bfxProxyBoundaryEdgeCount",
        "bfxPbec",
        proxyBoundaryEdgeCount);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxProxyWatertight",
        "bfxPwt",
        proxyBoundaryEdgeCount == 0 ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(
        transform,
        "bfxVisibleMeshWatertight",
        "bfxVmwt",
        useSourceVisuals ? 1 : (proxyBoundaryEdgeCount == 0 ? 1 : 0));
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDagNode meshDag(mesh, &status);
    if (status) {
        MString shapeName = createdName;
        shapeName += "Shape";
        meshDag.setName(shapeName, false, &status);
    }
    if (useSourceVisuals) {
        MFnDependencyNode meshDep(mesh, &status);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        MPlug visibilityPlug = meshDep.findPlug("visibility", true, &status);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = visibilityPlug.setBool(false);
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }
    status = addIntAttribute(
        transform,
        "bfxProxyShapeHiddenForSourcePatchVisuals",
        "bfxPsHv",
        useSourceVisuals ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    return MS::kSuccess;
}

MStatus createPersistentSolidMesh(
    int pieceId,
    bfx::Id groupId,
    const bfx::VisualSolid& solid,
    std::uint32_t sourceOriginalId,
    const bfx::Vec3& explodeOffset,
    const MObject& parent,
    const MString& sourceAssetName,
    const MString& sourceObjectName,
    MString& createdName,
    double& createdVolume)
{
    const bfx::SolidTriangleMesh mesh = solid.mesh();
    if (mesh.vertices.empty() || mesh.triangles.empty()) {
        return MS::kFailure;
    }

    bfx::Vec3 centroid;
    for (const bfx::Vec3& vertex : mesh.vertices) centroid += vertex;
    centroid = centroid / static_cast<double>(mesh.vertices.size());

    MPointArray points;
    points.setLength(static_cast<unsigned int>(mesh.vertices.size()));
    bfx::SolidTriangleMesh storedMesh = mesh;
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const bfx::Vec3 local = mesh.vertices[i] - centroid;
        points.set(MPoint(local.x, local.y, local.z), static_cast<unsigned int>(i));
        storedMesh.vertices[i] = local;
    }
    MIntArray faceCounts;
    MIntArray faceConnects;
    std::vector<int> exteriorFaces;
    std::vector<int> interiorFaces;
    for (std::size_t i = 0; i < mesh.triangles.size(); ++i) {
        faceCounts.append(3);
        faceConnects.append(static_cast<int>(mesh.triangles[i][0]));
        faceConnects.append(static_cast<int>(mesh.triangles[i][1]));
        faceConnects.append(static_cast<int>(mesh.triangles[i][2]));
        const std::uint32_t original = i < mesh.triangleOriginalIds.size()
            ? mesh.triangleOriginalIds[i]
            : 0;
        if (original == sourceOriginalId) exteriorFaces.push_back(static_cast<int>(i));
        else interiorFaces.push_back(static_cast<int>(i));
    }

    MStatus status;
    MDagModifier dag;
    const MObject transform = dag.createNode("transform", parent, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = dag.doIt();
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MFnDagNode transformFn(transform, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    createdName = transformFn.setName("bfxPiece#", false, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MFnTransform pieceTransform(transform, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = pieceTransform.setTranslation(
        MVector(
            centroid.x + explodeOffset.x,
            centroid.y + explodeOffset.y,
            centroid.z + explodeOffset.z),
        MSpace::kTransform);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnMesh meshFn;
    const MObject meshObject = meshFn.create(
        points.length(),
        faceCounts.length(),
        points,
        faceCounts,
        faceConnects,
        transform,
        &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = setAllEdgesHard(meshFn);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MFnDagNode meshDag(meshObject, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MString shapeName = createdName;
    shapeName += "Shape";
    meshDag.setName(shapeName, false, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    createdVolume = solid.volume();
    status = addIntAttribute(transform, "bfxPieceId", "bfxPid", pieceId);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxCompoundId", "bfxCid", pieceId);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxPatternGroupId", "bfxPgid", static_cast<int>(groupId));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxConvexCount", "bfxCvx", 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(transform, "bfxVolume", "bfxVol", createdVolume);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxExteriorFaceCount", "bfxEfc", static_cast<int>(exteriorFaces.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxInteriorFaceCount", "bfxIfc", static_cast<int>(interiorFaces.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxExteriorFaces", "bfxEfs", joinFaceIndices(exteriorFaces));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxInteriorFaces", "bfxIfs", joinFaceIndices(interiorFaces));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxSourceAsset", "bfxSas", sourceAssetName);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxSourceObject", "bfxSob", sourceObjectName);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxPersistentVisualSolid", "bfxPvs", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(
        transform,
        "bfxVisualSolidData",
        "bfxVsd",
        bfx::serializeSolidTriangleMesh(storedMesh).c_str());
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxVisibleMeshWatertight", "bfxVmwt", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxProxyWatertight", "bfxPwt", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxProxyBoundaryEdgeCount", "bfxPbec", 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxRepairedOpenProxyCount", "bfxRopc", 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxSourceVisualCoverageValid", "bfxSvcv", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxSourcePatchVisuals", "bfxSpv", 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxSourcePatchDebugMesh", "bfxSpd", "");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxSourcePatchDebugEnabled", "bfxSpde", 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(transform, "bfxSourcePatchArea", "bfxSpa", solid.surfaceArea());
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxSourcePatchFaceCount", "bfxSpfc", static_cast<int>(exteriorFaces.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxSourcePatchVertexCount", "bfxSpvc", static_cast<int>(mesh.vertices.size()));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxSourcePatchMaterialCount", "bfxSpmc", exteriorFaces.empty() ? 0 : 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxSourcePatchNormalCount", "bfxSpnc", 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxSourcePatchUvCount", "bfxSpuv", 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxSourcePatchClipMode", "bfxSpcm", "manifoldBoolean");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxSourcePatchClipped", "bfxSpcl", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxSourceSnapshotUsed", "bfxSsu", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxProxyShapeHiddenForSourcePatchVisuals", "bfxPsHv", 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(transform, "bfxInteriorVisualMode", "bfxIvmode", "manifoldBoolean");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxHardEdges", "bfxHe", 1);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(transform, "bfxEdgeCount", "bfxEc", meshFn.numEdges());
    CHECK_MSTATUS_AND_RETURN_IT(status);
    return MS::kSuccess;
}

MStatus createOutputGroup(
    MObject& groupObj,
    MString& groupName,
    const MMatrix* sourceWorldMatrix)
{
    MStatus status;
    MDagModifier dag;
    groupObj = dag.createNode("transform", MObject::kNullObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = dag.doIt();
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDagNode groupFn(groupObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    groupName = groupFn.setName("bfxFracture#", false, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    if (sourceWorldMatrix) {
        MFnTransform groupTransform(groupObj, &status);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = groupTransform.set(MTransformationMatrix(*sourceWorldMatrix));
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }

    return MS::kSuccess;
}

MStatus addFractureGroupAttributes(
    MObject groupObj,
    int patternIndex,
    int pieceCount,
    const bfx::Vec3& impactPositionWorld,
    const bfx::Vec3& impactPositionLocal,
    const bfx::Vec3& impactNormalWorld,
    const bfx::Vec3& impactNormalLocal,
    double impactRadius,
    bool objectSpace,
    int maxPieces,
    double explodeAmount,
    bool hideSource,
    const bfx::FractureStats& stats,
    bool rigidBodies,
    double density,
    int sourcePatchCount,
    double sourcePatchArea,
    const MString& sourceAssetName,
    const MString& sourceObjectName)
{
    MStatus status = addIntAttribute(groupObj, "bfxPatternIndex", "bfxPat", patternIndex);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(groupObj, "bfxPieceCount", "bfxPcs", pieceCount);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(groupObj, "bfxClipTests", "bfxClp", static_cast<int>(stats.clipTestCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(groupObj, "bfxBroadPhaseSkips", "bfxBps", static_cast<int>(stats.broadPhaseRejectCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(groupObj, "bfxExteriorPieces", "bfxExt", static_cast<int>(stats.exteriorPieceCount));
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxElapsedMs", "bfxMs", stats.elapsedMilliseconds);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactX", "bfxIx", impactPositionWorld.x);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactY", "bfxIy", impactPositionWorld.y);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactZ", "bfxIz", impactPositionWorld.z);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactLocalX", "bfxIlx", impactPositionLocal.x);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactLocalY", "bfxIly", impactPositionLocal.y);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactLocalZ", "bfxIlz", impactPositionLocal.z);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactNormalX", "bfxInx", impactNormalWorld.x);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactNormalY", "bfxIny", impactNormalWorld.y);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactNormalZ", "bfxInz", impactNormalWorld.z);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactNormalLocalX", "bfxInlx", impactNormalLocal.x);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactNormalLocalY", "bfxInly", impactNormalLocal.y);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactNormalLocalZ", "bfxInlz", impactNormalLocal.z);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxImpactRadius", "bfxIr", impactRadius);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(groupObj, "bfxCoordinateSpace", "bfxCsp", objectSpace ? "object" : "world");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(groupObj, "bfxMaxPieces", "bfxMp", maxPieces);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxExplode", "bfxExp", explodeAmount);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(groupObj, "bfxHideSource", "bfxHs", hideSource ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(groupObj, "bfxRigidBodies", "bfxRb", rigidBodies ? 1 : 0);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxDensity", "bfxDen", density);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addIntAttribute(groupObj, "bfxSourcePatchCount", "bfxSpc", sourcePatchCount);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addDoubleAttribute(groupObj, "bfxSourcePatchArea", "bfxSpa", sourcePatchArea);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(groupObj, "bfxSourceAsset", "bfxSas", sourceAssetName);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(groupObj, "bfxSourceObject", "bfxSob", sourceObjectName);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    return MS::kSuccess;
}

bfx::Vec3 cacheCentroid(const bfx::AssetCache& cache)
{
    bfx::Vec3 center;
    double totalVolume = 0.0;
    for (const bfx::ConvexProxy& proxy : cache.proxies) {
        const double signedVolume = proxy.ghost ? -proxy.volume : proxy.volume;
        center += proxy.centroid * signedVolume;
        totalVolume += signedVolume;
    }

    if (totalVolume != 0.0) {
        center = center / totalVolume;
    }
    return center;
}

bfx::Vec3 impactPositionFromFlags(const MArgDatabase& args, const bfx::Vec3& fallback)
{
    return {
        readDoubleFlag(args, kImpactXFlag, fallback.x),
        readDoubleFlag(args, kImpactYFlag, fallback.y),
        readDoubleFlag(args, kImpactZFlag, fallback.z),
    };
}

bfx::Vec3 transformedPoint(const bfx::Vec3& point, const MMatrix& matrix)
{
    const MPoint transformed = MPoint(point.x, point.y, point.z) * matrix;
    return {transformed.x, transformed.y, transformed.z};
}

bfx::Vec3 worldNormalToObjectNormal(const bfx::Vec3& normal, const MMatrix& sourceWorldMatrix)
{
    if (bfx::length(normal) <= 1.0e-12) {
        return {};
    }
    const MVector transformed = MVector(normal.x, normal.y, normal.z) * sourceWorldMatrix.transpose();
    return bfx::normalized({transformed.x, transformed.y, transformed.z});
}

std::array<double, 3> matrixAxisScales(const MMatrix& matrix)
{
    return {
        MVector(matrix[0][0], matrix[0][1], matrix[0][2]).length(),
        MVector(matrix[1][0], matrix[1][1], matrix[1][2]).length(),
        MVector(matrix[2][0], matrix[2][1], matrix[2][2]).length(),
    };
}

double worldDistanceToObjectDistance(double distance, const MMatrix& matrix, bool& nonUniformScale)
{
    if (distance < 0.0) {
        return distance;
    }

    const std::array<double, 3> scales = matrixAxisScales(matrix);
    const double minScale = std::max(std::min({scales[0], scales[1], scales[2]}), 1.0e-8);
    const double maxScale = std::max({scales[0], scales[1], scales[2]});
    nonUniformScale = maxScale - minScale > std::max(maxScale, 1.0) * 1.0e-5;
    // A world-space sphere becomes an ellipsoid under non-uniform scale. The
    // minimum axis gives a conservative local sphere that cannot miss an impact.
    return distance / minScale;
}

bool hasImpactPositionFlag(const MArgDatabase& args)
{
    return args.isFlagSet(kImpactXFlag) || args.isFlagSet(kImpactYFlag) || args.isFlagSet(kImpactZFlag);
}

bool hasImpactNormalFlag(const MArgDatabase& args)
{
    return args.isFlagSet(kNormalXFlag) || args.isFlagSet(kNormalYFlag) || args.isFlagSet(kNormalZFlag);
}

bfx::Vec3 impactNormalFromFlags(const MArgDatabase& args)
{
    if (!hasImpactNormalFlag(args)) {
        return {};
    }
    return bfx::normalized({
        readDoubleFlag(args, kNormalXFlag, 0.0),
        readDoubleFlag(args, kNormalYFlag, 0.0),
        readDoubleFlag(args, kNormalZFlag, 1.0),
    });
}

bool readStringPlugIfPresent(MObject node, const char* plugName, std::string& value)
{
    MStatus status;
    MFnDependencyNode depNode(node, &status);
    if (!status) {
        return false;
    }
    MPlug plug = depNode.findPlug(plugName, true, &status);
    if (!status) {
        return false;
    }
    value = plug.asString().asChar();
    return true;
}

bfx::Vec3 explodeOffset(const bfx::Compound& compound, const bfx::Vec3& center, double amount)
{
    const bfx::Vec3 direction = compound.centroid - center;
    const double len = bfx::length(direction);
    if (len <= 1.0e-8 || amount == 0.0) {
        return {};
    }
    return direction / len * amount;
}

bfx::Vec3 visualSolidCentroid(const bfx::VisualSolid& solid)
{
    const bfx::SolidTriangleMesh mesh = solid.mesh();
    bfx::Vec3 result;
    for (const bfx::Vec3& vertex : mesh.vertices) result += vertex;
    return mesh.vertices.empty() ? result : result / static_cast<double>(mesh.vertices.size());
}

bfx::Vec3 visualSolidExplodeOffset(
    const bfx::VisualSolid& solid,
    const bfx::Vec3& center,
    double amount)
{
    const bfx::Vec3 direction = visualSolidCentroid(solid) - center;
    const double len = bfx::length(direction);
    return len <= 1.0e-8 || amount == 0.0 ? bfx::Vec3{} : direction / len * amount;
}

bool connectedSourceName(MObject assetObj, MString& sourceName)
{
    MStatus status;
    MPlug sourcePlug(assetObj, BfxAssetNode::aSourceMesh);
    MPlugArray connections;
    sourcePlug.connectedTo(connections, true, false, &status);
    if (!status || connections.length() == 0) {
        return false;
    }

    MFnDependencyNode sourceNode(connections[0].node(), &status);
    if (!status) {
        return false;
    }
    sourceName = sourceNode.name();
    return true;
}

bool connectedSourceVisibility(MObject assetObj, MString& sourceName, bool& visible)
{
    if (!connectedSourceName(assetObj, sourceName)) {
        return false;
    }

    MStatus status;
    MSelectionList selection;
    if (selection.add(sourceName) != MS::kSuccess) {
        return false;
    }
    MObject sourceObj;
    if (selection.getDependNode(0, sourceObj) != MS::kSuccess) {
        return false;
    }
    MFnDependencyNode sourceNode(sourceObj, &status);
    if (!status) {
        return false;
    }

    MPlug visibility = sourceNode.findPlug("visibility", true, &status);
    if (!status) {
        return false;
    }
    visible = visibility.asBool();
    return true;
}

void setNodeVisibility(const MString& nodeName, bool visible)
{
    if (nodeName.length() == 0) {
        return;
    }
    MSelectionList selection;
    if (selection.add(nodeName) != MS::kSuccess) {
        return;
    }
    MObject node;
    if (selection.getDependNode(0, node) != MS::kSuccess) {
        return;
    }
    MStatus status;
    MFnDependencyNode depNode(node, &status);
    if (!status) {
        return;
    }
    MPlug visibility = depNode.findPlug("visibility", true, &status);
    if (status) {
        visibility.setBool(visible);
    }
}

void hideConnectedSource(MObject assetObj)
{
    MString sourceName;
    bool visible = true;
    if (connectedSourceVisibility(assetObj, sourceName, visible)) {
        setNodeVisibility(sourceName, false);
    }
}

MStatus addDoubleAttributeToNamedNode(
    const MString& nodeName,
    const char* longName,
    const char* shortName,
    double value)
{
    MStatus status;
    MSelectionList selection;
    status = selection.add(nodeName);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MObject node;
    status = selection.getDependNode(0, node);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    return addDoubleAttribute(node, longName, shortName, value);
}

MStatus addStringAttributeToNamedNode(
    const MString& nodeName,
    const char* longName,
    const char* shortName,
    const MString& value)
{
    MStatus status;
    MSelectionList selection;
    status = selection.add(nodeName);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MObject node;
    status = selection.getDependNode(0, node);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    return addStringAttribute(node, longName, shortName, value);
}

MStatus connectNodeMessageToArray(
    const MString& sourceNodeName,
    MObject destinationNode,
    const char* destinationAttribute,
    unsigned int logicalIndex)
{
    MStatus status;
    MSelectionList selection;
    status = selection.add(sourceNodeName);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MObject sourceObj;
    status = selection.getDependNode(0, sourceObj);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDependencyNode sourceNode(sourceObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MPlug sourceMessage = sourceNode.findPlug("message", true, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDependencyNode destinationDep(destinationNode, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MPlug arrayPlug = destinationDep.findPlug(destinationAttribute, true, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MPlug destinationPlug = arrayPlug.elementByLogicalIndex(logicalIndex, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MDGModifier dg;
    status = dg.connect(sourceMessage, destinationPlug);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    return dg.doIt();
}

MStatus connectPlugToMessageArray(
    MObject sourceNodeObj,
    const char* sourceAttribute,
    MObject destinationObj,
    const char* destinationAttribute,
    const char* destinationShortName)
{
    MStatus status;
    status = ensureMessageArrayAttribute(destinationObj, destinationAttribute, destinationShortName);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDependencyNode sourceNode(sourceNodeObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MPlug sourcePlug = sourceNode.findPlug(sourceAttribute, true, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDependencyNode destinationDep(destinationObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MPlug arrayPlug = destinationDep.findPlug(destinationAttribute, true, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MPlug destinationPlug = arrayPlug.elementByLogicalIndex(arrayPlug.numElements(), &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MDGModifier dg;
    status = dg.connect(sourcePlug, destinationPlug);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    return dg.doIt();
}

MStatus connectPlugToNamedMessageArray(
    MObject sourceNodeObj,
    const char* sourceAttribute,
    const MString& destinationNodeName,
    const char* destinationAttribute,
    const char* destinationShortName)
{
    MStatus status;
    MSelectionList selection;
    status = selection.add(destinationNodeName);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MObject destinationObj;
    status = selection.getDependNode(0, destinationObj);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    return connectPlugToMessageArray(
        sourceNodeObj,
        sourceAttribute,
        destinationObj,
        destinationAttribute,
        destinationShortName);
}

struct PendingRigidBody {
    MString transformName;
    double mass = 1.0;
};

MStatus makeActiveRigidBodies(
    const std::vector<PendingRigidBody>& pending,
    std::vector<MString>& rigidBodyNames)
{
    rigidBodyNames.assign(pending.size(), MString());
    if (pending.empty()) {
        return MS::kSuccess;
    }

    std::ostringstream command;
    command << "rigidBody -active";
    for (const PendingRigidBody& body : pending) {
        command << " \"" << escapedMelString(body.transformName.asChar()) << "\"";
    }
    command << ';';

    MString packedResult;
    MStatus status = MGlobal::executeCommand(command.str().c_str(), packedResult, false, false);
    if (!status) {
        return status;
    }

    MStringArray resultNames;
    packedResult.split(' ', resultNames);
    for (std::size_t i = 0; i < pending.size(); ++i) {
        MString rigidBodyName;
        if (i < resultNames.length()) {
            rigidBodyName = resultNames[static_cast<unsigned int>(i)];
        }
        if (rigidBodyName.length() == 0) {
            MString query = "rigidBody -query -name \"";
            query += pending[i].transformName;
            query += "\"";
            MGlobal::executeCommand(query, rigidBodyName, false, false);
        }
        if (rigidBodyName.length() == 0) {
            continue;
        }

        MSelectionList selection;
        MObject rigidBodyObject;
        MFnDependencyNode rigidBodyNode;
        MStatus massStatus = selection.add(rigidBodyName);
        if (massStatus) {
            massStatus = selection.getDependNode(0, rigidBodyObject);
        }
        if (massStatus) {
            rigidBodyNode.setObject(rigidBodyObject);
            MPlug massPlug = rigidBodyNode.findPlug("mass", true, &massStatus);
            if (massStatus) {
                massPlug.setDouble(pending[i].mass);
            }
        }
        rigidBodyNames[i] = rigidBodyName;
    }
    return MS::kSuccess;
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

    MObject node;
    if (selection.getDependNode(0, node) != MS::kSuccess) {
        return;
    }
    MGlobal::deleteNode(node);
}

} // namespace

void* BfxFractureCmd::creator()
{
    return new BfxFractureCmd();
}

void BfxFractureCmd::clearUndoState()
{
    previousSelection_.clear();
    outputGroupName_ = "";
    rigidBodyNames_.clear();
    sourceNodeName_ = "";
    sourceVisibilityChanged_ = false;
    sourceWasVisible_ = true;
}

MSyntax BfxFractureCmd::newSyntax()
{
    MSyntax syntax;
    syntax.addFlag(kPatternFlag, kPatternLongFlag, MSyntax::kLong);
    syntax.addFlag(kImpactXFlag, kImpactXLongFlag, MSyntax::kDouble);
    syntax.addFlag(kImpactYFlag, kImpactYLongFlag, MSyntax::kDouble);
    syntax.addFlag(kImpactZFlag, kImpactZLongFlag, MSyntax::kDouble);
    syntax.addFlag(kNormalXFlag, kNormalXLongFlag, MSyntax::kDouble);
    syntax.addFlag(kNormalYFlag, kNormalYLongFlag, MSyntax::kDouble);
    syntax.addFlag(kNormalZFlag, kNormalZLongFlag, MSyntax::kDouble);
    syntax.addFlag(kRadiusFlag, kRadiusLongFlag, MSyntax::kDouble);
    syntax.addFlag(kLocalizePatternFlag, kLocalizePatternLongFlag, MSyntax::kBoolean);
    syntax.addFlag(kExplodeFlag, kExplodeLongFlag, MSyntax::kDouble);
    syntax.addFlag(kHideSourceFlag, kHideSourceLongFlag, MSyntax::kBoolean);
    syntax.addFlag(kMaxPiecesFlag, kMaxPiecesLongFlag, MSyntax::kLong);
    syntax.addFlag(kRigidBodiesFlag, kRigidBodiesLongFlag, MSyntax::kBoolean);
    syntax.addFlag(kDensityFlag, kDensityLongFlag, MSyntax::kDouble);
    syntax.addFlag(kSourcePatchesFlag, kSourcePatchesLongFlag, MSyntax::kBoolean);
    syntax.addFlag(kSourcePatchVisualsFlag, kSourcePatchVisualsLongFlag, MSyntax::kBoolean);
    return syntax;
}

MStatus BfxFractureCmd::doIt(const MArgList& args)
{
    clearUndoState();

    MStatus status;
    MArgDatabase argData(syntax(), args, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MSelectionList selection;
    MGlobal::getActiveSelectionList(selection);
    previousSelection_ = selection;
    if (selection.length() != 1) {
        MGlobal::displayError("bfxFracture requires exactly one selected bfxAsset or connected prepared source mesh.");
        return MS::kFailure;
    }

    MObject assetObj;
    status = resolveSelectedAsset(selection, assetObj);
    if (!status) {
        MGlobal::displayError("bfxFracture selection must be a bfxAsset node or a mesh/transform connected to one.");
        return MS::kFailure;
    }

    MFnDependencyNode assetNode(assetObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    assetObjectHandle_ = MObjectHandle(assetObj);
    assetNodeName_ = assetNode.name();
    MString sourceObjectName;
    connectedSourceName(assetObj, sourceObjectName);

    MString cacheText;
    status = MPlug(assetObj, BfxAssetNode::aCoreData).getValue(cacheText);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    const bfx::AssetCacheParseResult parsed = bfx::deserializeAssetCache(cacheText.asChar());
    if (!parsed.ok) {
        MString error = "bfxFracture failed to parse bfxAsset.coreData";
        if (!parsed.errors.empty()) {
            error += ": ";
            error += parsed.errors.front().c_str();
        }
        MGlobal::displayError(error);
        return MS::kFailure;
    }

    const int patternIndex = readIntFlag(argData, kPatternFlag, 0);
    if (patternIndex < 0 || static_cast<std::size_t>(patternIndex) >= parsed.cache.patterns.size()) {
        MGlobal::displayError("bfxFracture patternIndex is out of range.");
        return MS::kFailure;
    }

    bfx::SourceMeshSnapshot sourceSnapshot;
    const bfx::SourceMeshSnapshot* sourceSnapshotPtr = nullptr;
    std::string sourceSnapshotText;
    if (readStringPlugIfPresent(assetObj, "bfxSourceMeshSnapshot", sourceSnapshotText) && !sourceSnapshotText.empty()) {
        const bfx::SourceMeshSnapshotParseResult parsedSnapshot =
            bfx::deserializeSourceMeshSnapshot(sourceSnapshotText);
        if (parsedSnapshot.ok) {
            sourceSnapshot = parsedSnapshot.snapshot;
            sourceSnapshotPtr = &sourceSnapshot;
        } else if (!parsedSnapshot.errors.empty()) {
            MString warning = "bfxFracture could not parse bfxSourceMeshSnapshot: ";
            warning += parsedSnapshot.errors.front().c_str();
            MGlobal::displayWarning(warning);
        }
    }

    bfx::FractureRequest request;
    const bfx::Vec3 center = cacheCentroid(parsed.cache);
    const bool objectSpace = assetUsesObjectSpace(assetObj);
    MMatrix sourceWorldMatrix;
    if (objectSpace) {
        status = assetSourceWorldMatrix(assetObj, sourceWorldMatrix);
        if (!status) {
            MGlobal::displayError("bfxFracture could not resolve the current source transform for an object-space asset.");
            return status;
        }
    }

    const bfx::Vec3 centerWorld = objectSpace ? transformedPoint(center, sourceWorldMatrix) : center;
    const bfx::Vec3 impactPositionWorld = impactPositionFromFlags(argData, centerWorld);
    const bfx::Vec3 impactPositionLocal = objectSpace
        ? transformedPoint(impactPositionWorld, sourceWorldMatrix.inverse())
        : impactPositionWorld;
    const bfx::Vec3 impactNormalWorld = impactNormalFromFlags(argData);
    const bfx::Vec3 impactNormalLocal = objectSpace
        ? worldNormalToObjectNormal(impactNormalWorld, sourceWorldMatrix)
        : impactNormalWorld;
    request.patternId = static_cast<bfx::Id>(patternIndex);
    request.impactPosition = impactPositionLocal;
    request.patternNormal = impactNormalLocal;
    if (hasImpactPositionFlag(argData)) {
        request.patternOffset = impactPositionLocal - center;
    }
    const double impactRadiusWorld = readDoubleFlag(argData, kRadiusFlag, -1.0);
    bool nonUniformScale = false;
    request.impactRadius = objectSpace
        ? worldDistanceToObjectDistance(impactRadiusWorld, sourceWorldMatrix, nonUniformScale)
        : impactRadiusWorld;
    request.localizePatternToImpactRadius = readBoolFlag(
        argData,
        kLocalizePatternFlag,
        false);
    request.maxPieces = readSizeFlag(argData, kMaxPiecesFlag, 0);
    const double explodeAmountWorld = readDoubleFlag(argData, kExplodeFlag, 0.0);
    bool explodeNonUniformScale = false;
    const double explodeAmountLocal = objectSpace
        ? worldDistanceToObjectDistance(explodeAmountWorld, sourceWorldMatrix, explodeNonUniformScale)
        : explodeAmountWorld;
    nonUniformScale = nonUniformScale || explodeNonUniformScale;
    if (objectSpace && nonUniformScale) {
        MGlobal::displayWarning(
            "bfxFracture source has non-uniform scale; impact radius and explode distance use a conservative local-space approximation.");
    }
    const bool createRigidBodies = readBoolFlag(argData, kRigidBodiesFlag, false);
    const double density = std::max(readDoubleFlag(argData, kDensityFlag, 1.0), 0.0);
    const bool sourcePatchVisuals = readBoolFlag(argData, kSourcePatchVisualsFlag, false);
    const bool createSourcePatches = readBoolFlag(argData, kSourcePatchesFlag, false) || sourcePatchVisuals;

    const bool hideSource = readBoolFlag(argData, kHideSourceFlag, false);
    patternIndex_ = patternIndex;
    hasImpactPosition_ = hasImpactPositionFlag(argData);
    impactX_ = impactPositionWorld.x;
    impactY_ = impactPositionWorld.y;
    impactZ_ = impactPositionWorld.z;
    hasImpactNormal_ = hasImpactNormalFlag(argData);
    normalX_ = impactNormalWorld.x;
    normalY_ = impactNormalWorld.y;
    normalZ_ = impactNormalWorld.z;
    radius_ = impactRadiusWorld;
    localizePattern_ = request.localizePatternToImpactRadius;
    explode_ = explodeAmountWorld;
    hideSource_ = hideSource;
    maxPieces_ = static_cast<int>(request.maxPieces);
    rigidBodies_ = createRigidBodies;
    sourcePatches_ = createSourcePatches;
    sourcePatchVisuals_ = sourcePatchVisuals;
    density_ = density;

    const bfx::FractureResult fracture = bfx::fractureConvexProxies(
        parsed.cache.proxies,
        parsed.cache.patterns[static_cast<std::size_t>(patternIndex)],
        request);

    bfx::VisualSolidResult persistentSource;
    bfx::SolidFractureResult persistentFracture;
    bool usePersistentVisualSolids = false;
    if (sourceSnapshotPtr) {
        persistentSource = bfx::makeVisualSolid(
            bfx::solidMeshFromSourceSnapshot(*sourceSnapshotPtr));
        if (persistentSource) {
            persistentFracture = bfx::fractureVisualSolid(
                persistentSource.solid,
                parsed.cache.patterns[static_cast<std::size_t>(patternIndex)],
                request);
            usePersistentVisualSolids = static_cast<bool>(persistentFracture)
                && !persistentFracture.shards.empty();
            if (!usePersistentVisualSolids && !persistentFracture.warnings.empty()) {
                MString warning = "BFX persistent-solid fracture was unavailable; using the legacy proxy path: ";
                warning += persistentFracture.warnings.front().c_str();
                MGlobal::displayWarning(warning);
            }
        } else {
            MString warning = "BFX source is not a valid closed manifold solid; using the legacy proxy path: ";
            warning += persistentSource.message.c_str();
            MGlobal::displayWarning(warning);
        }
    }

    std::unordered_map<bfx::Id, const bfx::ConvexProxy*> proxyById;
    proxyById.reserve(fracture.convexes.size());
    for (const bfx::ConvexProxy& proxy : fracture.convexes) {
        proxyById.emplace(proxy.id, &proxy);
    }

    MObject groupObj;
    MString groupName;
    status = createOutputGroup(groupObj, groupName, objectSpace ? &sourceWorldMatrix : nullptr);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    outputGroupName_ = groupName;

    MStringArray createdNodes;
    createdNodes.append(groupName);

    int pieceId = 1;
    int sourcePatchCount = 0;
    double sourcePatchArea = 0.0;
    std::vector<PendingRigidBody> pendingRigidBodies;
    pendingRigidBodies.reserve(
        usePersistentVisualSolids
        ? persistentFracture.shards.size() + (persistentFracture.remainder.valid() ? 1 : 0)
        : fracture.compounds.size());
    if (usePersistentVisualSolids) {
        auto createSolidPiece = [&](bfx::Id groupId, const bfx::VisualSolid& solid) {
            MString createdName;
            double createdVolume = 0.0;
            MStatus createStatus = createPersistentSolidMesh(
                pieceId,
                groupId,
                solid,
                persistentSource.solid.originalId(),
                visualSolidExplodeOffset(solid, center, explodeAmountLocal),
                groupObj,
                assetNodeName_,
                sourceObjectName,
                createdName,
                createdVolume);
            if (!createStatus) return;
            createdNodes.append(createdName);
            ++sourcePatchCount;
            sourcePatchArea += solid.surfaceArea();
            if (createRigidBodies) {
                const double worldVolumeScale = objectSpace ? std::abs(sourceWorldMatrix.det3x3()) : 1.0;
                const double mass = std::max(createdVolume * worldVolumeScale * density, 1.0e-6);
                const MStatus attrStatus = addDoubleAttributeToNamedNode(
                    createdName, "bfxRigidBodyMass", "bfxRbm", mass);
                if (!attrStatus) {
                    MGlobal::displayWarning("bfxFracture could not add bfxRigidBodyMass to a persistent-solid piece.");
                }
                pendingRigidBodies.push_back({createdName, mass});
            }
            ++pieceId;
        };
        for (const bfx::SolidShard& shard : persistentFracture.shards) {
            createSolidPiece(shard.groupId, shard.solid);
        }
        if (persistentFracture.remainder.valid()) {
            createSolidPiece(0, persistentFracture.remainder);
        }
    } else for (const bfx::Compound& compound : fracture.compounds) {
        MString createdName;
        double createdVolume = 0.0;
        int createdSourcePatchCount = 0;
        double createdSourcePatchArea = 0.0;
        status = createCompoundMesh(
            pieceId,
            compound,
            proxyById,
            explodeOffset(compound, center, explodeAmountLocal),
            groupObj,
            "bfxPiece#",
            assetNodeName_,
            sourceObjectName,
            sourceSnapshotPtr,
            createSourcePatches,
            sourcePatchVisuals,
            createdName,
            createdVolume,
            createdSourcePatchCount,
            createdSourcePatchArea);
        if (status) {
            createdNodes.append(createdName);
            sourcePatchCount += createdSourcePatchCount;
            sourcePatchArea += createdSourcePatchArea;
            if (createRigidBodies) {
                const double worldVolumeScale = objectSpace ? std::abs(sourceWorldMatrix.det3x3()) : 1.0;
                const double mass = std::max(createdVolume * worldVolumeScale * density, 1.0e-6);
                MStatus attrStatus = addDoubleAttributeToNamedNode(
                    createdName,
                    "bfxRigidBodyMass",
                    "bfxRbm",
                    mass);
                if (!attrStatus) {
                    MGlobal::displayWarning("bfxFracture could not add bfxRigidBodyMass to a piece.");
                }
                pendingRigidBodies.push_back({createdName, mass});
            }
            ++pieceId;
        }
    }

    if (createRigidBodies && !pendingRigidBodies.empty()) {
        std::vector<MString> createdRigidBodies;
        const MStatus rigidStatus = makeActiveRigidBodies(pendingRigidBodies, createdRigidBodies);
        if (!rigidStatus) {
            MGlobal::displayWarning("bfxFracture could not batch-create active rigid bodies.");
        }
        for (std::size_t i = 0; i < createdRigidBodies.size(); ++i) {
            const MString& rigidBodyName = createdRigidBodies[i];
            if (rigidBodyName.length() == 0) {
                MString warning = "bfxFracture could not create a rigid body for ";
                warning += pendingRigidBodies[i].transformName;
                MGlobal::displayWarning(warning);
                continue;
            }
            rigidBodyNames_.append(rigidBodyName);
            const MStatus attrStatus = addStringAttributeToNamedNode(
                pendingRigidBodies[i].transformName,
                "bfxRigidBodyNode",
                "bfxRbn",
                rigidBodyName);
            if (!attrStatus) {
                MGlobal::displayWarning("bfxFracture could not store bfxRigidBodyNode on a piece.");
            }
        }
    }

    bfx::FractureStats reportedStats = fracture.stats;
    if (usePersistentVisualSolids) {
        reportedStats.patternCellCount = persistentFracture.stats.testedCellCount;
        reportedStats.clipTestCount = persistentFracture.stats.testedCellCount;
        reportedStats.generatedConvexCount = 0;
        reportedStats.outputCompoundCount = persistentFracture.shards.size()
            + (persistentFracture.remainder.valid() ? 1 : 0);
        reportedStats.exteriorPieceCount = persistentFracture.remainder.valid() ? 1 : 0;
        reportedStats.elapsedMilliseconds = persistentFracture.stats.elapsedMilliseconds;
    }
    status = addFractureGroupAttributes(
        groupObj,
        patternIndex,
        static_cast<int>(createdNodes.length() - 1),
        impactPositionWorld,
        impactPositionLocal,
        impactNormalWorld,
        impactNormalLocal,
        impactRadiusWorld,
        objectSpace,
        static_cast<int>(request.maxPieces),
        explodeAmountWorld,
        hideSource,
        reportedStats,
        createRigidBodies,
        density,
        sourcePatchCount,
        sourcePatchArea,
        assetNodeName_,
        sourceObjectName);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addStringAttribute(
        groupObj,
        "bfxGeometryBackend",
        "bfxGbe",
        usePersistentVisualSolids ? "manifoldBoolean" : "legacyConvexProxy");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addMessageArrayAttribute(groupObj, "bfxPieces", "bfxPcsMsg");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = addMessageAttribute(groupObj, "bfxSourceAssetLink", "bfxSal");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = connectPlugToMessageArray(
        groupObj,
        "bfxSourceAssetLink",
        assetObj,
        "bfxFractureGroups",
        "bfxFgr");
    CHECK_MSTATUS_AND_RETURN_IT(status);
    if (sourceObjectName.length() > 0) {
        status = addMessageAttribute(groupObj, "bfxSourceObjectLink", "bfxSol");
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = connectPlugToNamedMessageArray(
            groupObj,
            "bfxSourceObjectLink",
            sourceObjectName,
            "bfxFractureGroups",
            "bfxFgr");
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }
    for (unsigned int i = 1; i < createdNodes.length(); ++i) {
        status = connectNodeMessageToArray(createdNodes[i], groupObj, "bfxPieces", i - 1);
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }

    if (hideSource) {
        sourceVisibilityChanged_ = connectedSourceVisibility(assetObj, sourceNodeName_, sourceWasVisible_);
        hideConnectedSource(assetObj);
    }

    MSelectionList outputSelection;
    outputSelection.add(groupObj);
    MGlobal::setActiveSelectionList(outputSelection);

    setResult(createdNodes);

    MString info = "bfxFracture created ";
    info += static_cast<int>(createdNodes.length() - 1);
    info += " mesh piece(s) under ";
    info += groupName;

    std::ostringstream statsText;
    statsText << " in " << reportedStats.elapsedMilliseconds << " ms ("
              << reportedStats.clipTestCount << " clip tests, "
              << reportedStats.broadPhaseRejectCount << " broad-phase skips, "
              << reportedStats.exteriorPieceCount << " exterior pieces, backend="
              << (usePersistentVisualSolids ? "manifoldBoolean" : "legacyConvexProxy") << ").";
    info += statsText.str().c_str();

    if (usePersistentVisualSolids && !persistentFracture.warnings.empty()) {
        info += " ";
        info += persistentFracture.warnings.front().c_str();
    } else if (!fracture.warnings.empty()) {
        info += " ";
        info += fracture.warnings.front().c_str();
    }
    MGlobal::displayInfo(info);

    return createdNodes.length() > 0 ? MS::kSuccess : MS::kFailure;
}

MStatus BfxFractureCmd::undoIt()
{
    for (unsigned int i = 0; i < rigidBodyNames_.length(); ++i) {
        deleteNodeIfExists(rigidBodyNames_[i]);
    }
    deleteNodeIfExists(outputGroupName_);
    if (sourceVisibilityChanged_) {
        setNodeVisibility(sourceNodeName_, sourceWasVisible_);
    }
    if (previousSelection_.length() > 0) {
        MGlobal::setActiveSelectionList(previousSelection_);
    } else if (assetNodeName_.length() > 0) {
        MSelectionList selection;
        if (selection.add(assetNodeName_) == MS::kSuccess) {
            MGlobal::setActiveSelectionList(selection);
        }
    }
    return MS::kSuccess;
}

MStatus BfxFractureCmd::redoIt()
{
    if (assetNodeName_.length() == 0) {
        return MS::kFailure;
    }
    MSelectionList selection;
    MStatus status;
    if (assetObjectHandle_.isValid() && assetObjectHandle_.isAlive()) {
        status = selection.add(assetObjectHandle_.object());
    } else {
        status = selection.add(assetNodeName_);
    }
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MGlobal::setActiveSelectionList(selection);

    MArgList replayArgs;
    replayArgs.addArg(MString(kPatternLongFlag));
    replayArgs.addArg(patternIndex_);
    if (hasImpactPosition_) {
        replayArgs.addArg(MString(kImpactXLongFlag));
        replayArgs.addArg(impactX_);
        replayArgs.addArg(MString(kImpactYLongFlag));
        replayArgs.addArg(impactY_);
        replayArgs.addArg(MString(kImpactZLongFlag));
        replayArgs.addArg(impactZ_);
    }
    if (hasImpactNormal_) {
        replayArgs.addArg(MString(kNormalXLongFlag));
        replayArgs.addArg(normalX_);
        replayArgs.addArg(MString(kNormalYLongFlag));
        replayArgs.addArg(normalY_);
        replayArgs.addArg(MString(kNormalZLongFlag));
        replayArgs.addArg(normalZ_);
    }
    replayArgs.addArg(MString(kRadiusLongFlag));
    replayArgs.addArg(radius_);
    replayArgs.addArg(MString(kLocalizePatternLongFlag));
    replayArgs.addArg(localizePattern_);
    replayArgs.addArg(MString(kExplodeLongFlag));
    replayArgs.addArg(explode_);
    replayArgs.addArg(MString(kHideSourceLongFlag));
    replayArgs.addArg(hideSource_);
    replayArgs.addArg(MString(kMaxPiecesLongFlag));
    replayArgs.addArg(maxPieces_);
    replayArgs.addArg(MString(kRigidBodiesLongFlag));
    replayArgs.addArg(rigidBodies_);
    replayArgs.addArg(MString(kDensityLongFlag));
    replayArgs.addArg(density_);
    replayArgs.addArg(MString(kSourcePatchesLongFlag));
    replayArgs.addArg(sourcePatches_);
    replayArgs.addArg(MString(kSourcePatchVisualsLongFlag));
    replayArgs.addArg(sourcePatchVisuals_);
    return doIt(replayArgs);
}

bool BfxFractureCmd::isUndoable() const
{
    return true;
}

} // namespace bfx::maya
