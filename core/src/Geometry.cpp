#include "bfx/Geometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace bfx {
namespace {

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};

std::vector<Vec2> projectedFacePolygon(
    const ConvexPolyhedron& polyhedron,
    const Face& face,
    const Vec3& planeNormal)
{
    const Vec3 absNormal{std::abs(planeNormal.x), std::abs(planeNormal.y), std::abs(planeNormal.z)};
    int droppedAxis = 2;
    if (absNormal.x >= absNormal.y && absNormal.x >= absNormal.z) {
        droppedAxis = 0;
    } else if (absNormal.y >= absNormal.x && absNormal.y >= absNormal.z) {
        droppedAxis = 1;
    }

    std::vector<Vec2> polygon;
    polygon.reserve(face.vertices.size());
    for (std::size_t vertexIndex : face.vertices) {
        const Vec3& vertex = polyhedron.vertices[vertexIndex];
        if (droppedAxis == 0) {
            polygon.push_back({vertex.y, vertex.z});
        } else if (droppedAxis == 1) {
            polygon.push_back({vertex.x, vertex.z});
        } else {
            polygon.push_back({vertex.x, vertex.y});
        }
    }
    return polygon;
}

bool hasSeparatingAxis(
    const std::vector<Vec2>& axisSource,
    const std::vector<Vec2>& lhs,
    const std::vector<Vec2>& rhs,
    double epsilon)
{
    for (std::size_t i = 0; i < axisSource.size(); ++i) {
        const Vec2& a = axisSource[i];
        const Vec2& b = axisSource[(i + 1) % axisSource.size()];
        const double edgeX = b.x - a.x;
        const double edgeY = b.y - a.y;
        const double axisLength = std::sqrt(edgeX * edgeX + edgeY * edgeY);
        if (axisLength <= epsilon) {
            continue;
        }
        const Vec2 axis{-edgeY / axisLength, edgeX / axisLength};

        auto interval = [&](const std::vector<Vec2>& polygon) {
            double low = std::numeric_limits<double>::max();
            double high = std::numeric_limits<double>::lowest();
            for (const Vec2& point : polygon) {
                const double projection = point.x * axis.x + point.y * axis.y;
                low = std::min(low, projection);
                high = std::max(high, projection);
            }
            return std::array<double, 2>{low, high};
        };

        const std::array<double, 2> lhsInterval = interval(lhs);
        const std::array<double, 2> rhsInterval = interval(rhs);
        if (std::min(lhsInterval[1], rhsInterval[1])
            - std::max(lhsInterval[0], rhsInterval[0]) <= epsilon) {
            return true;
        }
    }
    return false;
}

} // namespace

Vec3& Vec3::operator+=(const Vec3& rhs)
{
    x += rhs.x;
    y += rhs.y;
    z += rhs.z;
    return *this;
}

Vec3& Vec3::operator-=(const Vec3& rhs)
{
    x -= rhs.x;
    y -= rhs.y;
    z -= rhs.z;
    return *this;
}

Vec3& Vec3::operator*=(double scale)
{
    x *= scale;
    y *= scale;
    z *= scale;
    return *this;
}

Plane Plane::fromPointNormal(const Vec3& point, const Vec3& normal)
{
    const Vec3 n = normalized(normal);
    return {n, -dot(n, point)};
}

double Plane::signedDistance(const Vec3& point) const
{
    return dot(normal, point) + offset;
}

double dot(const Vec3& lhs, const Vec3& rhs)
{
    return lhs.x * rhs.x + lhs.y * rhs.y + lhs.z * rhs.z;
}

Vec3 cross(const Vec3& lhs, const Vec3& rhs)
{
    return {
        lhs.y * rhs.z - lhs.z * rhs.y,
        lhs.z * rhs.x - lhs.x * rhs.z,
        lhs.x * rhs.y - lhs.y * rhs.x,
    };
}

double length(const Vec3& value)
{
    return std::sqrt(dot(value, value));
}

Vec3 normalized(const Vec3& value)
{
    const double len = length(value);
    if (len <= std::numeric_limits<double>::epsilon()) {
        return {};
    }
    return value / len;
}

double distanceSquared(const Vec3& lhs, const Vec3& rhs)
{
    const Vec3 delta = lhs - rhs;
    return dot(delta, delta);
}

Vec3 centroid(const ConvexPolyhedron& polyhedron)
{
    Vec3 result;
    if (polyhedron.vertices.empty()) {
        return result;
    }

    for (const Vec3& vertex : polyhedron.vertices) {
        result += vertex;
    }
    return result / static_cast<double>(polyhedron.vertices.size());
}

Bounds bounds(const ConvexPolyhedron& polyhedron)
{
    Bounds result;
    if (polyhedron.vertices.empty()) {
        return result;
    }

    result.min = polyhedron.vertices.front();
    result.max = polyhedron.vertices.front();
    for (const Vec3& vertex : polyhedron.vertices) {
        result.min.x = std::min(result.min.x, vertex.x);
        result.min.y = std::min(result.min.y, vertex.y);
        result.min.z = std::min(result.min.z, vertex.z);
        result.max.x = std::max(result.max.x, vertex.x);
        result.max.y = std::max(result.max.y, vertex.y);
        result.max.z = std::max(result.max.z, vertex.z);
    }
    return result;
}

double volume(const ConvexPolyhedron& polyhedron)
{
    double signedVolume = 0.0;
    for (const Face& face : polyhedron.faces) {
        if (face.vertices.size() < 3) {
            continue;
        }

        const Vec3& origin = polyhedron.vertices[face.vertices[0]];
        for (std::size_t i = 1; i + 1 < face.vertices.size(); ++i) {
            const Vec3& a = polyhedron.vertices[face.vertices[i]];
            const Vec3& b = polyhedron.vertices[face.vertices[i + 1]];
            signedVolume += dot(origin, cross(a, b)) / 6.0;
        }
    }
    return std::abs(signedVolume);
}

