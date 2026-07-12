#include "bfx/SourceMeshSnapshot.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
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
    struct Segment {
        Vec3 start;
        Vec3 end;
    };
    std::vector<std::vector<Segment>> boundarySegments;
    std::vector<bool> coplanarExteriorPlanes;
};

bool polygonCoplanarWithPlane(
    const std::vector<PatchVertex>& polygon,
    const Plane& plane,
    double epsilon)
{
    return std::all_of(polygon.begin(), polygon.end(), [&](const PatchVertex& vertex) {
        return std::abs(plane.signedDistance(vertex.position)) <= epsilon;
    });
}

void collectBoundarySegments(
    ConvexClipDomain& domain,
    const std::vector<PatchVertex>& sourcePolygon,
    const std::vector<PatchVertex>& clippedPolygon,
    double epsilon)
{
    if (clippedPolygon.size() < 2) {
        return;
    }
    const double planeEpsilon = epsilon * 4.0;
    for (std::size_t planeIndex = 0; planeIndex < domain.planes.size(); ++planeIndex) {
        const Plane& plane = domain.planes[planeIndex];
        if (polygonCoplanarWithPlane(sourcePolygon, plane, planeEpsilon)) {
            if (clippedPolygon.size() >= 3) {
                domain.coplanarExteriorPlanes[planeIndex] = true;
            }
            continue;
        }
        for (std::size_t index = 0; index < clippedPolygon.size(); ++index) {
            const Vec3& start = clippedPolygon[index].position;
            const Vec3& end = clippedPolygon[(index + 1) % clippedPolygon.size()].position;
            if (std::abs(plane.signedDistance(start)) <= planeEpsilon
                && std::abs(plane.signedDistance(end)) <= planeEpsilon
                && distanceSquared(start, end) > epsilon * epsilon) {
                domain.boundarySegments[planeIndex].push_back({start, end});
            }
        }
    }
}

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

struct CapVertexKey {
    std::int64_t x = 0;
    std::int64_t y = 0;
    std::int64_t z = 0;

    bool operator<(const CapVertexKey& rhs) const
    {
        if (x != rhs.x) {
            return x < rhs.x;
        }
        if (y != rhs.y) {
            return y < rhs.y;
        }
        return z < rhs.z;
    }

    bool operator==(const CapVertexKey& rhs) const
    {
        return x == rhs.x && y == rhs.y && z == rhs.z;
    }
};

CapVertexKey capVertexKey(const Vec3& point, double epsilon)
{
    const double scale = 1.0 / std::max(epsilon, 1.0e-12);
    return {
        static_cast<std::int64_t>(std::llround(point.x * scale)),
        static_cast<std::int64_t>(std::llround(point.y * scale)),
        static_cast<std::int64_t>(std::llround(point.z * scale)),
    };
}

using CapEdgeKey = std::pair<CapVertexKey, CapVertexKey>;

CapEdgeKey capEdgeKey(CapVertexKey lhs, CapVertexKey rhs)
{
    if (rhs < lhs) {
        std::swap(lhs, rhs);
    }
    return {lhs, rhs};
}

Vec3 polygonNormal(const std::vector<Vec3>& polygon)
{
    Vec3 result;
    if (polygon.size() < 3) {
        return result;
    }
    for (std::size_t index = 0; index < polygon.size(); ++index) {
        result += cross(polygon[index], polygon[(index + 1) % polygon.size()]);
    }
    return normalized(result);
}

struct CapPoint2 {
    double x = 0.0;
    double y = 0.0;
};

CapPoint2 projectCapPoint(const Vec3& point, const Vec3& normal)
{
    const Vec3 absolute{std::abs(normal.x), std::abs(normal.y), std::abs(normal.z)};
    if (absolute.x >= absolute.y && absolute.x >= absolute.z) {
        return {point.y, point.z};
    }
    if (absolute.y >= absolute.z) {
        return {point.x, point.z};
    }
    return {point.x, point.y};
}

