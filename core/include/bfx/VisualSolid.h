#pragma once

#include "bfx/Geometry.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace bfx {

struct SourceMeshSnapshot;

// Render geometry is deliberately independent of ConvexProxy. A VisualSolid
// is the durable representation used by every fracture generation; collision
// proxies are derived from its output and must never replace it.
struct SolidTriangleMesh {
    std::vector<Vec3> vertices;
    std::vector<std::array<std::uint32_t, 3>> triangles;
    std::vector<std::uint32_t> triangleOriginalIds;
};

enum class SolidStatus {
    Ok,
    Empty,
    BackendUnavailable,
    NonFiniteVertex,
    NotManifold,
    InvalidMesh,
    BooleanFailed,
};

const char* solidStatusName(SolidStatus status);

class VisualSolid {
public:
    VisualSolid();

    bool valid() const;
    bool empty() const;
    SolidStatus status() const;
    double volume() const;
    double surfaceArea() const;
    std::size_t triangleCount() const;
    std::uint32_t originalId() const;
    SolidTriangleMesh mesh() const;
    // Produce a manifold collision LOD directly from the native solid. This
    // avoids invoking Maya's expensive polyReduce on dense render output.
    SolidTriangleMesh collisionMesh(std::size_t targetTriangles) const;

    // Internal ABI boundary. Callers should construct solids through the free
    // functions below; the definition remains private to VisualSolid.cpp.
    struct Impl;
    explicit VisualSolid(std::shared_ptr<Impl> impl);

private:
    std::shared_ptr<Impl> impl_;

    friend struct VisualSolidResult;
    friend VisualSolidResult makeVisualSolid(const SolidTriangleMesh& mesh, bool attemptMerge);
    friend VisualSolidResult intersectVisualSolids(const VisualSolid& lhs, const VisualSolid& rhs);
    friend VisualSolidResult subtractVisualSolids(const VisualSolid& lhs, const VisualSolid& rhs);
    friend VisualSolidResult unionVisualSolids(const std::vector<VisualSolid>& solids);
    friend std::vector<VisualSolid> decomposeVisualSolid(const VisualSolid& solid);
};

struct VisualSolidResult {
    VisualSolid solid;
    SolidStatus status = SolidStatus::InvalidMesh;
    std::string message;

    explicit operator bool() const { return status == SolidStatus::Ok; }
};

VisualSolidResult makeVisualSolid(const SolidTriangleMesh& mesh, bool attemptMerge = true);
VisualSolidResult makeVisualSolid(const ConvexPolyhedron& polyhedron);
VisualSolidResult intersectVisualSolids(const VisualSolid& lhs, const VisualSolid& rhs);
VisualSolidResult subtractVisualSolids(const VisualSolid& lhs, const VisualSolid& rhs);
VisualSolidResult unionVisualSolids(const std::vector<VisualSolid>& solids);
// Return one manifold per connected volume. The aggregate solid remains useful
// for subsequent Booleans, while scene/physics output must use these components
// so a collider never bridges empty space between disconnected islands.
std::vector<VisualSolid> decomposeVisualSolid(const VisualSolid& solid);
SolidTriangleMesh solidMeshFromSourceSnapshot(const SourceMeshSnapshot& snapshot);
std::string serializeSolidTriangleMesh(const SolidTriangleMesh& mesh);

struct SolidTriangleMeshParseResult {
    SolidTriangleMesh mesh;
    bool ok = false;
    std::vector<std::string> errors;
};

SolidTriangleMeshParseResult deserializeSolidTriangleMesh(const std::string& text);

} // namespace bfx
