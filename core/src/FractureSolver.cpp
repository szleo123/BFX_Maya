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

bool boundsContains(const Bounds& outer, const Bounds& inner, double epsilon)
{
    return inner.min.x >= outer.min.x - epsilon && inner.max.x <= outer.max.x + epsilon &&
        inner.min.y >= outer.min.y - epsilon && inner.max.y <= outer.max.y + epsilon &&
        inner.min.z >= outer.min.z - epsilon && inner.max.z <= outer.max.z + epsilon;
}

bool isZero(const Vec3& value, double epsilon)
{
    return std::abs(value.x) <= epsilon && std::abs(value.y) <= epsilon && std::abs(value.z) <= epsilon;
}

PatternCell translatedCell(const PatternCell& source, const Vec3& offset)
{
    PatternCell translated = source;
    for (Vec3& vertex : translated.shape.vertices) {
        vertex += offset;
    }
    translated.bounds.min += offset;
    translated.bounds.max += offset;
    return translated;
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

std::array<DomainPlane, 6> domainPlanes(const Bounds& domain)
{
    return {
        DomainPlane{
            Plane::fromPointNormal({domain.min.x, 0.0, 0.0}, {-1.0, 0.0, 0.0}),
            Plane::fromPointNormal({domain.min.x, 0.0, 0.0}, {1.0, 0.0, 0.0}),
        },
        DomainPlane{
            Plane::fromPointNormal({domain.max.x, 0.0, 0.0}, {1.0, 0.0, 0.0}),
            Plane::fromPointNormal({domain.max.x, 0.0, 0.0}, {-1.0, 0.0, 0.0}),
        },
        DomainPlane{
            Plane::fromPointNormal({0.0, domain.min.y, 0.0}, {0.0, -1.0, 0.0}),
            Plane::fromPointNormal({0.0, domain.min.y, 0.0}, {0.0, 1.0, 0.0}),
        },
        DomainPlane{
            Plane::fromPointNormal({0.0, domain.max.y, 0.0}, {0.0, 1.0, 0.0}),
            Plane::fromPointNormal({0.0, domain.max.y, 0.0}, {0.0, -1.0, 0.0}),
        },
        DomainPlane{
            Plane::fromPointNormal({0.0, 0.0, domain.min.z}, {0.0, 0.0, -1.0}),
            Plane::fromPointNormal({0.0, 0.0, domain.min.z}, {0.0, 0.0, 1.0}),
        },
        DomainPlane{
            Plane::fromPointNormal({0.0, 0.0, domain.max.z}, {0.0, 0.0, 1.0}),
            Plane::fromPointNormal({0.0, 0.0, domain.max.z}, {0.0, 0.0, -1.0}),
        },
    };
}

struct DomainSplit {
    ConvexPolyhedron inside;
    bool hasInside = false;
    std::vector<ConvexPolyhedron> exterior;
};

DomainSplit splitConvexByDomain(
    const ConvexPolyhedron& input,
    const Bounds& domain,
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

Compound makeCompound(Id id, const std::vector<Id>& convexIds, const std::vector<ConvexProxy>& convexes)
{
    Compound compound;
    compound.id = id;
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

std::array<double, 4> projectedFaceBounds(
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

    double minU = std::numeric_limits<double>::max();
    double minV = std::numeric_limits<double>::max();
    double maxU = std::numeric_limits<double>::lowest();
    double maxV = std::numeric_limits<double>::lowest();

    for (std::size_t vertexIndex : face.vertices) {
        const Vec3& vertex = polyhedron.vertices[vertexIndex];
        double u = vertex.x;
        double v = vertex.y;
        if (droppedAxis == 0) {
            u = vertex.y;
            v = vertex.z;
        } else if (droppedAxis == 1) {
            u = vertex.x;
            v = vertex.z;
        }

        minU = std::min(minU, u);
        minV = std::min(minV, v);
        maxU = std::max(maxU, u);
        maxV = std::max(maxV, v);
    }

    return {minU, minV, maxU, maxV};
}

bool projectedBoundsOverlapWithArea(
    const std::array<double, 4>& lhs,
    const std::array<double, 4>& rhs,
    double epsilon)
{
    const double overlapU = std::min(lhs[2], rhs[2]) - std::max(lhs[0], rhs[0]);
    const double overlapV = std::min(lhs[3], rhs[3]) - std::max(lhs[1], rhs[1]);
    return overlapU > epsilon && overlapV > epsilon;
}

bool facesShareContact(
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
    if (dot(lhsPlane.normal, rhsPlane.normal) > -1.0 + epsilon) {
        return false;
    }

    if (std::abs(lhsPlane.offset + rhsPlane.offset) > epsilon) {
        return false;
    }

    const auto lhsBounds = projectedFaceBounds(lhsPolyhedron, lhsFace, lhsPlane.normal);
    const auto rhsBounds = projectedFaceBounds(rhsPolyhedron, rhsFace, lhsPlane.normal);
    return projectedBoundsOverlapWithArea(lhsBounds, rhsBounds, epsilon);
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
    for (std::size_t i = 0; i < convexIds.size(); ++i) {
        for (std::size_t j = i + 1; j < convexIds.size(); ++j) {
            const ConvexProxy* lhs = proxyById[convexIds[i]];
            const ConvexProxy* rhs = proxyById[convexIds[j]];
            if (lhs != nullptr && rhs != nullptr && convexesShareContact(*lhs, *rhs, epsilon)) {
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
    if (!isZero(request.patternOffset, options.epsilon)) {
        transformedCells.reserve(pattern.cells.size());
        for (const PatternCell& cell : pattern.cells) {
            transformedCells.push_back(translatedCell(cell, request.patternOffset));
        }
        activeCells = &transformedCells;
    }
    const Bounds activePatternDomain = unionBounds(*activeCells);

    auto addPieceToGroup = [&](Id groupId, ConvexPolyhedron shape, bool ghost, const Bounds& sourceBounds) {
        if (request.maxPieces > 0 && result.convexes.size() >= request.maxPieces) {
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
            if (!addPieceToGroup(0, source.shape, source.ghost, source.sourceBounds)) {
                break;
            }
            continue;
        }

        ConvexProxy insideSource = source;
        if (!boundsContains(activePatternDomain, source.bounds, options.epsilon)) {
            const DomainSplit domainSplit = splitConvexByDomain(source.shape, activePatternDomain, clipOptions);
            for (const ConvexPolyhedron& exteriorShape : domainSplit.exterior) {
                if (!addPieceToGroup(0, exteriorShape, source.ghost, source.sourceBounds)) {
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
        result.warnings.push_back("Fracture stopped because maxPieces was reached.");
    }

    Id nextCompoundId = 1;
    for (const auto& group : compoundGroups) {
        for (const std::vector<Id>& island : splitIntoContactIslands(group.second, result.convexes, options.epsilon)) {
            if (!island.empty()) {
                result.compounds.push_back(makeCompound(nextCompoundId++, island, result.convexes));
            }
        }
    }

    return finishResult();
}

} // namespace bfx
