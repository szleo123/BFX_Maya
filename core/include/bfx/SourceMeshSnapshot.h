#pragma once

#include "bfx/Geometry.h"

#include <cstddef>
#include <string>
#include <vector>

namespace bfx {

struct SourceMeshUv {
    double u = 0.0;
    double v = 0.0;
};

struct SourceMeshFace {
    std::vector<std::size_t> vertices;
};

struct SourceMeshSnapshot {
    int formatVersion = 1;
    std::vector<Vec3> vertices;
    std::vector<Vec3> vertexNormals;
    std::vector<SourceMeshUv> faceVertexUvs;
    std::vector<SourceMeshFace> faces;
    std::vector<int> faceShadingGroups;
    std::vector<std::string> shadingGroups;
};

struct SourceMeshSnapshotParseResult {
    SourceMeshSnapshot snapshot;
    bool ok = false;
    std::vector<std::string> errors;
};

struct SourceFaceOwnership {
    std::vector<std::size_t> faceIndices;
    std::vector<int> materialIndices;
    std::size_t uniqueMaterialCount = 0;
};

struct SourceMeshPatch {
    std::vector<Vec3> vertices;
    std::vector<Vec3> vertexNormals;
    std::vector<SourceMeshUv> vertexUvs;
    std::vector<SourceMeshFace> faces;
    std::vector<int> faceShadingGroups;
    std::vector<std::size_t> sourceFaceIndices;
    std::size_t uniqueMaterialCount = 0;
    double surfaceArea = 0.0;
};

struct SourceMeshCapFace {
    std::vector<Vec3> vertices;
    Vec3 normal;
    std::size_t convexIndex = 0;
    std::size_t planeIndex = 0;
};

struct SourceMeshCaps {
    std::vector<SourceMeshCapFace> faces;
    double surfaceArea = 0.0;
    std::size_t openChainCount = 0;
    std::size_t ambiguousLoopSetCount = 0;
    std::size_t holedLoopSetCount = 0;
    std::size_t nonManifoldVertexCount = 0;
    std::size_t omittedSiblingFaceCount = 0;
};

struct SourceMeshShardSurface {
    SourceMeshPatch exterior;
    SourceMeshCaps caps;
};

SourceMeshSnapshotParseResult deserializeSourceMeshSnapshot(const std::string& text);
Vec3 sourceMeshFaceCentroid(const SourceMeshSnapshot& snapshot, const SourceMeshFace& face);
SourceFaceOwnership mapSourceFacesToBounds(
    const SourceMeshSnapshot& snapshot,
    const std::vector<Bounds>& bounds,
    double epsilon = 1.0e-6);
SourceMeshPatch extractSourceMeshPatch(
    const SourceMeshSnapshot& snapshot,
    const SourceFaceOwnership& ownership);
SourceMeshPatch extractSourceMeshPatchClippedToBounds(
    const SourceMeshSnapshot& snapshot,
    const std::vector<Bounds>& bounds,
    double epsilon = 1.0e-6);
SourceMeshPatch extractSourceMeshPatchClippedToConvexes(
    const SourceMeshSnapshot& snapshot,
    const std::vector<ConvexPolyhedron>& convexes,
    double epsilon = 1.0e-6);
SourceMeshShardSurface extractSourceMeshShardSurface(
    const SourceMeshSnapshot& snapshot,
    const std::vector<ConvexPolyhedron>& convexes,
    double epsilon = 1.0e-6);
double sourceMeshPatchArea(const SourceMeshPatch& patch);

} // namespace bfx
