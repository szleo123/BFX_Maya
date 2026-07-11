#include "bfx/ConvexClipper.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace bfx {
namespace {

struct VertexKey {
    std::int64_t x = 0;
    std::int64_t y = 0;
    std::int64_t z = 0;

    bool operator<(const VertexKey& rhs) const
    {
        if (x != rhs.x) {
            return x < rhs.x;
        }
        if (y != rhs.y) {
            return y < rhs.y;
        }
        return z < rhs.z;
    }
};

VertexKey makeKey(const Vec3& point, double epsilon)
{
    const double scale = 1.0 / epsilon;
    return {
        static_cast<std::int64_t>(std::llround(point.x * scale)),
        static_cast<std::int64_t>(std::llround(point.y * scale)),
        static_cast<std::int64_t>(std::llround(point.z * scale)),
    };
}

std::size_t addVertex(
    ConvexPolyhedron& polyhedron,
    std::map<VertexKey, std::size_t>& vertexMap,
    const Vec3& point,
    double epsilon)
{
    const VertexKey key = makeKey(point, epsilon);
    const auto found = vertexMap.find(key);
    if (found != vertexMap.end()) {
        return found->second;
    }

    const std::size_t index = polyhedron.vertices.size();
    polyhedron.vertices.push_back(point);
    vertexMap.emplace(key, index);
    return index;
}

Vec3 intersectionPoint(const Vec3& a, const Vec3& b, double da, double db)
{
    const double denom = da - db;
    if (std::abs(denom) <= 1.0e-14) {
        return a;
    }
    const double t = da / denom;
    return a + (b - a) * t;
}

void appendUniquePoint(std::vector<Vec3>& points, const Vec3& point, double epsilon)
{
    const double epsilon2 = epsilon * epsilon * 16.0;
    for (const Vec3& existing : points) {
        if (distanceSquared(existing, point) <= epsilon2) {
            return;
        }
    }
    points.push_back(point);
}

std::vector<Vec3> clipFacePolygon(
    const std::vector<Vec3>& polygon,
    const Plane& plane,
    double epsilon,
    std::vector<Vec3>& capPoints)
{
    std::vector<Vec3> output;
    if (polygon.empty()) {
        return output;
    }

    Vec3 previous = polygon.back();
    double previousDistance = plane.signedDistance(previous);
    bool previousInside = previousDistance <= epsilon;

    for (const Vec3& current : polygon) {
        const double currentDistance = plane.signedDistance(current);
        const bool currentInside = currentDistance <= epsilon;

        if (currentInside != previousInside) {
            const Vec3 hit = intersectionPoint(previous, current, previousDistance, currentDistance);
            output.push_back(hit);
            appendUniquePoint(capPoints, hit, epsilon);
        }

        if (currentInside) {
            output.push_back(current);
        }

        previous = current;
        previousDistance = currentDistance;
        previousInside = currentInside;
    }

    return output;
}

std::vector<Vec3> sortedCapPolygon(std::vector<Vec3> points, const Plane& plane)
{
    Vec3 center;
    for (const Vec3& point : points) {
        center += point;
    }
    center = center / static_cast<double>(points.size());

    Vec3 reference = std::abs(plane.normal.x) < 0.8 ? Vec3{1.0, 0.0, 0.0} : Vec3{0.0, 1.0, 0.0};
    Vec3 axisU = normalized(cross(reference, plane.normal));
    Vec3 axisV = cross(plane.normal, axisU);

    std::sort(points.begin(), points.end(), [&](const Vec3& lhs, const Vec3& rhs) {
        const Vec3 dl = lhs - center;
        const Vec3 dr = rhs - center;
        const double al = std::atan2(dot(dl, axisV), dot(dl, axisU));
        const double ar = std::atan2(dot(dr, axisV), dot(dr, axisU));
        return al < ar;
    });

    return points;
}

using EdgeKey = std::pair<std::size_t, std::size_t>;

EdgeKey edgeKey(std::size_t lhs, std::size_t rhs)
{
    return lhs < rhs ? EdgeKey{lhs, rhs} : EdgeKey{rhs, lhs};
}

void closeBoundaryLoops(ConvexPolyhedron& polyhedron)
{
    std::map<EdgeKey, int> edgeUseCount;
    for (const Face& face : polyhedron.faces) {
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            ++edgeUseCount[edgeKey(
                face.vertices[i],
                face.vertices[(i + 1) % face.vertices.size()])];
        }
    }