bool capLoopContainsPoint(
    const std::vector<Vec3>& loop,
    const Vec3& point,
    const Vec3& normal,
    double epsilon)
{
    if (loop.size() < 3) {
        return false;
    }
    const CapPoint2 test = projectCapPoint(point, normal);
    bool inside = false;
    for (std::size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++) {
        const CapPoint2 a = projectCapPoint(loop[i], normal);
        const CapPoint2 b = projectCapPoint(loop[j], normal);
        const double crossValue = (test.x - a.x) * (b.y - a.y) - (test.y - a.y) * (b.x - a.x);
        const double minX = std::min(a.x, b.x) - epsilon;
        const double maxX = std::max(a.x, b.x) + epsilon;
        const double minY = std::min(a.y, b.y) - epsilon;
        const double maxY = std::max(a.y, b.y) + epsilon;
        if (std::abs(crossValue) <= epsilon
            && test.x >= minX && test.x <= maxX
            && test.y >= minY && test.y <= maxY) {
            return true;
        }
        const bool crosses = (a.y > test.y) != (b.y > test.y);
        if (crosses) {
            const double hitX = (b.x - a.x) * (test.y - a.y) / (b.y - a.y) + a.x;
            if (test.x < hitX) {
                inside = !inside;
            }
        }
    }
    return inside;
}

double capOrientation(const CapPoint2& a, const CapPoint2& b, const CapPoint2& c)
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

bool capPointOnSegment(const CapPoint2& point, const CapPoint2& a, const CapPoint2& b, double epsilon)
{
    return std::abs(capOrientation(a, b, point)) <= epsilon
        && point.x >= std::min(a.x, b.x) - epsilon
        && point.x <= std::max(a.x, b.x) + epsilon
        && point.y >= std::min(a.y, b.y) - epsilon
        && point.y <= std::max(a.y, b.y) + epsilon;
}

bool capLoopsIntersect(
    const std::vector<Vec3>& lhs,
    const std::vector<Vec3>& rhs,
    const Vec3& normal,
    double epsilon)
{
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        const CapPoint2 a = projectCapPoint(lhs[i], normal);
        const CapPoint2 b = projectCapPoint(lhs[(i + 1) % lhs.size()], normal);
        for (std::size_t j = 0; j < rhs.size(); ++j) {
            const CapPoint2 c = projectCapPoint(rhs[j], normal);
            const CapPoint2 d = projectCapPoint(rhs[(j + 1) % rhs.size()], normal);
            const double abc = capOrientation(a, b, c);
            const double abd = capOrientation(a, b, d);
            const double cda = capOrientation(c, d, a);
            const double cdb = capOrientation(c, d, b);
            if (((abc > epsilon && abd < -epsilon) || (abc < -epsilon && abd > epsilon))
                && ((cda > epsilon && cdb < -epsilon) || (cda < -epsilon && cdb > epsilon))) {
                return true;
            }
            if (capPointOnSegment(c, a, b, epsilon)
                || capPointOnSegment(d, a, b, epsilon)
                || capPointOnSegment(a, c, d, epsilon)
                || capPointOnSegment(b, c, d, epsilon)) {
                return true;
            }
        }
    }
    return false;
}

