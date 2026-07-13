#include "bfx/VisualSolid.h"
#include "bfx/SourceMeshSnapshot.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

#if BFX_HAS_MANIFOLD
#include <manifold/manifold.h>
#endif

namespace bfx {

const char* solidStatusName(SolidStatus status)
{
    switch (status) {
    case SolidStatus::Ok: return "ok";
    case SolidStatus::Empty: return "empty";
    case SolidStatus::BackendUnavailable: return "backend unavailable";
    case SolidStatus::NonFiniteVertex: return "non-finite vertex";
    case SolidStatus::NotManifold: return "not manifold";
    case SolidStatus::InvalidMesh: return "invalid mesh";
    case SolidStatus::BooleanFailed: return "boolean failed";
    }
    return "unknown";
}

struct VisualSolid::Impl {
    SolidStatus status = SolidStatus::InvalidMesh;
#if BFX_HAS_MANIFOLD
    manifold::Manifold value;
#endif
};

VisualSolid::VisualSolid() = default;
VisualSolid::VisualSolid(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}

bool VisualSolid::valid() const { return impl_ && impl_->status == SolidStatus::Ok; }
bool VisualSolid::empty() const
{
#if BFX_HAS_MANIFOLD
    return !valid() || impl_->value.IsEmpty();
#else
    return true;
#endif
}
SolidStatus VisualSolid::status() const
{
    return impl_ ? impl_->status : SolidStatus::InvalidMesh;
}
double VisualSolid::volume() const
{
#if BFX_HAS_MANIFOLD
    return valid() ? impl_->value.Volume() : 0.0;
#else
    return 0.0;
#endif
}
double VisualSolid::surfaceArea() const
{
#if BFX_HAS_MANIFOLD
    return valid() ? impl_->value.SurfaceArea() : 0.0;
#else
    return 0.0;
#endif
}
std::size_t VisualSolid::triangleCount() const
{
#if BFX_HAS_MANIFOLD
    return valid() ? impl_->value.NumTri() : 0;
#else
    return 0;
#endif
}
std::uint32_t VisualSolid::originalId() const
{
#if BFX_HAS_MANIFOLD
    return valid() ? static_cast<std::uint32_t>(impl_->value.OriginalID()) : 0;
#else
    return 0;
#endif
}

#if BFX_HAS_MANIFOLD
namespace {

SolidTriangleMesh triangleMeshFromManifold(const manifold::Manifold& solid)
{
    SolidTriangleMesh result;
    const manifold::MeshGL64 output = solid.GetMeshGL64();
    result.vertices.reserve(output.NumVert());
    for (std::size_t i = 0; i < output.NumVert(); ++i) {
        const auto p = output.GetVertPos(i);
        result.vertices.push_back({p.x, p.y, p.z});
    }
    result.triangles.reserve(output.NumTri());
    result.triangleOriginalIds.reserve(output.NumTri());
    std::size_t run = 0;
    for (std::size_t i = 0; i < output.NumTri(); ++i) {
        while (run + 1 < output.runIndex.size() &&
               3 * i >= static_cast<std::size_t>(output.runIndex[run + 1])) {
            ++run;
        }
        const auto tri = output.GetTriVerts(i);
        result.triangles.push_back({
            static_cast<std::uint32_t>(tri.x),
            static_cast<std::uint32_t>(tri.y),
            static_cast<std::uint32_t>(tri.z),
        });
        const std::uint32_t id = run < output.runOriginalID.size()
            ? output.runOriginalID[run]
            : 0;
        result.triangleOriginalIds.push_back(id);
    }
    return result;
}

} // namespace
#endif

SolidTriangleMesh VisualSolid::mesh() const
{
#if BFX_HAS_MANIFOLD
    return valid() ? triangleMeshFromManifold(impl_->value) : SolidTriangleMesh{};
#else
    return {};
#endif
}

SolidTriangleMesh VisualSolid::collisionMesh(std::size_t targetTriangles) const
{
#if BFX_HAS_MANIFOLD
    if (!valid()) return {};
    const std::size_t sourceTriangles = impl_->value.NumTri();
    if (targetTriangles == 0 || sourceTriangles <= targetTriangles) {
        return triangleMeshFromManifold(impl_->value);
    }

    // A global edge-collapse pass is surprisingly expensive on dense sculpted
    // meshes and can erase a small impact cavity. Instead, partition the exact
    // remainder surface spatially and emit one convex shell per occupied cell.
    // Bullet consumes these disconnected shells as an Auto-Compound collider.
    // The work is linear in source triangles, keeps local concavity at grid
    // scale, and every emitted shell is independently watertight.
    const manifold::MeshGL64 source = impl_->value.GetMeshGL64();
    manifold::vec3 minimum(std::numeric_limits<double>::infinity());
    manifold::vec3 maximum(-std::numeric_limits<double>::infinity());
    for (std::size_t i = 0; i < source.NumVert(); ++i) {
        const manifold::vec3 p = source.GetVertPos(i);
        minimum.x = std::min(minimum.x, p.x);
        minimum.y = std::min(minimum.y, p.y);
        minimum.z = std::min(minimum.z, p.z);
        maximum.x = std::max(maximum.x, p.x);
        maximum.y = std::max(maximum.y, p.y);
        maximum.z = std::max(maximum.z, p.z);
    }
    const manifold::vec3 extent = maximum - minimum;
    const double longest = std::max({extent.x, extent.y, extent.z});
    if (!(longest > 0.0) || !std::isfinite(longest)) {
        return triangleMeshFromManifold(impl_->value);
    }

    const int longestCells = std::clamp(
        static_cast<int>(std::lround(std::cbrt(
            static_cast<double>(targetTriangles) / 8.0))), 3, 8);
    const auto axisCells = [longestCells, longest](double axisExtent) {
        return std::max(1, static_cast<int>(std::ceil(
            static_cast<double>(longestCells) * axisExtent / longest)));
    };
    const int cellsX = axisCells(extent.x);
    const int cellsY = axisCells(extent.y);
    const int cellsZ = axisCells(extent.z);
    std::vector<std::vector<manifold::vec3>> buckets(
        static_cast<std::size_t>(cellsX * cellsY * cellsZ));
    const auto cellIndex = [](double value, double low, double axisExtent, int cells) {
        if (cells <= 1 || !(axisExtent > 0.0)) return 0;
        return std::clamp(
            static_cast<int>((value - low) / axisExtent * static_cast<double>(cells)),
            0,
            cells - 1);
    };
    for (std::size_t i = 0; i < source.NumTri(); ++i) {
        const auto triangle = source.GetTriVerts(i);
        const manifold::vec3 a = source.GetVertPos(triangle.x);
        const manifold::vec3 b = source.GetVertPos(triangle.y);
        const manifold::vec3 c = source.GetVertPos(triangle.z);
        const manifold::vec3 center = (a + b + c) / 3.0;
        const int x = cellIndex(center.x, minimum.x, extent.x, cellsX);
        const int y = cellIndex(center.y, minimum.y, extent.y, cellsY);
        const int z = cellIndex(center.z, minimum.z, extent.z, cellsZ);
        auto& bucket = buckets[static_cast<std::size_t>(x + cellsX * (y + cellsY * z))];
        bucket.push_back(a);
        bucket.push_back(b);
        bucket.push_back(c);
    }

    SolidTriangleMesh result;
    for (const auto& points : buckets) {
        if (points.size() < 4) continue;
        // A curved patch can place every original vertex on its convex hull.
        // Keep only support points in a small, fixed set of directions so each
        // local shell has bounded complexity regardless of render tessellation.
        static const std::array<manifold::vec3, 14> directions = {{
            {1.0, 0.0, 0.0}, {-1.0, 0.0, 0.0},
            {0.0, 1.0, 0.0}, {0.0, -1.0, 0.0},
            {0.0, 0.0, 1.0}, {0.0, 0.0, -1.0},
            {1.0, 1.0, 1.0}, {1.0, 1.0, -1.0},
            {1.0, -1.0, 1.0}, {1.0, -1.0, -1.0},
            {-1.0, 1.0, 1.0}, {-1.0, 1.0, -1.0},
            {-1.0, -1.0, 1.0}, {-1.0, -1.0, -1.0},
        }};
        std::vector<manifold::vec3> supportPoints;
        supportPoints.reserve(directions.size());
        for (const manifold::vec3& direction : directions) {
            const manifold::vec3* best = nullptr;
            double bestProjection = -std::numeric_limits<double>::infinity();
            for (const manifold::vec3& point : points) {
                const double projection = point.x * direction.x
                    + point.y * direction.y + point.z * direction.z;
                if (projection > bestProjection) {
                    bestProjection = projection;
                    best = &point;
                }
            }
            if (!best) continue;
            const bool duplicate = std::any_of(
                supportPoints.begin(), supportPoints.end(), [best](const manifold::vec3& point) {
                    return point.x == best->x && point.y == best->y && point.z == best->z;
                });
            if (!duplicate) supportPoints.push_back(*best);
        }
        if (supportPoints.size() < 4) continue;
        const manifold::Manifold hull = manifold::Manifold::Hull(supportPoints);
        if (hull.Status() != manifold::Manifold::Error::NoError || hull.IsEmpty()) continue;
        SolidTriangleMesh shell = triangleMeshFromManifold(hull);
        const std::uint32_t offset = static_cast<std::uint32_t>(result.vertices.size());
        result.vertices.insert(result.vertices.end(), shell.vertices.begin(), shell.vertices.end());
        for (auto triangle : shell.triangles) {
            triangle[0] += offset;
            triangle[1] += offset;
            triangle[2] += offset;
            result.triangles.push_back(triangle);
        }
    }
    return result.triangles.empty() ? triangleMeshFromManifold(impl_->value) : result;
#else
    (void)targetTriangles;
    return {};
#endif
}

#if BFX_HAS_MANIFOLD
namespace {

SolidStatus translateStatus(manifold::Manifold::Error error)
{
    using Error = manifold::Manifold::Error;
    switch (error) {
    case Error::NoError: return SolidStatus::Ok;
    case Error::NonFiniteVertex: return SolidStatus::NonFiniteVertex;
    case Error::NotManifold: return SolidStatus::NotManifold;
    default: return SolidStatus::InvalidMesh;
    }
}

VisualSolidResult wrap(manifold::Manifold value, const char* operation)
{
    const SolidStatus status = translateStatus(value.Status());
    if (status != SolidStatus::Ok) {
        return {{}, status, std::string(operation) + " failed: " + solidStatusName(status)};
    }
    if (value.IsEmpty()) {
        return {{}, SolidStatus::Empty, std::string(operation) + " produced an empty solid"};
    }
    auto impl = std::make_shared<VisualSolid::Impl>();
    impl->status = SolidStatus::Ok;
    impl->value = std::move(value);
    return {VisualSolid(std::move(impl)), SolidStatus::Ok, {}};
}

} // namespace
#endif

VisualSolidResult makeVisualSolid(const SolidTriangleMesh& mesh, bool attemptMerge)
{
#if BFX_HAS_MANIFOLD
    if (mesh.vertices.empty() || mesh.triangles.empty()) {
        return {{}, SolidStatus::Empty, "Visual solid input is empty"};
    }
    manifold::MeshGL64 input;
    input.numProp = 3;
    input.vertProperties.reserve(mesh.vertices.size() * 3);
    for (const Vec3& vertex : mesh.vertices) {
        if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) || !std::isfinite(vertex.z)) {
            return {{}, SolidStatus::NonFiniteVertex, "Visual solid contains a non-finite vertex"};
        }
        input.vertProperties.insert(input.vertProperties.end(), {vertex.x, vertex.y, vertex.z});
    }
    input.triVerts.reserve(mesh.triangles.size() * 3);
    for (const auto& triangle : mesh.triangles) {
        for (std::uint32_t index : triangle) {
            if (index >= mesh.vertices.size()) {
                return {{}, SolidStatus::InvalidMesh, "Visual solid triangle index is out of range"};
            }
            input.triVerts.push_back(index);
        }
    }
    if (attemptMerge) input.Merge();
    return wrap(manifold::Manifold(input).AsOriginal(), "Visual solid construction");
