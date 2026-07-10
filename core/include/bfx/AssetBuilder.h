#pragma once

#include "bfx/AssetCache.h"
#include "bfx/PatternFactory.h"

#include <cstdint>
#include <string>
#include <vector>

namespace bfx {

enum class PreparedPatternKind {
    Grid,
    Voronoi,
    Radial,
    Slice,
};

struct BoundsAssetOptions {
    std::string patternName = "prepared-grid";
    Bounds proxyBounds{{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    PreparedPatternKind patternKind = PreparedPatternKind::Grid;
    std::uint32_t proxyCellsX = 1;
    std::uint32_t proxyCellsY = 1;
    std::uint32_t proxyCellsZ = 1;
    std::uint32_t cellsX = 2;
    std::uint32_t cellsY = 1;
    std::uint32_t cellsZ = 1;
    std::uint32_t siteCount = 8;
    std::uint32_t sectorCount = 8;
    double sliceAngleRadians = 0.6108652381980153;
    std::uint32_t seed = 1;
    GridPatternGrouping grouping = GridPatternGrouping::PerCell;
    std::vector<bool> occupiedProxyCells;
};

AssetCache makeBoundsAssetCache(const BoundsAssetOptions& options);
AssetCache makeConvexAssetCache(
    const BoundsAssetOptions& options,
    std::vector<ConvexPolyhedron> convexShapes);

} // namespace bfx
