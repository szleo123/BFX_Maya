#include "bfx/SolidFracture.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>

namespace bfx {
namespace {

bool isZero(const Vec3& value, double epsilon)
{
    return std::abs(value.x) <= epsilon
        && std::abs(value.y) <= epsilon
        && std::abs(value.z) <= epsilon;
}

Vec3 rotateFromPositiveZ(const Vec3& value, const Vec3& normal, double epsilon)
{
    if (isZero(normal, epsilon)) return value;
    const Vec3 target = normalized(normal);
    const double cosine = std::clamp(target.z, -1.0, 1.0);
    if (cosine >= 1.0 - epsilon) return value;
    if (cosine <= -1.0 + epsilon) return {value.x, -value.y, -value.z};
    const Vec3 axis = normalized(cross({0.0, 0.0, 1.0}, target));
    const double sine = std::sqrt(std::max(0.0, 1.0 - cosine * cosine));
    return value * cosine
        + cross(axis, value) * sine
        + axis * (dot(axis, value) * (1.0 - cosine));
}

Bounds patternBounds(const Pattern& pattern)
{
    Bounds result = pattern.cells.front().bounds;
    for (const PatternCell& cell : pattern.cells) {
        result.min.x = std::min(result.min.x, cell.bounds.min.x);
        result.min.y = std::min(result.min.y, cell.bounds.min.y);
        result.min.z = std::min(result.min.z, cell.bounds.min.z);
        result.max.x = std::max(result.max.x, cell.bounds.max.x);
        result.max.y = std::max(result.max.y, cell.bounds.max.y);
        result.max.z = std::max(result.max.z, cell.bounds.max.z);
    }
    return result;
}

ConvexPolyhedron transformedCell(
    const ConvexPolyhedron& input,
    const Vec3& pivot,
    const Vec3& patternSize,
    const FractureRequest& request,
    const Vec3& damageExtent,
    double epsilon)
{
    ConvexPolyhedron result = input;
    for (Vec3& vertex : result.vertices) {
        const Vec3 relative = vertex - pivot;
        const Vec3 normalizedPosition{
            patternSize.x > epsilon ? relative.x * 2.0 / patternSize.x : 0.0,
            patternSize.y > epsilon ? relative.y * 2.0 / patternSize.y : 0.0,
            patternSize.z > epsilon ? relative.z * 2.0 / patternSize.z : 0.0,
        };
        const Vec3 local{
            normalizedPosition.x * damageExtent.x,
            normalizedPosition.y * damageExtent.y,
            normalizedPosition.z * damageExtent.z,
        };
        vertex = request.impactPosition
            + rotateFromPositiveZ(local, request.patternNormal, epsilon);
    }
    orientFacesOutward(result);
    return result;
}

SolidTriangleMesh makeDamageEnvelopeMesh(
    const FractureRequest& request,
    double radius,
    double depth,
    double epsilon)
{
    constexpr std::uint32_t longitudeCount = 32;
    constexpr std::uint32_t latitudeRings = 15;
    constexpr double pi = 3.14159265358979323846;
    SolidTriangleMesh mesh;
    mesh.vertices.reserve(2 + longitudeCount * latitudeRings);
    mesh.triangles.reserve(longitudeCount * latitudeRings * 2);

    const double tangentialRadius = radius * std::max(request.damageSurfaceSpread, 0.05);
    const double axialRadius = std::max(depth, epsilon);
    const double centerOffset = -0.25 * axialRadius;
    const double irregularity = std::clamp(request.damageIrregularity, 0.0, 0.35);
    const double seedPhase = static_cast<double>(request.seed % 997u) * 0.017453292519943295;

    auto transform = [&](const Vec3& local) {
        return request.impactPosition
            + rotateFromPositiveZ(local, request.patternNormal, epsilon);
    };
    mesh.vertices.push_back(transform({0.0, 0.0, centerOffset - axialRadius}));
    for (std::uint32_t ring = 1; ring <= latitudeRings; ++ring) {
        const double theta = pi
            * static_cast<double>(ring) / static_cast<double>(latitudeRings + 1);
        const double sinTheta = std::sin(theta);
        const double cosTheta = -std::cos(theta);
        for (std::uint32_t longitude = 0; longitude < longitudeCount; ++longitude) {
            const double phi = 2.0 * pi
                * static_cast<double>(longitude) / static_cast<double>(longitudeCount);
            const double noise = 1.0 + irregularity * (
                0.55 * std::sin(3.0 * phi + 2.0 * theta + seedPhase)
                + 0.30 * std::sin(7.0 * phi - theta + seedPhase * 1.7)
                + 0.15 * std::cos(5.0 * theta + seedPhase * 0.7));
            mesh.vertices.push_back(transform({
                tangentialRadius * sinTheta * std::cos(phi) * noise,
                tangentialRadius * sinTheta * std::sin(phi) * noise,
                centerOffset + axialRadius * cosTheta * noise,
            }));
        }
    }
    const std::uint32_t top = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back(transform({0.0, 0.0, centerOffset + axialRadius}));

    auto ringIndex = [longitudeCount](std::uint32_t ring, std::uint32_t longitude) {
        return 1u + ring * longitudeCount + longitude % longitudeCount;
    };
    for (std::uint32_t longitude = 0; longitude < longitudeCount; ++longitude) {
        const std::uint32_t next = (longitude + 1) % longitudeCount;
        mesh.triangles.push_back({0u, ringIndex(0, next), ringIndex(0, longitude)});
        for (std::uint32_t ring = 0; ring + 1 < latitudeRings; ++ring) {
            const std::uint32_t a = ringIndex(ring, longitude);
            const std::uint32_t b = ringIndex(ring, next);
            const std::uint32_t c = ringIndex(ring + 1, longitude);
            const std::uint32_t d = ringIndex(ring + 1, next);
            mesh.triangles.push_back({a, b, d});
            mesh.triangles.push_back({a, d, c});
        }
        mesh.triangles.push_back({top, ringIndex(latitudeRings - 1, longitude),
                                  ringIndex(latitudeRings - 1, next)});
    }
    return mesh;
}

void finishStats(SolidFractureResult& result, std::chrono::steady_clock::time_point start)
{
    result.stats.generatedShardCount = result.shards.size();
    result.stats.shardVolume = 0.0;
    for (const SolidShard& shard : result.shards) result.stats.shardVolume += shard.solid.volume();
    result.stats.remainderVolume = result.remainder.valid() ? result.remainder.volume() : 0.0;
    result.stats.elapsedMilliseconds = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
}

} // namespace

SolidFractureResult fractureVisualSolid(
    const VisualSolid& source,
    const Pattern& pattern,
    const FractureRequest& request,
    double epsilon)
{
    const auto start = std::chrono::steady_clock::now();
    SolidFractureResult result;
    result.stats.inputVolume = source.volume();
    if (!source.valid()) {
        result.status = source.status();
        result.warnings.push_back("Persistent visual source is invalid.");
        finishStats(result, start);
        return result;
    }
    if (pattern.cells.empty()) {
        result.status = SolidStatus::InvalidMesh;
        result.warnings.push_back("Fracture pattern has no cells.");
        finishStats(result, start);
        return result;
    }

    const Bounds bounds = patternBounds(pattern);
    const Vec3 pivot = (bounds.min + bounds.max) * 0.5;
    const Vec3 size = bounds.max - bounds.min;
    const double radius = request.localizePatternToImpactRadius && request.impactRadius >= 0.0
        ? std::max(request.impactRadius, epsilon)
        : std::max({size.x, size.y, size.z}) * 0.5;
    const double depth = radius * std::max(request.damageDepthRatio, 0.05);
    const Vec3 damageExtent{
        radius * std::max(request.damageSurfaceSpread, 0.05) * 1.05,
        radius * std::max(request.damageSurfaceSpread, 0.05) * 1.05,
        depth * 1.30,
    };
    const VisualSolidResult envelope = makeVisualSolid(
        makeDamageEnvelopeMesh(request, radius, depth, epsilon));
    if (!envelope) {
        result.status = envelope.status;
        result.warnings.push_back("Impact envelope failed: " + envelope.message);
        finishStats(result, start);
        return result;
    }
    const VisualSolidResult damagedVolume = intersectVisualSolids(source, envelope.solid);
    if (damagedVolume.status == SolidStatus::Empty) {
        result.status = SolidStatus::Empty;
        result.remainder = source;
        result.warnings.push_back("Impact envelope did not intersect the visual solid.");
        finishStats(result, start);
        return result;
    }
    if (!damagedVolume) {
        result.status = damagedVolume.status;
        result.warnings.push_back(damagedVolume.message);
        finishStats(result, start);
        return result;
    }

    std::map<Id, std::vector<VisualSolid>> shardsByGroup;
    for (const PatternCell& cell : pattern.cells) {
        if (request.maxPieces > 0
            && shardsByGroup.size() >= request.maxPieces
            && shardsByGroup.find(cell.group == 0 ? cell.id : cell.group) == shardsByGroup.end()) {
            result.warnings.push_back("Visual-solid fracture reached maxPieces; event was cancelled without changing the source.");
            result.remainder = source;
            result.status = SolidStatus::BooleanFailed;
            finishStats(result, start);
            return result;
        }
        const VisualSolidResult cutter = makeVisualSolid(
            transformedCell(cell.shape, pivot, size, request, damageExtent, epsilon));
        if (!cutter) {
            result.warnings.push_back("A pattern cell could not be converted to a solid: " + cutter.message);
            continue;
        }
        ++result.stats.testedCellCount;
        const VisualSolidResult clipped = intersectVisualSolids(damagedVolume.solid, cutter.solid);
        if (clipped.status == SolidStatus::Empty) continue;
        if (!clipped) {
            result.status = clipped.status;
            result.warnings.push_back(clipped.message);
            finishStats(result, start);
            return result;
        }
        const Id group = cell.group == 0 ? cell.id : cell.group;
        shardsByGroup[group].push_back(clipped.solid);
    }

    if (shardsByGroup.empty()) {
        result.status = SolidStatus::Empty;
        result.remainder = source;
        result.warnings.push_back("No fracture cells intersected the visual solid.");
        finishStats(result, start);
        return result;
    }

    for (auto& entry : shardsByGroup) {
        VisualSolid groupSolid = entry.second.front();
        if (entry.second.size() > 1) {
            const VisualSolidResult joined = unionVisualSolids(entry.second);
            if (!joined) {
                result.status = joined.status;
                result.warnings.push_back(joined.message);
                finishStats(result, start);
                return result;
            }
            groupSolid = joined.solid;
        }
        std::vector<VisualSolid> components = decomposeVisualSolid(groupSolid);
        if (components.empty()) {
            result.status = SolidStatus::BooleanFailed;
            result.warnings.push_back("A detached shard could not be decomposed into connected solids.");
            finishStats(result, start);
            return result;
        }
        for (VisualSolid& component : components) {
            result.shards.push_back({entry.first, std::move(component)});
        }
    }

    const VisualSolidResult remainder = subtractVisualSolids(source, envelope.solid);
    if (remainder.status == SolidStatus::Empty) {
        result.remainder = {};
    } else if (!remainder) {
        result.status = remainder.status;
        result.warnings.push_back(remainder.message);
        finishStats(result, start);
        return result;
    } else {
        result.remainder = remainder.solid;
        result.remainderIslands = decomposeVisualSolid(result.remainder);
        if (result.remainderIslands.empty()) {
            result.status = SolidStatus::BooleanFailed;
            result.warnings.push_back("The remainder could not be decomposed into connected solids.");
            finishStats(result, start);
            return result;
        }
    }

    result.status = SolidStatus::Ok;
    finishStats(result, start);
    const double error = std::abs(
        result.stats.inputVolume - result.stats.shardVolume - result.stats.remainderVolume);
    // Independent cell Booleans can differ by a few ulps along shared curved
    // envelope edges. Reserve the warning for artist-visible loss, not normal
    // Manifold tessellation tolerance.
    if (error > std::max(epsilon, result.stats.inputVolume * 1.0e-5)) {
        result.warnings.push_back("Visual-solid fracture volume conservation exceeded tolerance.");
    }
    return result;
}

} // namespace bfx