#else
    (void)mesh;
    (void)attemptMerge;
    return {{}, SolidStatus::BackendUnavailable, "BFX was built without the Manifold backend"};
#endif
}

VisualSolidResult makeVisualSolid(const ConvexPolyhedron& polyhedron)
{
    SolidTriangleMesh mesh;
    mesh.vertices = polyhedron.vertices;
    for (const Face& face : polyhedron.faces) {
        if (face.vertices.size() < 3) continue;
        for (std::size_t i = 1; i + 1 < face.vertices.size(); ++i) {
            mesh.triangles.push_back({
                static_cast<std::uint32_t>(face.vertices[0]),
                static_cast<std::uint32_t>(face.vertices[i]),
                static_cast<std::uint32_t>(face.vertices[i + 1]),
            });
        }
    }
    return makeVisualSolid(mesh);
}

VisualSolidResult intersectVisualSolids(const VisualSolid& lhs, const VisualSolid& rhs)
{
#if BFX_HAS_MANIFOLD
    if (!lhs.valid() || !rhs.valid()) return {{}, SolidStatus::InvalidMesh, "Intersection requires two valid solids"};
    return wrap(lhs.impl_->value ^ rhs.impl_->value, "Visual solid intersection");
#else
    (void)lhs; (void)rhs;
    return {{}, SolidStatus::BackendUnavailable, "BFX was built without the Manifold backend"};
#endif
}

