#pragma once

#include <cstddef>
#include <vector>

namespace bfx {

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    constexpr Vec3() = default;
    constexpr Vec3(double vx, double vy, double vz) : x(vx), y(vy), z(vz) {}

    constexpr Vec3 operator+(const Vec3& rhs) const { return {x + rhs.x, y + rhs.y, z + rhs.z}; }
    constexpr Vec3 operator-(const Vec3& rhs) const { return {x - rhs.x, y - rhs.y, z - rhs.z}; }
    constexpr Vec3 operator-() const { return {-x, -y, -z}; }
    constexpr Vec3 operator*(double scale) const { return {x * scale, y * scale, z * scale}; }
    constexpr Vec3 operator/(double scale) const { return {x / scale, y / scale, z / scale}; }

    Vec3& operator+=(const Vec3& rhs);
    Vec3& operator-=(const Vec3& rhs);
    Vec3& operator*=(double scale);
};

struct Plane {
    Vec3 normal;
    double offset = 0.0;

    constexpr Plane() = default;
    constexpr Plane(Vec3 n, double d) : normal(n), offset(d) {}

    static Plane fromPointNormal(const Vec3& point, const Vec3& normal);
    double signedDistance(const Vec3& point) const;
};

struct Bounds {
    Vec3 min;
    Vec3 max;
};

struct Face {
    std::vector<std::size_t> vertices;
};

struct ConvexPolyhedron {
    std::vector<Vec3> vertices;
    std::vector<Face> faces;
};

double dot(const Vec3& lhs, const Vec3& rhs);
Vec3 cross(const Vec3& lhs, const Vec3& rhs);
double length(const Vec3& value);
Vec3 normalized(const Vec3& value);
double distanceSquared(const Vec3& lhs, const Vec3& rhs);

Vec3 centroid(const ConvexPolyhedron& polyhedron);
Bounds bounds(const ConvexPolyhedron& polyhedron);
double volume(const ConvexPolyhedron& polyhedron);
void orientFacesOutward(ConvexPolyhedron& polyhedron);
Plane facePlane(const ConvexPolyhedron& polyhedron, const Face& face);
std::vector<Plane> facePlanes(const ConvexPolyhedron& polyhedron);
bool coplanarOpposingFacesOverlapWithArea(
    const ConvexPolyhedron& lhsPolyhedron,
    const Face& lhsFace,
    const ConvexPolyhedron& rhsPolyhedron,
    const Face& rhsFace,
    double epsilon = 1.0e-8);
bool triangleIntersectsBounds(
    const Vec3& a,
    const Vec3& b,
    const Vec3& c,
    const Bounds& bounds,
    double epsilon = 1.0e-9);

ConvexPolyhedron makeBox(const Bounds& bounds);

} // namespace bfx