    std::map<std::size_t, std::vector<std::size_t>> adjacency;
    std::set<EdgeKey> unused;
    for (const auto& [edge, count] : edgeUseCount) {
        if (count == 1) {
            adjacency[edge.first].push_back(edge.second);
            adjacency[edge.second].push_back(edge.first);
            unused.insert(edge);
        }
    }
    for (const auto& [vertex, neighbors] : adjacency) {
        (void)vertex;
        if (neighbors.size() != 2) {
            return;
        }
    }

    while (!unused.empty()) {
        const EdgeKey first = *unused.begin();
        unused.erase(unused.begin());
        const std::size_t start = first.first;
        std::size_t previous = start;
        std::size_t current = first.second;
        std::vector<std::size_t> loop{start, current};
        while (current != start) {
            bool advanced = false;
            for (std::size_t next : adjacency[current]) {
                if (next == previous) {
                    continue;
                }
                const EdgeKey candidate = edgeKey(current, next);
                const auto found = unused.find(candidate);
                if (found == unused.end()) {
                    continue;
                }
                unused.erase(found);
                previous = current;
                current = next;
                if (current != start) {
                    loop.push_back(current);
                }
                advanced = true;
                break;
            }
            if (!advanced) {
                return;
            }
        }
        if (loop.size() >= 3) {
            polyhedron.faces.push_back({std::move(loop)});
        }
    }
}

} // namespace

ClipResult clipConvexByPlane(
    const ConvexPolyhedron& input,
    const Plane& clippingPlane,
    const ClipOptions& options)
{
    ClipResult result;
    const double epsilon = std::max(options.epsilon, 1.0e-12);
    std::map<VertexKey, std::size_t> vertexMap;
    std::vector<Vec3> capPoints;

    for (const Face& face : input.faces) {
        std::vector<Vec3> polygon;
        polygon.reserve(face.vertices.size());
        for (std::size_t index : face.vertices) {
            polygon.push_back(input.vertices[index]);
        }

        std::vector<Vec3> clipped = clipFacePolygon(polygon, clippingPlane, epsilon, capPoints);
        if (clipped.size() < 3) {
            continue;
        }

        Face outFace;
        outFace.vertices.reserve(clipped.size());
        for (const Vec3& point : clipped) {
            const std::size_t index = addVertex(result.polyhedron, vertexMap, point, epsilon);
            if (outFace.vertices.empty() || outFace.vertices.back() != index) {
                outFace.vertices.push_back(index);
            }
        }
        if (outFace.vertices.size() > 1
            && outFace.vertices.front() == outFace.vertices.back()) {
            outFace.vertices.pop_back();
        }
        if (outFace.vertices.size() >= 3) {
            result.polyhedron.faces.push_back(std::move(outFace));
        }
    }

    if (capPoints.size() >= 3) {
        std::vector<Vec3> cap = sortedCapPolygon(capPoints, clippingPlane);
        Face capFace;
        capFace.vertices.reserve(cap.size());
        for (const Vec3& point : cap) {
            capFace.vertices.push_back(addVertex(result.polyhedron, vertexMap, point, epsilon));
        }
        result.polyhedron.faces.push_back(std::move(capFace));
    }

    result.empty = result.polyhedron.vertices.empty() || result.polyhedron.faces.empty();
    if (!result.empty) {
        closeBoundaryLoops(result.polyhedron);
        orientFacesOutward(result.polyhedron);
        result.empty = volume(result.polyhedron) <= epsilon;
    }

    return result;
}

ClipResult clipConvexByConvex(
    const ConvexPolyhedron& input,
    const ConvexPolyhedron& clippingConvex,
    const ClipOptions& options)
{
    ClipResult current;
    current.polyhedron = input;
    current.empty = input.vertices.empty() || input.faces.empty();
    if (current.empty) {
        return current;
    }

    for (const Plane& plane : facePlanes(clippingConvex)) {
        current = clipConvexByPlane(current.polyhedron, plane, options);
        if (current.empty) {
            return current;
        }
    }

    return current;
}

} // namespace bfx