VisualSolidResult subtractVisualSolids(const VisualSolid& lhs, const VisualSolid& rhs)
{
#if BFX_HAS_MANIFOLD
    if (!lhs.valid() || !rhs.valid()) return {{}, SolidStatus::InvalidMesh, "Subtraction requires two valid solids"};
    return wrap(lhs.impl_->value - rhs.impl_->value, "Visual solid subtraction");
#else
    (void)lhs; (void)rhs;
    return {{}, SolidStatus::BackendUnavailable, "BFX was built without the Manifold backend"};
#endif
}

VisualSolidResult unionVisualSolids(const std::vector<VisualSolid>& solids)
{
#if BFX_HAS_MANIFOLD
    if (solids.empty()) return {{}, SolidStatus::Empty, "Union input is empty"};
    std::vector<manifold::Manifold> values;
    values.reserve(solids.size());
    for (const VisualSolid& solid : solids) {
        if (!solid.valid()) return {{}, SolidStatus::InvalidMesh, "Union requires valid solids"};
        values.push_back(solid.impl_->value);
    }
    return wrap(manifold::Manifold::BatchBoolean(values, manifold::OpType::Add), "Visual solid union");
#else
    (void)solids;
    return {{}, SolidStatus::BackendUnavailable, "BFX was built without the Manifold backend"};
#endif
}

