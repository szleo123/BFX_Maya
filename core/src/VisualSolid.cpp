#include "bfx/VisualSolid.h"
#include "bfx/SourceMeshSnapshot.h"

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

SolidTriangleMesh VisualSolid::mesh() const
{
    SolidTriangleMesh result;
#if BFX_HAS_MANIFOLD
    if (!valid()) return result;
    const manifold::MeshGL64 output = impl_->value.GetMeshGL64();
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
#endif
    return result;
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
