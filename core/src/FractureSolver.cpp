#include "bfx/FractureSolver.h"

#include "bfx/ConvexClipper.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <queue>
#include <unordered_map>
#include <utility>

namespace bfx {
namespace {

bool boundsOutsideSphere(const Bounds& box, const Vec3& center, double radius)
{
    const auto clamp = [](double value, double low, double high) {
        return std::max(low, std::min(value, high));
    };

    const Vec3 closest{
        clamp(center.x, box.min.x, box.max.x),
        clamp(center.y, box.min.y, box.max.y),
        clamp(center.z, box.min.z, box.max.z),
    };
    return distanceSquared(closest, center) > radius * radius;
}

bool boundsOverlap(const Bounds& lhs, const Bounds& rhs, double epsilon)
{
    return lhs.max.x >= rhs.min.x - epsilon && rhs.max.x >= lhs.min.x - epsilon &&
        lhs.max.y >= rhs.min.y - epsilon && rhs.max.y >= lhs.min.y - epsilon &&
        lhs.max.z >= rhs.min.z - epsilon && rhs.max.z >= lhs.min.z - epsilon;
}

bool isZero(const Vec3& value, double epsilon)
{
    return std::abs(value.x) <= epsilon && std::abs(value.y) <= epsilon && std::abs(value.z) <= epsilon;
}

Vec3 rotatePatternVector(const Vec3& value, const Vec3& patternNormal, double epsilon)
{
    if (isZero(patternNormal, epsilon)) {
        return value;
    }

    const Vec3 target = normalized(patternNormal);
    const double cosine = std::clamp(target.z, -1.0, 1.0);
    if (cosine >= 1.0 - epsilon) {
        return value;
    }
    if (cosine <= -1.0 + epsilon) {
        return {value.x, -value.y, -value.z};
    }

    const Vec3 axis = normalized(cross({0.0, 0.0, 1.0}, target));
    const double sine = std::sqrt(std::max(0.0, 1.0 - cosine * cosine));
    return value * cosine
        + cross(axis, value) * sine
        + axis * (dot(axis, value) * (1.0 - cosine));
}

ConvexPolyhedron transformedPatternPolyhedron(
    const ConvexPolyhedron& source,
    const Vec3& pivot,
    const Vec3& offset,
    const Vec3& patternNormal,
    double patternScale,
    double epsilon)
{
    ConvexPolyhedron transformed = source;
    for (Vec3& vertex : transformed.vertices) {
        vertex = pivot + offset
            + rotatePatternVector((vertex - pivot) * patternScale, patternNormal, epsilon);
    }
    orientFacesOutward(transformed);
    return transformed;
}

PatternCell transformedCell(
    const PatternCell& source,
    const Vec3& pivot,
    const Vec3& offset,
    const Vec3& patternNormal,
    double patternScale,
    double epsilon)
{
    PatternCell transformed = source;
    transformed.shape = transformedPatternPolyhedron(
        source.shape,
        pivot,
        offset,
        patternNormal,
        patternScale,
        epsilon);
    refreshDerivedData(transformed);
    return transformed;
}

Bounds unionBounds(const std::vector<PatternCell>& cells)
{
    Bounds result = cells.front().bounds;
    for (const PatternCell& cell : cells) {
        result.min.x = std::min(result.min.x, cell.bounds.min.x);
        result.min.y = std::min(result.min.y, cell.bounds.min.y);
        result.min.z = std::min(result.min.z, cell.bounds.min.z);
        result.max.x = std::max(result.max.x, cell.bounds.max.x);
        result.max.y = std::max(result.max.y, cell.bounds.max.y);
        result.max.z = std::max(result.max.z, cell.bounds.max.z);
    }
    return result;
}

struct DomainPlane {
    Plane keepInside;
    Plane keepOutside;
};

std::vector<DomainPlane> domainPlanes(const ConvexPolyhedron& domain)
{
    std::vector<DomainPlane> result;
    for (const Plane& plane : facePlanes(domain)) {
        result.push_back({plane, {-plane.normal, -plane.offset}});
    }
    return result;
}

bool convexContainsBounds(const ConvexPolyhedron& domain, const Bounds& candidate, double epsilon)
{
    const std::array<Vec3, 8> corners = {
        Vec3{candidate.min.x, candidate.min.y, candidate.min.z},
        Vec3{candidate.max.x, candidate.min.y, candidate.min.z},
        Vec3{candidate.min.x, candidate.max.y, candidate.min.z},
        Vec3{candidate.max.x, candidate.max.y, candidate.min.z},
        Vec3{candidate.min.x, candidate.min.y, candidate.max.z},
        Vec3{candidate.max.x, candidate.min.y, candidate.max.z},
        Vec3{candidate.min.x, candidate.max.y, candidate.max.z},
        Vec3{candidate.max.x, candidate.max.y, candidate.max.z},
    };
    for (const Plane& plane : facePlanes(domain)) {
        for (const Vec3& corner : corners) {
            if (plane.signedDistance(corner) > epsilon) {
                return false;
            }
        }
    }
    return true;
}

struct DomainSplit {
    ConvexPolyhedron inside;
    bool hasInside = false;
    std::vector<ConvexPolyhedron> exterior;
};

DomainSplit splitConvexByDomain(
    const ConvexPolyhedron& input,
    const ConvexPolyhedron& domain,
    const ClipOptions& clipOptions)
{
    DomainSplit split;
    ConvexPolyhedron current = input;
    bool currentEmpty = input.vertices.empty() || input.faces.empty();

    for (const DomainPlane& plane : domainPlanes(domain)) {
        if (currentEmpty) {
            break;
        }

        const ClipResult outside = clipConvexByPlane(current, plane.keepOutside, clipOptions);
        if (!outside.empty) {
            split.exterior.push_back(outside.polyhedron);
        }

        const ClipResult inside = clipConvexByPlane(current, plane.keepInside, clipOptions);
        currentEmpty = inside.empty;
        current = inside.polyhedron;
    }

    if (!currentEmpty) {
        split.inside = std::move(current);
        split.hasInside = true;
    }

    return split;
}

ConvexProxy makeProxy(Id id, ConvexPolyhedron shape, bool ghost, const Bounds& sourceBounds)
{
    ConvexProxy proxy;
    proxy.id = id;
    proxy.shape = std::move(shape);
    proxy.ghost = ghost;
    proxy.sourceBounds = sourceBounds;
    refreshDerivedData(proxy);
    return proxy;
}

Compound makeCompound(
    Id id,
    Id patternGroupId,
    const std::vector<Id>& convexIds,
    const std::vector<ConvexProxy>& convexes)
{
    Compound compound;
    compound.id = id;
    compound.patternGroupId = patternGroupId;
    compound.convexIds = convexIds;

    double totalVolume = 0.0;
    for (Id convexId : convexIds) {
        const auto found = std::find_if(convexes.begin(), convexes.end(), [&](const ConvexProxy& proxy) {
            return proxy.id == convexId;
        });
        if (found == convexes.end()) {
            continue;
        }
        const double signedVolume = found->ghost ? -found->volume : found->volume;
        compound.centroid += found->centroid * signedVolume;
        totalVolume += signedVolume;
    }

    if (totalVolume != 0.0) {
        compound.centroid = compound.centroid / totalVolume;
    }

    return compound;
}

bool facesShareContact(
    const ConvexPolyhedron& lhsPolyhedron,
    const Face& lhsFace,
    const ConvexPolyhedron& rhsPolyhedron,
    const Face& rhsFace,
    double epsilon)
{
    return coplanarOpposingFacesOverlapWithArea(
        lhsPolyhedron,
        lhsFace,
        rhsPolyhedron,
        rhsFace,
        epsilon);
}

bool convexesShareContact(const ConvexProxy& lhs, const ConvexProxy& rhs, double epsilon)
{
    const Bounds& lhsBounds = lhs.bounds;
    const Bounds& rhsBounds = rhs.bounds;
    if (lhsBounds.max.x < rhsBounds.min.x - epsilon || rhsBounds.max.x < lhsBounds.min.x - epsilon ||
        lhsBounds.max.y < rhsBounds.min.y - epsilon || rhsBounds.max.y < lhsBounds.min.y - epsilon ||
        lhsBounds.max.z < rhsBounds.min.z - epsilon || rhsBounds.max.z < lhsBounds.min.z - epsilon) {
        return false;
    }

    for (const Face& lhsFace : lhs.shape.faces) {
        for (const Face& rhsFace : rhs.shape.faces) {
            if (facesShareContact(lhs.shape, lhsFace, rhs.shape, rhsFace, epsilon)) {
                return true;
            }
        }
    }

    return false;
}

std::vector<std::vector<Id>> splitIntoContactIslands(
    const std::vector<Id>& convexIds,
    const std::vector<ConvexProxy>& convexes,
    double epsilon)
{
    std::unordered_map<Id, const ConvexProxy*> proxyById;
    proxyById.reserve(convexes.size());
    for (const ConvexProxy& proxy : convexes) {
        proxyById.emplace(proxy.id, &proxy);
    }

    std::vector<std::vector<std::size_t>> adjacency(convexIds.size());
    std::vector<std::size_t> sweepOrder(convexIds.size());
    for (std::size_t i = 0; i < sweepOrder.size(); ++i) {
        sweepOrder[i] = i;
    }
    std::sort(sweepOrder.begin(), sweepOrder.end(), [&](std::size_t lhsIndex, std::size_t rhsIndex) {
        const ConvexProxy* lhs = proxyById[convexIds[lhsIndex]];
        const ConvexProxy* rhs = proxyById[convexIds[rhsIndex]];
        if (!lhs || !rhs) {
            return lhs != nullptr;
        }
        return lhs->bounds.min.x < rhs->bounds.min.x;
    });

    for (std::size_t orderedI = 0; orderedI < sweepOrder.size(); ++orderedI) {
        const std::size_t i = sweepOrder[orderedI];
        const ConvexProxy* lhs = proxyById[convexIds[i]];
        if (!lhs) {
            continue;
        }
        for (std::size_t orderedJ = orderedI + 1; orderedJ < sweepOrder.size(); ++orderedJ) {
            const std::size_t j = sweepOrder[orderedJ];
            const ConvexProxy* rhs = proxyById[convexIds[j]];
            if (!rhs) {
                continue;
            }
            if (rhs->bounds.min.x > lhs->bounds.max.x + epsilon) {
                break;
            }
            if (convexesShareContact(*lhs, *rhs, epsilon)) {
                adjacency[i].push_back(j);
                adjacency[j].push_back(i);
            }
        }
    }

    std::vector<std::vector<Id>> islands;
    std::vector<bool> visited(convexIds.size(), false);
    for (std::size_t start = 0; start < convexIds.size(); ++start) {
        if (visited[start]) {
            continue;
        }

        std::vector<Id> island;
        std::queue<std::size_t> frontier;
        frontier.push(start);
        visited[start] = true;

        while (!frontier.empty()) {
            const std::size_t current = frontier.front();
            frontier.pop();
            island.push_back(convexIds[current]);

            for (std::size_t next : adjacency[current]) {
                if (!visited[next]) {
                    visited[next] = true;
                    frontier.push(next);
                }
            }
        }

        islands.push_back(std::move(island));
    }

    return islands;
}

} // namespace

FractureResult fractureConvexProxies(
    const std::vector<ConvexProxy>& sourceConvexes,
    const Pattern& pattern,
    const FractureRequest& request,
    const FractureOptions& options)
{
    const auto startTime = std::chrono::steady_clock::now();

    FractureResult result;
    result.stats.sourceConvexCount = sourceConvexes.size();
    result.stats.patternCellCount = pattern.cells.size();

    auto finishResult = [&]() {
        result.stats.generatedConvexCount = result.convexes.size();
        result.stats.outputCompoundCount = result.compounds.size();
        result.stats.elapsedMilliseconds = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - startTime)
                                                .count();
        return result;
    };