std::vector<VisualSolid> decomposeVisualSolid(const VisualSolid& solid)
{
    std::vector<VisualSolid> result;
#if BFX_HAS_MANIFOLD
    if (!solid.valid()) return result;
    std::vector<manifold::Manifold> components = solid.impl_->value.Decompose();
    result.reserve(components.size());
    for (manifold::Manifold& component : components) {
        VisualSolidResult wrapped = wrap(std::move(component), "Visual solid decomposition");
        if (wrapped) result.push_back(std::move(wrapped.solid));
    }
#else
    (void)solid;
#endif
    return result;
}

SolidTriangleMesh solidMeshFromSourceSnapshot(const SourceMeshSnapshot& snapshot)
{
    SolidTriangleMesh result;
    result.vertices = snapshot.vertices;
    for (std::size_t faceIndex = 0; faceIndex < snapshot.faces.size(); ++faceIndex) {
        const SourceMeshFace& face = snapshot.faces[faceIndex];
        if (face.vertices.size() < 3) continue;
        for (std::size_t i = 1; i + 1 < face.vertices.size(); ++i) {
            result.triangles.push_back({
                static_cast<std::uint32_t>(face.vertices[0]),
                static_cast<std::uint32_t>(face.vertices[i]),
                static_cast<std::uint32_t>(face.vertices[i + 1]),
            });
            result.triangleOriginalIds.push_back(
                faceIndex < snapshot.faceShadingGroups.size()
                && snapshot.faceShadingGroups[faceIndex] >= 0
                    ? static_cast<std::uint32_t>(snapshot.faceShadingGroups[faceIndex] + 1)
                    : 0);
        }
    }
    return result;
}