void appendCapLoops(
    SourceMeshCaps& caps,
    const std::vector<ConvexClipDomain::Segment>& segments,
    const Plane& plane,
    std::size_t convexIndex,
    std::size_t planeIndex,
    double epsilon)
{
    const std::size_t faceCountBefore = caps.faces.size();
    std::map<CapVertexKey, Vec3> positions;
    std::map<CapVertexKey, std::vector<CapVertexKey>> adjacency;
    std::set<CapEdgeKey> unusedEdges;
    for (const ConvexClipDomain::Segment& segment : segments) {
        const CapVertexKey start = capVertexKey(segment.start, epsilon);
        const CapVertexKey end = capVertexKey(segment.end, epsilon);
        if (start == end) {
            continue;
        }
        const CapEdgeKey edge = capEdgeKey(start, end);
        if (!unusedEdges.insert(edge).second) {
            continue;
        }
        positions.emplace(start, segment.start);
        positions.emplace(end, segment.end);
        adjacency[start].push_back(end);
        adjacency[end].push_back(start);
    }

    std::size_t nonManifoldVertices = 0;
    for (const auto& entry : adjacency) {
        if (entry.second.size() != 2) {
            ++nonManifoldVertices;
        }
    }
    caps.nonManifoldVertexCount += nonManifoldVertices;

    while (!unusedEdges.empty()) {
        const CapEdgeKey firstEdge = *unusedEdges.begin();
        unusedEdges.erase(unusedEdges.begin());
        const CapVertexKey start = firstEdge.first;
        CapVertexKey previous = start;
        CapVertexKey current = firstEdge.second;
        std::vector<CapVertexKey> loopKeys = {start, current};

        while (!(current == start)) {
            const auto found = adjacency.find(current);
            if (found == adjacency.end()) {
                break;
            }
            bool advanced = false;
            for (const CapVertexKey& next : found->second) {
                if (next == previous) {
                    continue;
                }
                const CapEdgeKey edge = capEdgeKey(current, next);
                const auto edgeIt = unusedEdges.find(edge);
                if (edgeIt == unusedEdges.end()) {
                    continue;
                }
                unusedEdges.erase(edgeIt);
                previous = current;
                current = next;
                if (!(current == start)) {
                    loopKeys.push_back(current);
                }
                advanced = true;
                break;
            }
            if (!advanced) {
                break;
            }
        }

        if (!(current == start) || loopKeys.size() < 3) {
            ++caps.openChainCount;
            continue;
        }

        SourceMeshCapFace cap;
        cap.normal = plane.normal;
        cap.convexIndex = convexIndex;
        cap.planeIndex = planeIndex;
        cap.vertices.reserve(loopKeys.size());
        for (const CapVertexKey& key : loopKeys) {
            cap.vertices.push_back(positions.at(key));
        }
        if (dot(polygonNormal(cap.vertices), cap.normal) < 0.0) {
            std::reverse(cap.vertices.begin(), cap.vertices.end());
        }
        const double area = polygonArea(cap.vertices);
        if (area <= epsilon * epsilon) {
            continue;
        }
        caps.surfaceArea += area;
        caps.faces.push_back(std::move(cap));
    }
    const std::size_t createdFaceCount = caps.faces.size() - faceCountBefore;
    if (createdFaceCount > 1) {
        bool nested = false;
        bool intersecting = false;
        for (std::size_t i = faceCountBefore; i < caps.faces.size(); ++i) {
            for (std::size_t j = i + 1; j < caps.faces.size(); ++j) {
                if (caps.faces[i].vertices.empty() || caps.faces[j].vertices.empty()) {
                    continue;
                }
                if (capLoopContainsPoint(
                        caps.faces[j].vertices,
                        caps.faces[i].vertices.front(),
                        plane.normal,
                        epsilon * 4.0)
                    || capLoopContainsPoint(
                        caps.faces[i].vertices,
                        caps.faces[j].vertices.front(),
                        plane.normal,
                        epsilon * 4.0)) {
                    nested = true;
                } else if (capLoopsIntersect(
                        caps.faces[i].vertices,
                        caps.faces[j].vertices,
                        plane.normal,
                        epsilon * 4.0)) {
                    intersecting = true;
                }
            }
        }
        if (nested) {
            ++caps.holedLoopSetCount;
        }
        if (intersecting) {
            ++caps.ambiguousLoopSetCount;
        }
    }
}

