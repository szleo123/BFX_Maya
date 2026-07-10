#include "bfx/SourceMeshSnapshot.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <set>
#include <sstream>
#include <utility>

namespace bfx {
namespace {

bool readExpectedToken(std::istream& in, const char* expected, std::vector<std::string>& errors)
{
    std::string token;
    if (!(in >> token)) {
        errors.emplace_back(std::string("Expected token: ") + expected);
        return false;
    }
    if (token != expected) {
        errors.emplace_back(std::string("Expected token '") + expected + "', got '" + token + "'.");
        return false;
    }
    return true;
}

bool readVec3(std::istream& in, Vec3& value)
{
    return static_cast<bool>(in >> value.x >> value.y >> value.z);
}

bool readUv(std::istream& in, SourceMeshUv& value)
{
    return static_cast<bool>(in >> value.u >> value.v);
}

std::string readRestOfLine(std::istream& in)
{
    std::string value;
    std::getline(in, value);
    if (!value.empty() && value.front() == ' ') {
        value.erase(value.begin());
    }
    return value;
}

Vec3 interpolate(const Vec3& lhs, const Vec3& rhs, double t)
{
    return lhs + (rhs - lhs) * t;
}

struct PatchVertex {
    Vec3 position;
    Vec3 normal;
    SourceMeshUv uv;
    bool hasNormal = false;
    bool hasUv = false;
};

PatchVertex interpolate(const PatchVertex& lhs, const PatchVertex& rhs, double t)
{
    PatchVertex result;
    result.position = interpolate(lhs.position, rhs.position, t);
    result.hasNormal = lhs.hasNormal && rhs.hasNormal;
    if (result.hasNormal) {
        result.normal = normalized(interpolate(lhs.normal, rhs.normal, t));
    }
    result.hasUv = lhs.hasUv && rhs.hasUv;
    if (result.hasUv) {
        result.uv = {
            lhs.uv.u + (rhs.uv.u - lhs.uv.u) * t,
            lhs.uv.v + (rhs.uv.v - lhs.uv.v) * t,
        };
    }
    return result;
}

std::vector<PatchVertex> clipPolygonAgainstPlane(
    const std::vector<PatchVertex>& polygon,
    const Plane& plane,
    double epsilon)
{
    std::vector<PatchVertex> clipped;
    if (polygon.empty()) {
        return clipped;
    }

    const auto distance = [&](const PatchVertex& vertex) { return plane.signedDistance(vertex.position); };

    PatchVertex previous = polygon.back();
    double previousDistance = distance(previous);
    bool previousInside = previousDistance <= epsilon;
    for (const PatchVertex& current : polygon) {
        const double currentDistance = distance(current);
        const bool currentInside = currentDistance <= epsilon;
        if (currentInside != previousInside) {
            const double denominator = previousDistance - currentDistance;
            const double t = std::abs(denominator) > epsilon ? previousDistance / denominator : 0.0;
            clipped.push_back(interpolate(previous, current, std::max(0.0, std::min(1.0, t))));
        }
        if (currentInside) {
            clipped.push_back(current);
        }
        previous = current;
        previousDistance = currentDistance;
        previousInside = currentInside;
    }
    return clipped;
}

std::vector<PatchVertex> clipPolygonToPlanes(
    std::vector<PatchVertex> polygon,
    const std::vector<Plane>& planes,
    double epsilon)
{
    for (const Plane& plane : planes) {
        polygon = clipPolygonAgainstPlane(polygon, plane, epsilon);
        if (polygon.empty()) {
            break;
        }
    }
    return polygon;
}

Bounds patchPolygonBounds(const std::vector<PatchVertex>& polygon)
{
    Bounds result;
    if (polygon.empty()) {
        return result;
    }
    result.min = polygon.front().position;
    result.max = polygon.front().position;
    for (const PatchVertex& vertex : polygon) {
        result.min.x = std::min(result.min.x, vertex.position.x);
        result.min.y = std::min(result.min.y, vertex.position.y);
        result.min.z = std::min(result.min.z, vertex.position.z);
        result.max.x = std::max(result.max.x, vertex.position.x);
        result.max.y = std::max(result.max.y, vertex.position.y);
        result.max.z = std::max(result.max.z, vertex.position.z);
    }
    return result;
}

bool patchBoundsOverlap(const Bounds& lhs, const Bounds& rhs, double epsilon)
{
    return lhs.min.x <= rhs.max.x + epsilon && rhs.min.x <= lhs.max.x + epsilon
        && lhs.min.y <= rhs.max.y + epsilon && rhs.min.y <= lhs.max.y + epsilon
        && lhs.min.z <= rhs.max.z + epsilon && rhs.min.z <= lhs.max.z + epsilon;
}

struct ConvexClipDomain {
    Bounds bounds;
    std::vector<Plane> planes;
};

double polygonArea(const std::vector<Vec3>& polygon)
{
    if (polygon.size() < 3) {
        return 0.0;
    }

    double area = 0.0;
    const Vec3& origin = polygon.front();
    for (std::size_t index = 1; index + 1 < polygon.size(); ++index) {
        area += 0.5 * length(cross(polygon[index] - origin, polygon[index + 1] - origin));
    }
    return area;
}

double patchVertexPolygonArea(const std::vector<PatchVertex>& polygon)
{
    if (polygon.size() < 3) {
        return 0.0;
    }

    std::vector<Vec3> positions;
    positions.reserve(polygon.size());
    for (const PatchVertex& vertex : polygon) {
        positions.push_back(vertex.position);
    }
    return polygonArea(positions);
}

double patchFaceArea(const SourceMeshPatch& patch, const SourceMeshFace& face)
{
    if (face.vertices.size() < 3) {
        return 0.0;
    }

    std::vector<Vec3> polygon;
    polygon.reserve(face.vertices.size());
    for (std::size_t vertexIndex : face.vertices) {
        if (vertexIndex >= patch.vertices.size()) {
            return 0.0;
        }
        polygon.push_back(patch.vertices[vertexIndex]);
    }
    return polygonArea(polygon);
}

void appendPatchPolygon(
    SourceMeshPatch& patch,
    const std::vector<PatchVertex>& polygon,
    std::size_t sourceFaceIndex,
    int materialIndex)
{
    if (polygon.size() < 3) {
        return;
    }

    SourceMeshFace patchFace;
    patchFace.vertices.reserve(polygon.size());
    for (const PatchVertex& vertex : polygon) {
        patchFace.vertices.push_back(patch.vertices.size());
        patch.vertices.push_back(vertex.position);
        if (vertex.hasNormal || !patch.vertexNormals.empty()) {
            patch.vertexNormals.push_back(vertex.hasNormal ? vertex.normal : Vec3{});
        }
        if (vertex.hasUv || !patch.vertexUvs.empty()) {
            patch.vertexUvs.push_back(vertex.hasUv ? vertex.uv : SourceMeshUv{});
        }
    }
    patch.faces.push_back(std::move(patchFace));
    patch.faceShadingGroups.push_back(materialIndex);
    patch.sourceFaceIndices.push_back(sourceFaceIndex);
    patch.surfaceArea += patchVertexPolygonArea(polygon);
}

} // namespace

std::size_t faceVertexOffset(const SourceMeshSnapshot& snapshot, std::size_t faceIndex)
{
    std::size_t offset = 0;
    for (std::size_t i = 0; i < faceIndex && i < snapshot.faces.size(); ++i) {
        offset += snapshot.faces[i].vertices.size();
    }
    return offset;
}

Vec3 sourceMeshFaceCentroid(const SourceMeshSnapshot& snapshot, const SourceMeshFace& face)
{
    Vec3 center;
    for (std::size_t vertexIndex : face.vertices) {
        center += snapshot.vertices[vertexIndex];
    }
    if (!face.vertices.empty()) {
        center = center / static_cast<double>(face.vertices.size());
    }
    return center;
}

SourceFaceOwnership mapSourceFacesToBounds(
    const SourceMeshSnapshot& snapshot,
    const std::vector<Bounds>& bounds,
    double epsilon)
{
    SourceFaceOwnership ownership;
    std::set<int> uniqueMaterials;

    for (std::size_t faceIndex = 0; faceIndex < snapshot.faces.size(); ++faceIndex) {
        const Vec3 center = sourceMeshFaceCentroid(snapshot, snapshot.faces[faceIndex]);
        bool inside = false;
        for (const Bounds& candidate : bounds) {
            if (center.x >= candidate.min.x - epsilon && center.x <= candidate.max.x + epsilon &&
                center.y >= candidate.min.y - epsilon && center.y <= candidate.max.y + epsilon &&
                center.z >= candidate.min.z - epsilon && center.z <= candidate.max.z + epsilon) {
                inside = true;
                break;
            }
        }
        if (!inside) {
            continue;
        }

        ownership.faceIndices.push_back(faceIndex);
        if (faceIndex < snapshot.faceShadingGroups.size()) {
            const int materialIndex = snapshot.faceShadingGroups[faceIndex];
            ownership.materialIndices.push_back(materialIndex);
            if (materialIndex >= 0) {
                uniqueMaterials.insert(materialIndex);
            }
        }
    }

    ownership.uniqueMaterialCount = uniqueMaterials.size();
    return ownership;
}

SourceMeshPatch extractSourceMeshPatch(
    const SourceMeshSnapshot& snapshot,
    const SourceFaceOwnership& ownership)
{
    SourceMeshPatch patch;
    std::unordered_map<std::size_t, std::size_t> remappedVertices;
    std::set<int> uniqueMaterials;
    const bool hasVertexNormals = snapshot.vertexNormals.size() == snapshot.vertices.size();

    patch.faces.reserve(ownership.faceIndices.size());
    patch.faceShadingGroups.reserve(ownership.faceIndices.size());
    patch.sourceFaceIndices.reserve(ownership.faceIndices.size());

    for (std::size_t ownershipIndex = 0; ownershipIndex < ownership.faceIndices.size(); ++ownershipIndex) {
        const std::size_t sourceFaceIndex = ownership.faceIndices[ownershipIndex];
        if (sourceFaceIndex >= snapshot.faces.size()) {
            continue;
        }

        const SourceMeshFace& sourceFace = snapshot.faces[sourceFaceIndex];
        SourceMeshFace patchFace;
        patchFace.vertices.reserve(sourceFace.vertices.size());
        bool validFace = true;
        for (std::size_t sourceVertexIndex : sourceFace.vertices) {
            if (sourceVertexIndex >= snapshot.vertices.size()) {
                validFace = false;
                break;
            }

            const auto found = remappedVertices.find(sourceVertexIndex);
            if (found != remappedVertices.end()) {
                patchFace.vertices.push_back(found->second);
                continue;
            }

            const std::size_t patchVertexIndex = patch.vertices.size();
            remappedVertices.emplace(sourceVertexIndex, patchVertexIndex);
            patch.vertices.push_back(snapshot.vertices[sourceVertexIndex]);
            if (hasVertexNormals) {
                patch.vertexNormals.push_back(normalized(snapshot.vertexNormals[sourceVertexIndex]));
            }
            patchFace.vertices.push_back(patchVertexIndex);
        }
        if (!validFace || patchFace.vertices.size() < 3) {
            continue;
        }

        int materialIndex = -1;
        if (ownershipIndex < ownership.materialIndices.size()) {
            materialIndex = ownership.materialIndices[ownershipIndex];
        } else if (sourceFaceIndex < snapshot.faceShadingGroups.size()) {
            materialIndex = snapshot.faceShadingGroups[sourceFaceIndex];
        }

        patch.faces.push_back(std::move(patchFace));
        patch.faceShadingGroups.push_back(materialIndex);
        patch.sourceFaceIndices.push_back(sourceFaceIndex);
        patch.surfaceArea += patchFaceArea(patch, patch.faces.back());
        if (materialIndex >= 0) {
            uniqueMaterials.insert(materialIndex);
        }
    }

    patch.uniqueMaterialCount = uniqueMaterials.size();
    return patch;
}

SourceMeshPatch extractSourceMeshPatchClippedToBounds(
    const SourceMeshSnapshot& snapshot,
    const std::vector<Bounds>& bounds,
    double epsilon)
{
    std::vector<ConvexPolyhedron> boxes;
    boxes.reserve(bounds.size());
    for (const Bounds& candidate : bounds) {
        boxes.push_back(makeBox(candidate));
    }
    return extractSourceMeshPatchClippedToConvexes(snapshot, boxes, epsilon);
}

SourceMeshPatch extractSourceMeshPatchClippedToConvexes(
    const SourceMeshSnapshot& snapshot,
    const std::vector<ConvexPolyhedron>& convexes,
    double epsilon)
{
    SourceMeshPatch patch;
    std::set<int> uniqueMaterials;
    std::vector<ConvexClipDomain> clipDomains;
    clipDomains.reserve(convexes.size());
    for (const ConvexPolyhedron& convex : convexes) {
        clipDomains.push_back({bfx::bounds(convex), facePlanes(convex)});
    }
    const bool hasVertexNormals = snapshot.vertexNormals.size() == snapshot.vertices.size();
    std::size_t sourceFaceVertexCount = 0;
    for (const SourceMeshFace& face : snapshot.faces) {
        sourceFaceVertexCount += face.vertices.size();
    }
    const bool hasFaceVertexUvs = snapshot.faceVertexUvs.size() == sourceFaceVertexCount;

    for (std::size_t faceIndex = 0; faceIndex < snapshot.faces.size(); ++faceIndex) {
        const SourceMeshFace& sourceFace = snapshot.faces[faceIndex];
        std::vector<PatchVertex> polygon;
        polygon.reserve(sourceFace.vertices.size());
        bool validFace = true;
        const std::size_t uvOffset = faceVertexOffset(snapshot, faceIndex);
        for (std::size_t cornerIndex = 0; cornerIndex < sourceFace.vertices.size(); ++cornerIndex) {
            const std::size_t vertexIndex = sourceFace.vertices[cornerIndex];
            if (vertexIndex >= snapshot.vertices.size()) {
                validFace = false;
                break;
            }
            PatchVertex vertex;
            vertex.position = snapshot.vertices[vertexIndex];
            vertex.hasNormal = hasVertexNormals;
            if (vertex.hasNormal) {
                vertex.normal = normalized(snapshot.vertexNormals[vertexIndex]);
            }
            vertex.hasUv = hasFaceVertexUvs;
            if (vertex.hasUv) {
                vertex.uv = snapshot.faceVertexUvs[uvOffset + cornerIndex];
            }
            polygon.push_back(vertex);
        }
        if (!validFace || polygon.size() < 3) {
            continue;
        }

        const int materialIndex =
            faceIndex < snapshot.faceShadingGroups.size() ? snapshot.faceShadingGroups[faceIndex] : -1;
        const std::size_t faceCountBefore = patch.faces.size();
        const Bounds polygonBounds = patchPolygonBounds(polygon);
        for (const ConvexClipDomain& candidate : clipDomains) {
            if (!patchBoundsOverlap(polygonBounds, candidate.bounds, epsilon)) {
                continue;
            }
            const std::vector<PatchVertex> clipped = clipPolygonToPlanes(polygon, candidate.planes, epsilon);
            appendPatchPolygon(patch, clipped, faceIndex, materialIndex);
        }
        if (patch.faces.size() > faceCountBefore && materialIndex >= 0) {
            uniqueMaterials.insert(materialIndex);
        }
    }

    patch.uniqueMaterialCount = uniqueMaterials.size();
    return patch;
}

double sourceMeshPatchArea(const SourceMeshPatch& patch)
{
    double area = 0.0;
    for (const SourceMeshFace& face : patch.faces) {
        area += patchFaceArea(patch, face);
    }
    return area;
}

SourceMeshSnapshotParseResult deserializeSourceMeshSnapshot(const std::string& text)
{
    SourceMeshSnapshotParseResult result;
    std::istringstream in(text);

    if (!readExpectedToken(in, "BFXSRCMESH", result.errors) || !(in >> result.snapshot.formatVersion)) {
        result.errors.emplace_back("Failed to read source mesh snapshot header.");
        return result;
    }
    if (result.snapshot.formatVersion != 1 && result.snapshot.formatVersion != 2 && result.snapshot.formatVersion != 3) {
        result.errors.emplace_back("Unsupported source mesh snapshot format version.");
        return result;
    }

    std::size_t vertexCount = 0;
    if (!readExpectedToken(in, "vertices", result.errors) || !(in >> vertexCount)) {
        result.errors.emplace_back("Failed to read source mesh vertex section.");
        return result;
    }
    result.snapshot.vertices.reserve(vertexCount);
    for (std::size_t i = 0; i < vertexCount; ++i) {
        Vec3 vertex;
        if (!readExpectedToken(in, "v", result.errors) || !readVec3(in, vertex)) {
            result.errors.emplace_back("Failed to read source mesh vertex.");
            return result;
        }
        result.snapshot.vertices.push_back(vertex);
    }

    if (result.snapshot.formatVersion >= 2) {
        std::size_t normalCount = 0;
        if (!readExpectedToken(in, "vertexNormals", result.errors) || !(in >> normalCount)) {
            result.errors.emplace_back("Failed to read source mesh vertex-normal section.");
            return result;
        }
        if (normalCount != vertexCount) {
            result.errors.emplace_back("Source mesh vertex-normal count does not match vertex count.");
            return result;
        }
        result.snapshot.vertexNormals.reserve(normalCount);
        for (std::size_t i = 0; i < normalCount; ++i) {
            Vec3 normal;
            if (!readExpectedToken(in, "vn", result.errors) || !readVec3(in, normal)) {
                result.errors.emplace_back("Failed to read source mesh vertex normal.");
                return result;
            }
            result.snapshot.vertexNormals.push_back(normalized(normal));
        }
    }

    std::size_t faceCount = 0;
    if (!readExpectedToken(in, "faces", result.errors) || !(in >> faceCount)) {
        result.errors.emplace_back("Failed to read source mesh face section.");
        return result;
    }
    result.snapshot.faces.reserve(faceCount);
    for (std::size_t faceIndex = 0; faceIndex < faceCount; ++faceIndex) {
        std::size_t indexCount = 0;
        if (!readExpectedToken(in, "f", result.errors) || !(in >> indexCount)) {
            result.errors.emplace_back("Failed to read source mesh face.");
            return result;
        }
        if (indexCount < 3) {
            result.errors.emplace_back("Source mesh face has fewer than three vertices.");
            return result;
        }

        SourceMeshFace face;
        face.vertices.reserve(indexCount);
        for (std::size_t i = 0; i < indexCount; ++i) {
            std::size_t vertexIndex = 0;
            if (!(in >> vertexIndex)) {
                result.errors.emplace_back("Failed to read source mesh face vertex index.");
                return result;
            }
            if (vertexIndex >= vertexCount) {
                result.errors.emplace_back("Source mesh face vertex index is out of range.");
                return result;
            }
            face.vertices.push_back(vertexIndex);
        }
        result.snapshot.faces.push_back(std::move(face));
    }

    if (result.snapshot.formatVersion >= 3) {
        std::size_t expectedUvCount = 0;
        for (const SourceMeshFace& face : result.snapshot.faces) {
            expectedUvCount += face.vertices.size();
        }

        std::size_t uvCount = 0;
        if (!readExpectedToken(in, "faceVertexUVs", result.errors) || !(in >> uvCount)) {
            result.errors.emplace_back("Failed to read source mesh face-vertex UV section.");
            return result;
        }
        if (uvCount != expectedUvCount) {
            result.errors.emplace_back("Source mesh face-vertex UV count does not match face vertex count.");
            return result;
        }
        result.snapshot.faceVertexUvs.reserve(uvCount);
        for (std::size_t i = 0; i < uvCount; ++i) {
            SourceMeshUv uv;
            if (!readExpectedToken(in, "uv", result.errors) || !readUv(in, uv)) {
                result.errors.emplace_back("Failed to read source mesh face-vertex UV.");
                return result;
            }
            result.snapshot.faceVertexUvs.push_back(uv);
        }
    }

    std::size_t materialIndexCount = 0;
    if (!readExpectedToken(in, "faceShadingGroups", result.errors) || !(in >> materialIndexCount)) {
        result.errors.emplace_back("Failed to read source mesh face shading-group section.");
        return result;
    }
    if (!readExpectedToken(in, "m", result.errors)) {
        result.errors.emplace_back("Failed to read source mesh face shading-group indices.");
        return result;
    }
    result.snapshot.faceShadingGroups.reserve(materialIndexCount);
    for (std::size_t i = 0; i < materialIndexCount; ++i) {
        int shadingGroupIndex = 0;
        if (!(in >> shadingGroupIndex)) {
            result.errors.emplace_back("Failed to read source mesh face shading-group index.");
            return result;
        }
        result.snapshot.faceShadingGroups.push_back(shadingGroupIndex);
    }
    if (result.snapshot.faceShadingGroups.size() != result.snapshot.faces.size()) {
        result.errors.emplace_back("Source mesh face shading-group count does not match face count.");
        return result;
    }

    std::size_t shadingGroupCount = 0;
    if (!readExpectedToken(in, "shadingGroups", result.errors) || !(in >> shadingGroupCount)) {
        result.errors.emplace_back("Failed to read source mesh shading-group section.");
        return result;
    }
    result.snapshot.shadingGroups.reserve(shadingGroupCount);
    for (std::size_t i = 0; i < shadingGroupCount; ++i) {
        if (!readExpectedToken(in, "sg", result.errors)) {
            result.errors.emplace_back("Failed to read source mesh shading-group name.");
            return result;
        }
        result.snapshot.shadingGroups.push_back(readRestOfLine(in));
    }

    for (int shadingGroupIndex : result.snapshot.faceShadingGroups) {
        if (shadingGroupIndex < -1
            || (shadingGroupIndex >= 0
                && static_cast<std::size_t>(shadingGroupIndex) >= result.snapshot.shadingGroups.size())) {
            result.errors.emplace_back("Source mesh face shading-group index is out of range.");
            return result;
        }
    }

    result.ok = true;
    return result;
}

} // namespace bfx
