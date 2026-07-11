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
    const FractureRequest& request,
    double scale,
    double epsilon)
{
    ConvexPolyhedron result = input;
    for (Vec3& vertex : result.vertices) {
        vertex = pivot + request.patternOffset
            + rotateFromPositiveZ((vertex - pivot) * scale, request.patternNormal, epsilon);
    }
    orientFacesOutward(result);
    return result;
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
    const double maximumSize = std::max({size.x, size.y, size.z});
    const double scale = request.localizePatternToImpactRadius
            && request.impactRadius >= 0.0
            && maximumSize > epsilon
        ? std::max(2.0 * request.impactRadius / maximumSize, epsilon)
        : 1.0;

    std::map<Id, std::vector<VisualSolid>> shardsByGroup;
    std::vector<VisualSolid> activeCutters;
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
            transformedCell(cell.shape, pivot, request, scale, epsilon));
        if (!cutter) {
            result.warnings.push_back("A pattern cell could not be converted to a solid: " + cutter.message);
            continue;
        }
        ++result.stats.testedCellCount;
        const VisualSolidResult clipped = intersectVisualSolids(source, cutter.solid);
        if (clipped.status == SolidStatus::Empty) continue;
        if (!clipped) {
            result.status = clipped.status;
            result.warnings.push_back(clipped.message);
            finishStats(result, start);
            return result;
        }
        const Id group = cell.group == 0 ? cell.id : cell.group;
        shardsByGroup[group].push_back(clipped.solid);
        activeCutters.push_back(cutter.solid);
    }

    if (activeCutters.empty()) {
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
        result.shards.push_back({entry.first, groupSolid});
    }

    const VisualSolidResult cutterUnion = unionVisualSolids(activeCutters);
    if (!cutterUnion) {
        result.status = cutterUnion.status;
        result.warnings.push_back(cutterUnion.message);
        finishStats(result, start);
        return result;
    }
    const VisualSolidResult remainder = subtractVisualSolids(source, cutterUnion.solid);
    if (remainder.status == SolidStatus::Empty) {
        result.remainder = {};
    } else if (!remainder) {
        result.status = remainder.status;
        result.warnings.push_back(remainder.message);
        finishStats(result, start);
        return result;
    } else {
        result.remainder = remainder.solid;
    }

    result.status = SolidStatus::Ok;
    finishStats(result, start);
    const double error = std::abs(
        result.stats.inputVolume - result.stats.shardVolume - result.stats.remainderVolume);
    if (error > std::max(epsilon, result.stats.inputVolume * 1.0e-7)) {
        result.warnings.push_back("Visual-solid fracture volume conservation exceeded tolerance.");
    }
    return result;
}

} // namespace bfx