bool capPlaneTouchesSibling(
    const SourceMeshCapFace& cap,
    const std::vector<ConvexPolyhedron>& convexes,
    double epsilon)
{
    if (cap.convexIndex >= convexes.size()) {
        return false;
    }
    const ConvexPolyhedron& source = convexes[cap.convexIndex];
    if (cap.planeIndex >= source.faces.size()) {
        return false;
    }
    const Face& sourceFace = source.faces[cap.planeIndex];
    for (std::size_t siblingIndex = 0; siblingIndex < convexes.size(); ++siblingIndex) {
        if (siblingIndex == cap.convexIndex) {
            continue;
        }
        const ConvexPolyhedron& sibling = convexes[siblingIndex];
        for (const Face& siblingFace : sibling.faces) {
            if (coplanarOpposingFacesOverlapWithArea(
                    source,
                    sourceFace,
                    sibling,
                    siblingFace,
                    epsilon)) {
                return true;
            }
        }
    }
    return false;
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

void appendBoundaryFanCaps(
    const SourceMeshPatch& patch,
    SourceMeshCaps& caps,
    double epsilon)
{
    if (patch.faces.empty()) {
        return;
    }

    std::map<CapVertexKey, Vec3> positions;
    std::map<CapEdgeKey, int> edgeUses;
    std::map<CapEdgeKey, std::pair<CapVertexKey, CapVertexKey>> edgeDirections;
    for (const SourceMeshFace& face : patch.faces) {
        if (face.vertices.size() < 3) {
            continue;
        }
        std::vector<CapVertexKey> keys;
        keys.reserve(face.vertices.size());
        for (std::size_t vertexIndex : face.vertices) {
            if (vertexIndex >= patch.vertices.size()) {
                keys.clear();
                break;
            }
            const Vec3& position = patch.vertices[vertexIndex];
            const CapVertexKey key = capVertexKey(position, epsilon);
            positions.emplace(key, position);
            if (keys.empty() || !(keys.back() == key)) {
                keys.push_back(key);
            }
        }
        if (keys.size() > 1 && keys.front() == keys.back()) {
            keys.pop_back();
        }
        if (keys.size() < 3) {
            continue;
        }
        for (std::size_t index = 0; index < keys.size(); ++index) {
            const CapVertexKey start = keys[index];
            const CapVertexKey end = keys[(index + 1) % keys.size()];
            const CapEdgeKey edge = capEdgeKey(start, end);
            ++edgeUses[edge];
            edgeDirections[edge] = {start, end};
        }
    }

    std::map<CapVertexKey, std::vector<CapVertexKey>> outgoing;
    std::map<CapVertexKey, std::size_t> incomingCount;
    std::set<CapEdgeKey> unusedEdges;
    for (const auto& [edge, uses] : edgeUses) {
        if (uses != 1) {
            continue;
        }
        const auto& directed = edgeDirections.at(edge);
        outgoing[directed.first].push_back(directed.second);
        ++incomingCount[directed.second];
        unusedEdges.insert({directed.first, directed.second});
    }
    std::set<CapVertexKey> boundaryVertices;
    for (const auto& [vertex, neighbors] : outgoing) {
        boundaryVertices.insert(vertex);
        boundaryVertices.insert(neighbors.begin(), neighbors.end());
    }
    for (const CapVertexKey& vertex : boundaryVertices) {
        const std::size_t outgoingDegree = outgoing[vertex].size();
        const std::size_t incomingDegree = incomingCount[vertex];
        if (outgoingDegree == 0 || outgoingDegree != incomingDegree) {
            ++caps.nonManifoldVertexCount;
        }
    }

    while (!unusedEdges.empty()) {
        const CapEdgeKey firstEdge = *unusedEdges.begin();
        unusedEdges.erase(unusedEdges.begin());
        const CapVertexKey start = firstEdge.first;
        CapVertexKey current = firstEdge.second;
        std::vector<CapVertexKey> loop{start, current};
        while (!(current == start)) {
            bool advanced = false;
            const auto found = outgoing.find(current);
            if (found != outgoing.end()) {
                for (const CapVertexKey& next : found->second) {
                    const CapEdgeKey edge{current, next};
                    const auto edgeIt = unusedEdges.find(edge);
                    if (edgeIt == unusedEdges.end()) {
                        continue;
                    }
                    unusedEdges.erase(edgeIt);
                    current = next;
                    if (!(current == start)) {
                        loop.push_back(current);
                    }
                    advanced = true;
                    break;
                }
            }
            if (!advanced) {
                break;
            }
        }
        if (!(current == start) || loop.size() < 3) {
            ++caps.openChainCount;
            continue;
        }

        Vec3 center;
        for (const CapVertexKey& key : loop) {
            center += positions.at(key);
        }
        center = center / static_cast<double>(loop.size());
        for (std::size_t index = 0; index < loop.size(); ++index) {
            const Vec3& startPosition = positions.at(loop[index]);
            const Vec3& endPosition = positions.at(loop[(index + 1) % loop.size()]);
            SourceMeshCapFace cap;
            // Reverse the exterior boundary direction. Each triangle then uses
            // the boundary edge once and the center spokes twice across the fan.
            cap.vertices = {endPosition, startPosition, center};
            cap.normal = polygonNormal(cap.vertices);
            const double area = polygonArea(cap.vertices);
            if (area <= epsilon * epsilon) {
                continue;
            }
            caps.surfaceArea += area;
            caps.faces.push_back(std::move(cap));
        }
    }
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
    return extractSourceMeshShardSurface(snapshot, convexes, epsilon).exterior;
}

SourceMeshShardSurface extractSourceMeshShardSurface(
    const SourceMeshSnapshot& snapshot,
    const std::vector<ConvexPolyhedron>& convexes,
    double epsilon)
{
    SourceMeshShardSurface result;
    SourceMeshPatch& patch = result.exterior;
    std::set<int> uniqueMaterials;
    std::vector<ConvexClipDomain> clipDomains;
    clipDomains.reserve(convexes.size());
    for (const ConvexPolyhedron& convex : convexes) {
        clipDomains.push_back({bfx::bounds(convex), facePlanes(convex)});
        clipDomains.back().boundarySegments.resize(clipDomains.back().planes.size());
        clipDomains.back().coplanarExteriorPlanes.resize(clipDomains.back().planes.size(), false);
        for (std::size_t planeIndex = 0; planeIndex < clipDomains.back().planes.size(); ++planeIndex) {
            const Plane& plane = clipDomains.back().planes[planeIndex];
            const bool supportsWholeSource = std::all_of(
                snapshot.vertices.begin(),
                snapshot.vertices.end(),
                [&](const Vec3& vertex) {
                    return plane.signedDistance(vertex) <= epsilon * 8.0;
                });
            if (supportsWholeSource) {
                // A prepared convex-hull face bounds the original object; it is
                // exterior, not a fracture cut that needs a concrete cap. This
                // matters when a smooth source is represented by a faceted
                // A convex decomposition hull may not be coplanar with the source
                // triangles even though the entire source lies behind them.
                clipDomains.back().coplanarExteriorPlanes[planeIndex] = true;
            }
        }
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
        for (ConvexClipDomain& candidate : clipDomains) {
            if (!patchBoundsOverlap(polygonBounds, candidate.bounds, epsilon)) {
                continue;
            }
            const std::vector<PatchVertex> clipped = clipPolygonToPlanes(polygon, candidate.planes, epsilon);
            collectBoundarySegments(candidate, polygon, clipped, epsilon);
            appendPatchPolygon(patch, clipped, faceIndex, materialIndex);
        }
        if (patch.faces.size() > faceCountBefore && materialIndex >= 0) {
            uniqueMaterials.insert(materialIndex);
        }
    }

    patch.uniqueMaterialCount = uniqueMaterials.size();
    // Close the boundary of the complete clipped source surface. A cap assembled
    // independently on one convex plane misses the edges contributed by adjacent
    // planes (the common sphere/cylinder case), producing open chains and forcing
    // the Maya layer to display voxel proxies. Boundary fans use the real clipped
    // surface boundary and therefore remain closed at multi-plane corners.
    appendBoundaryFanCaps(patch, result.caps, epsilon);
    return result;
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