std::string serializeSolidTriangleMesh(const SolidTriangleMesh& mesh)
{
    std::ostringstream out;
    out << std::setprecision(17);
    out << "BFXSOLID 1\n";
    out << "vertices " << mesh.vertices.size() << "\n";
    for (const Vec3& vertex : mesh.vertices) {
        out << "v " << vertex.x << ' ' << vertex.y << ' ' << vertex.z << "\n";
    }
    out << "triangles " << mesh.triangles.size() << "\n";
    for (std::size_t i = 0; i < mesh.triangles.size(); ++i) {
        const auto& triangle = mesh.triangles[i];
        const std::uint32_t original = i < mesh.triangleOriginalIds.size()
            ? mesh.triangleOriginalIds[i]
            : 0;
        out << "t " << triangle[0] << ' ' << triangle[1] << ' ' << triangle[2]
            << ' ' << original << "\n";
    }
    return out.str();
}

SolidTriangleMeshParseResult deserializeSolidTriangleMesh(const std::string& text)
{
    SolidTriangleMeshParseResult result;
    std::istringstream input(text);
    std::string token;
    int version = 0;
    if (!(input >> token >> version) || token != "BFXSOLID" || version != 1) {
        result.errors.push_back("Expected BFXSOLID version 1.");
        return result;
    }
    std::size_t vertexCount = 0;
    if (!(input >> token >> vertexCount) || token != "vertices") {
        result.errors.push_back("Expected visual-solid vertex count.");
        return result;
    }
    result.mesh.vertices.reserve(vertexCount);
    for (std::size_t i = 0; i < vertexCount; ++i) {
        Vec3 vertex;
        if (!(input >> token >> vertex.x >> vertex.y >> vertex.z) || token != "v") {
            result.errors.push_back("Malformed visual-solid vertex.");
            return result;
        }
        result.mesh.vertices.push_back(vertex);
    }
    std::size_t triangleCount = 0;
    if (!(input >> token >> triangleCount) || token != "triangles") {
        result.errors.push_back("Expected visual-solid triangle count.");
        return result;
    }
    result.mesh.triangles.reserve(triangleCount);
    result.mesh.triangleOriginalIds.reserve(triangleCount);
    for (std::size_t i = 0; i < triangleCount; ++i) {
        std::array<std::uint32_t, 3> triangle{};
        std::uint32_t original = 0;
        if (!(input >> token >> triangle[0] >> triangle[1] >> triangle[2] >> original)
            || token != "t") {
            result.errors.push_back("Malformed visual-solid triangle.");
            return result;
        }
        if (triangle[0] >= vertexCount || triangle[1] >= vertexCount || triangle[2] >= vertexCount) {
            result.errors.push_back("Visual-solid triangle index is out of range.");
            return result;
        }
        result.mesh.triangles.push_back(triangle);
        result.mesh.triangleOriginalIds.push_back(original);
    }
    result.ok = true;
    return result;
}

} // namespace bfx