    if (sourceConvexes.empty()) {
        result.warnings.push_back("No source convexes were provided.");
        return finishResult();
    }
    if (pattern.cells.empty()) {
        result.warnings.push_back("No fracture pattern cells were provided.");
        return finishResult();
    }

    Id nextConvexId = 1;
    std::map<Id, std::vector<Id>> compoundGroups;
    const ClipOptions clipOptions{options.epsilon};
    bool reachedPieceLimit = false;
    std::vector<PatternCell> transformedCells;
    const std::vector<PatternCell>* activeCells = &pattern.cells;
    const Bounds originalPatternBounds = unionBounds(pattern.cells);
    const Vec3 patternPivot = (originalPatternBounds.min + originalPatternBounds.max) * 0.5;
    const Vec3 patternSize = originalPatternBounds.max - originalPatternBounds.min;
    const double maximumPatternSize = std::max({patternSize.x, patternSize.y, patternSize.z});
    const double patternScale = request.localizePatternToImpactRadius
            && request.impactRadius >= 0.0
            && maximumPatternSize > options.epsilon
        ? std::max(2.0 * request.impactRadius / maximumPatternSize, options.epsilon)
        : 1.0;
    const bool transformPattern = !isZero(request.patternOffset, options.epsilon)
        || !isZero(request.patternNormal, options.epsilon)
        || std::abs(patternScale - 1.0) > options.epsilon;
    if (transformPattern) {
        transformedCells.reserve(pattern.cells.size());
        for (const PatternCell& cell : pattern.cells) {
            transformedCells.push_back(transformedCell(
                cell,
                patternPivot,
                request.patternOffset,
                request.patternNormal,
                patternScale,
                options.epsilon));
        }
        activeCells = &transformedCells;
    }
    ConvexPolyhedron activePatternDomain = makeBox(originalPatternBounds);
    if (transformPattern) {
        activePatternDomain = transformedPatternPolyhedron(
            activePatternDomain,
            patternPivot,
            request.patternOffset,
            request.patternNormal,
            patternScale,
            options.epsilon);
    }

