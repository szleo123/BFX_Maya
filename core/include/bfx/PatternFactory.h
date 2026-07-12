#pragma once

#include "bfx/FractureTypes.h"

#include <cstdint>
#include <string>
#include <vector>

namespace bfx {

enum class GridPatternGrouping {
    PerCell,
    SingleGroup,
};

struct GridPatternOptions {
    std::string name = "grid";
    Bounds bounds{{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    std::uint32_t cellsX = 2;
    std::uint32_t cellsY = 1;
    std::uint32_t cellsZ = 1;
    GridPatternGrouping grouping = GridPatternGrouping::PerCell;
};

struct VoronoiPatternOptions {
    std::string name = "voronoi";
    Bounds bounds{{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    std::vector<Vec3> sites;
    GridPatternGrouping grouping = GridPatternGrouping::PerCell;
};

struct RadialPatternOptions {
    std::string name = "radial";
    Bounds bounds{{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    Vec3 center{0.0, 0.0, 0.0};
    std::uint32_t sectorCount = 8;
    double startAngleRadians = 0.0;
    GridPatternGrouping grouping = GridPatternGrouping::PerCell;
    std::uint32_t seed = 1;
    double angleJitter = 0.0;
};

struct SlicePatternOptions {
    std::string name = "slice";
    Bounds bounds{{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    Vec3 normal{1.0, 0.0, 0.0};
    std::uint32_t sliceCount = 4;
    GridPatternGrouping grouping = GridPatternGrouping::PerCell;
};

Pattern makeGridPattern(const GridPatternOptions& options);
Pattern makeVoronoiPattern(const VoronoiPatternOptions& options);
Pattern makeRadialPattern(const RadialPatternOptions& options);
Pattern makeSlicePattern(const SlicePatternOptions& options);
std::vector<Vec3> makeDeterministicSitesInBounds(
    const Bounds& bounds,
    std::uint32_t siteCount,
    std::uint32_t seed);

} // namespace bfx
