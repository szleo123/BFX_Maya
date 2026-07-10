#include "bfx/Geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace bfx {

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