void orientFacesOutward(ConvexPolyhedron& polyhedron)
{
    const Vec3 center = centroid(polyhedron);
    for (Face& face : polyhedron.faces) {
        if (face.vertices.size() < 3) {
            continue;
        }

        const Vec3& a = polyhedron.vertices[face.vertices[0]];
        const Vec3& b = polyhedron.vertices[face.vertices[1]];
        const Vec3& c = polyhedron.vertices[face.vertices[2]];
        const Vec3 normal = cross(b - a, c - a);

        Vec3 faceCenter;
        for (std::size_t index : face.vertices) {
            faceCenter += polyhedron.vertices[index];
        }
        faceCenter = faceCenter / static_cast<double>(face.vertices.size());

        if (dot(normal, faceCenter - center) < 0.0) {
            std::reverse(face.vertices.begin(), face.vertices.end());
        }
    }
}

Plane facePlane(const ConvexPolyhedron& polyhedron, const Face& face)
{
    if (face.vertices.size() < 3) {
        return {};
    }

    const Vec3& a = polyhedron.vertices[face.vertices[0]];
    const Vec3& b = polyhedron.vertices[face.vertices[1]];
    const Vec3& c = polyhedron.vertices[face.vertices[2]];
    return Plane::fromPointNormal(a, cross(b - a, c - a));
}

std::vector<Plane> facePlanes(const ConvexPolyhedron& polyhedron)
{
    std::vector<Plane> planes;
    planes.reserve(polyhedron.faces.size());
    for (const Face& face : polyhedron.faces) {
        if (face.vertices.size() >= 3) {
            planes.push_back(facePlane(polyhedron, face));
        }
    }
    return planes;
}

bool coplanarOpposingFacesOverlapWithArea(
    const ConvexPolyhedron& lhsPolyhedron,
    const Face& lhsFace,
    const ConvexPolyhedron& rhsPolyhedron,
    const Face& rhsFace,
    double epsilon)
{
    if (lhsFace.vertices.size() < 3 || rhsFace.vertices.size() < 3) {
        return false;
    }

    const Plane lhsPlane = facePlane(lhsPolyhedron, lhsFace);
    const Plane rhsPlane = facePlane(rhsPolyhedron, rhsFace);
    if (dot(lhsPlane.normal, rhsPlane.normal) > -1.0 + epsilon
        || std::abs(lhsPlane.offset + rhsPlane.offset) > epsilon) {
        return false;
    }

    const std::vector<Vec2> lhsPolygon = projectedFacePolygon(lhsPolyhedron, lhsFace, lhsPlane.normal);
    const std::vector<Vec2> rhsPolygon = projectedFacePolygon(rhsPolyhedron, rhsFace, lhsPlane.normal);
    return !hasSeparatingAxis(lhsPolygon, lhsPolygon, rhsPolygon, epsilon)
        && !hasSeparatingAxis(rhsPolygon, lhsPolygon, rhsPolygon, epsilon);
}

bool triangleIntersectsBounds(
    const Vec3& a,
    const Vec3& b,
    const Vec3& c,
    const Bounds& box,
    double epsilon)
{
    const Vec3 center = (box.min + box.max) * 0.5;
    const Vec3 half = (box.max - box.min) * 0.5;
    const Vec3 vertices[3] = {a - center, b - center, c - center};
    const Vec3 edges[3] = {
        vertices[1] - vertices[0],
        vertices[2] - vertices[1],
        vertices[0] - vertices[2],
    };

    const auto separated = [&](const Vec3& axis) {
        if (dot(axis, axis) <= epsilon * epsilon) {
            return false;
        }
        const double p0 = dot(vertices[0], axis);
        const double p1 = dot(vertices[1], axis);
        const double p2 = dot(vertices[2], axis);
        const double triangleMin = std::min({p0, p1, p2});
        const double triangleMax = std::max({p0, p1, p2});
        const double radius = half.x * std::abs(axis.x)
            + half.y * std::abs(axis.y)
            + half.z * std::abs(axis.z);
        return triangleMin > radius + epsilon || triangleMax < -radius - epsilon;
    };

    const Vec3 boxAxes[3] = {
        {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0},
        {0.0, 0.0, 1.0},
    };
    for (const Vec3& axis : boxAxes) {
        if (separated(axis)) {
            return false;
        }
    }
    if (separated(cross(edges[0], edges[1]))) {
        return false;
    }
    for (const Vec3& edge : edges) {
        for (const Vec3& axis : boxAxes) {
            if (separated(cross(edge, axis))) {
                return false;
            }
        }
    }
    return true;
}

ConvexPolyhedron makeBox(const Bounds& box)
{
    ConvexPolyhedron result;
    result.vertices = {
        {box.min.x, box.min.y, box.min.z},
        {box.max.x, box.min.y, box.min.z},
        {box.max.x, box.max.y, box.min.z},
        {box.min.x, box.max.y, box.min.z},
        {box.min.x, box.min.y, box.max.z},
        {box.max.x, box.min.y, box.max.z},
        {box.max.x, box.max.y, box.max.z},
        {box.min.x, box.max.y, box.max.z},
    };
    result.faces = {
        {{0, 3, 2, 1}},
        {{4, 5, 6, 7}},
        {{0, 1, 5, 4}},
        {{1, 2, 6, 5}},
        {{2, 3, 7, 6}},
        {{3, 0, 4, 7}},
    };
    orientFacesOutward(result);
    return result;
}

} // namespace bfx