    auto addPieceToGroup = [&](
        Id groupId,
        ConvexPolyhedron shape,
        bool ghost,
        const Bounds& sourceBounds,
        bool enforcePieceLimit = true) {
        if (enforcePieceLimit
            && request.maxPieces > 0
            && compoundGroups.find(groupId) == compoundGroups.end()
            && compoundGroups.size() >= request.maxPieces) {
            reachedPieceLimit = true;
            return false;
        }

        ConvexProxy proxy = makeProxy(nextConvexId++, std::move(shape), ghost, sourceBounds);
        if (proxy.volume <= options.epsilon) {
            return true;
        }

        const Id proxyId = proxy.id;
        result.convexes.push_back(std::move(proxy));
        compoundGroups[groupId].push_back(proxyId);
        return true;
    };

    for (const ConvexProxy& source : sourceConvexes) {
        if (reachedPieceLimit) {
            break;
        }

        const bool partial = request.impactRadius >= 0.0;
        if (partial && boundsOutsideSphere(source.bounds, request.impactPosition, request.impactRadius)) {
            if (!addPieceToGroup(0, source.shape, source.ghost, source.sourceBounds, false)) {
                break;
            }
            continue;
        }

        ConvexProxy insideSource = source;
        if (!convexContainsBounds(activePatternDomain, source.bounds, options.epsilon)) {
            const DomainSplit domainSplit = splitConvexByDomain(source.shape, activePatternDomain, clipOptions);
            for (const ConvexPolyhedron& exteriorShape : domainSplit.exterior) {
                if (!addPieceToGroup(0, exteriorShape, source.ghost, source.sourceBounds, false)) {
                    break;
                }
                ++result.stats.exteriorPieceCount;
            }
            if (reachedPieceLimit || !domainSplit.hasInside) {
                continue;
            }

            insideSource.shape = domainSplit.inside;
            refreshDerivedData(insideSource);
        }

        for (const PatternCell& cell : *activeCells) {
            if (!boundsOverlap(insideSource.bounds, cell.bounds, options.epsilon)) {
                ++result.stats.broadPhaseRejectCount;
                continue;
            }

            ++result.stats.clipTestCount;
            const ClipResult clipped = clipConvexByConvex(insideSource.shape, cell.shape, clipOptions);
            if (clipped.empty) {
                continue;
            }

            const Id groupId = cell.group == 0 ? cell.id : cell.group;
            if (!addPieceToGroup(groupId, clipped.polyhedron, source.ghost, insideSource.sourceBounds)) {
                break;
            }
        }
    }

    if (reachedPieceLimit) {
        // A runtime safety limit must never silently delete the unprocessed
        // remainder of the object. Roll the event back to its unfractured
        // proxies; callers still receive valid geometry and can retry with a
        // larger cap or a coarser pattern.
        result.convexes.clear();
        compoundGroups.clear();
        nextConvexId = 1;
        for (const ConvexProxy& source : sourceConvexes) {
            addPieceToGroup(0, source.shape, source.ghost, source.sourceBounds, false);
        }
        result.stats.exteriorPieceCount = 0;
        result.warnings.push_back(
            "Fracture was cancelled because maxPieces would be exceeded; source geometry was preserved.");
    }

    Id nextCompoundId = 1;
    for (const auto& group : compoundGroups) {
        if (!group.second.empty()) {
            // One pattern cell is one physical shard even when it intersects
            // several decomposition hulls. Exact coplanar-contact tests are too brittle
            // for approximate decomposition and previously split torus/cylinder
            // cells into independent spikes and cap fans.
            result.compounds.push_back(makeCompound(
                nextCompoundId++,
                group.first,
                group.second,
                result.convexes));
        }
    }

    return finishResult();
}

} // namespace bfx
