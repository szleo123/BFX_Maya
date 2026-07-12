#pragma once

#include "bfx/Geometry.h"

#include <cstdint>
#include <string>
#include <vector>

namespace bfx {

using Id = std::uint32_t;

struct ConvexProxy {
    Id id = 0;
    ConvexPolyhedron shape;
    Bounds bounds;
    Bounds sourceBounds;
    Vec3 centroid;
    double volume = 0.0;
    bool ghost = false;
};

struct PatternCell {
    Id id = 0;
    Id group = 0;
    ConvexPolyhedron shape;
    double volume = 0.0;
    Bounds bounds;
};

inline void refreshDerivedData(ConvexProxy& proxy)
{
    proxy.bounds = bfx::bounds(proxy.shape);
    proxy.centroid = centroid(proxy.shape);
    proxy.volume = volume(proxy.shape);
}

inline void refreshDerivedData(PatternCell& cell)
{
    cell.bounds = bfx::bounds(cell.shape);
    cell.volume = volume(cell.shape);
}

struct Pattern {
    std::string name;
    std::vector<PatternCell> cells;
};

struct Compound {
    Id id = 0;
    Id patternGroupId = 0;
    std::vector<Id> convexIds;
    Vec3 centroid;
};

struct FractureRequest {
    Vec3 impactPosition;
    Vec3 patternOffset;
    Vec3 patternNormal;
    double impactRadius = -1.0;
    double damageDepthRatio = 1.0;
    double damageSurfaceSpread = 1.0;
    double damageIrregularity = 0.0;
    bool localizePatternToImpactRadius = false;
    Id patternId = 0;
    std::uint32_t seed = 1;
    std::size_t maxPieces = 0;
};

struct FractureStats {
    std::size_t sourceConvexCount = 0;
    std::size_t patternCellCount = 0;
    std::size_t clipTestCount = 0;
    std::size_t broadPhaseRejectCount = 0;
    std::size_t exteriorPieceCount = 0;
    std::size_t generatedConvexCount = 0;
    std::size_t outputCompoundCount = 0;
    double elapsedMilliseconds = 0.0;
};

struct FractureResult {
    std::vector<ConvexProxy> convexes;
    std::vector<Compound> compounds;
    std::vector<std::string> warnings;
    FractureStats stats;
};

} // namespace bfx
