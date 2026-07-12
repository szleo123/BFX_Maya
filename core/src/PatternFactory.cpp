#include "bfx/PatternFactory.h"

#include "bfx/ConvexClipper.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace bfx {
namespace {

std::uint32_t clampedCellCount(std::uint32_t value)
{
    return std::max<std::uint32_t>(value, 1);
}

double lerp(double low, double high, std::uint32_t index, std::uint32_t count)
{
    const double t = static_cast<double>(index) / static_cast<double>(count);
    return low + (high - low) * t;
}

double lerp01(double low, double high, double t)
{
    return low + (high - low) * t;
}

double nextUnit(std::uint32_t& state)
{
    state = state * 1664525u + 1013904223u;
    return static_cast<double>(state >> 8) * (1.0 / 16777215.0);
}

constexpr double kPi = 3.141592653589793238462643383279502884;

std::array<Vec3, 8> boundsCorners(const Bounds& bounds)
{
    return {
        Vec3{bounds.min.x, bounds.min.y, bounds.min.z},
        Vec3{bounds.max.x, bounds.min.y, bounds.min.z},
        Vec3{bounds.min.x, bounds.max.y, bounds.min.z},
        Vec3{bounds.max.x, bounds.max.y, bounds.min.z},
        Vec3{bounds.min.x, bounds.min.y, bounds.max.z},
        Vec3{bounds.max.x, bounds.min.y, bounds.max.z},
        Vec3{bounds.min.x, bounds.max.y, bounds.max.z},
        Vec3{bounds.max.x, bounds.max.y, bounds.max.z},
    };
}

} // namespace

Pattern makeGridPattern(const GridPatternOptions& options)
{
    const std::uint32_t cellsX = clampedCellCount(options.cellsX);
    const std::uint32_t cellsY = clampedCellCount(options.cellsY);
    const std::uint32_t cellsZ = clampedCellCount(options.cellsZ);

    Pattern pattern;
    pattern.name = options.name;
    pattern.cells.reserve(static_cast<std::size_t>(cellsX) * cellsY * cellsZ);

    Id nextId = 1;
    for (std::uint32_t z = 0; z < cellsZ; ++z) {
        for (std::uint32_t y = 0; y < cellsY; ++y) {
            for (std::uint32_t x = 0; x < cellsX; ++x) {
                const Bounds cellBounds{
                    {
                        lerp(options.bounds.min.x, options.bounds.max.x, x, cellsX),
                        lerp(options.bounds.min.y, options.bounds.max.y, y, cellsY),
                        lerp(options.bounds.min.z, options.bounds.max.z, z, cellsZ),
                    },
                    {
                        lerp(options.bounds.min.x, options.bounds.max.x, x + 1, cellsX),
                        lerp(options.bounds.min.y, options.bounds.max.y, y + 1, cellsY),
                        lerp(options.bounds.min.z, options.bounds.max.z, z + 1, cellsZ),
                    },
                };

                PatternCell cell;
                cell.id = nextId++;
                cell.group = options.grouping == GridPatternGrouping::SingleGroup ? 1 : cell.id;
                cell.shape = makeBox(cellBounds);
                refreshDerivedData(cell);
                pattern.cells.push_back(std::move(cell));
            }
        }
    }

    return pattern;
}

Pattern makeRadialPattern(const RadialPatternOptions& options)
{
    const std::uint32_t sectorCount = clampedCellCount(options.sectorCount);
    const double angleStep = 2.0 * kPi / static_cast<double>(sectorCount);
    auto randomSigned = [&](std::uint32_t index) {
        std::uint32_t state = (options.seed == 0 ? 1u : options.seed)
            ^ (0x9e3779b9u + index * 0x85ebca6bu);
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<double>(state & 0xffffu) / 32767.5 - 1.0;
    };
    const double rotation = randomSigned(0) * angleStep * 0.5;
    std::vector<double> boundaries(sectorCount + 1, 0.0);
    boundaries.front() = options.startAngleRadians + rotation;
    for (std::uint32_t i = 1; i < sectorCount; ++i) {
        boundaries[i] = boundaries.front() + static_cast<double>(i) * angleStep
            + randomSigned(i) * angleStep * std::clamp(options.angleJitter, 0.0, 0.35);
    }
    boundaries.back() = boundaries.front() + 2.0 * kPi;

    Pattern pattern;
    pattern.name = options.name;
    pattern.cells.reserve(sectorCount);

    Id nextId = 1;
    for (std::uint32_t i = 0; i < sectorCount; ++i) {
        const double angle0 = boundaries[i];
        const double angle1 = boundaries[i + 1];

        const Vec3 dir0{std::cos(angle0), std::sin(angle0), 0.0};
        const Vec3 dir1{std::cos(angle1), std::sin(angle1), 0.0};
        const Vec3 inward0{-dir0.y, dir0.x, 0.0};
        const Vec3 inward1{dir1.y, -dir1.x, 0.0};

        ClipResult clipped = clipConvexByPlane(
            makeBox(options.bounds),
            Plane::fromPointNormal(options.center, inward0));
        if (clipped.empty) {
            continue;
        }

        clipped = clipConvexByPlane(
            clipped.polyhedron,
            Plane::fromPointNormal(options.center, inward1));
        if (clipped.empty) {
            continue;
        }

        PatternCell cell;
        cell.id = nextId++;
        cell.group = options.grouping == GridPatternGrouping::SingleGroup ? 1 : cell.id;
        cell.shape = std::move(clipped.polyhedron);
        refreshDerivedData(cell);
        if (cell.volume > 0.0) {
            pattern.cells.push_back(std::move(cell));
        }
    }

    return pattern;
}

Pattern makeSlicePattern(const SlicePatternOptions& options)
{
    const std::uint32_t sliceCount = clampedCellCount(options.sliceCount);
    Vec3 axis = normalized(options.normal);
    if (length(axis) <= std::numeric_limits<double>::epsilon()) {
        axis = {1.0, 0.0, 0.0};
    }

    double lowProjection = std::numeric_limits<double>::max();
    double highProjection = std::numeric_limits<double>::lowest();
    for (const Vec3& corner : boundsCorners(options.bounds)) {
        const double projected = dot(axis, corner);
        lowProjection = std::min(lowProjection, projected);
        highProjection = std::max(highProjection, projected);
    }

    Pattern pattern;
    pattern.name = options.name;
    pattern.cells.reserve(sliceCount);

    Id nextId = 1;
    for (std::uint32_t i = 0; i < sliceCount; ++i) {
        const double low = lerp(lowProjection, highProjection, i, sliceCount);
        const double high = lerp(lowProjection, highProjection, i + 1, sliceCount);

        ClipResult clipped = clipConvexByPlane(
            makeBox(options.bounds),
            Plane::fromPointNormal(axis * low, -axis));
        if (clipped.empty) {
            continue;
        }

        clipped = clipConvexByPlane(
            clipped.polyhedron,
            Plane::fromPointNormal(axis * high, axis));
        if (clipped.empty) {
            continue;
        }

        PatternCell cell;
        cell.id = nextId++;
        cell.group = options.grouping == GridPatternGrouping::SingleGroup ? 1 : cell.id;
        cell.shape = std::move(clipped.polyhedron);
        refreshDerivedData(cell);
        if (cell.volume > 0.0) {
            pattern.cells.push_back(std::move(cell));
        }
    }

    return pattern;
}

std::vector<Vec3> makeDeterministicSitesInBounds(
    const Bounds& bounds,
    std::uint32_t siteCount,
    std::uint32_t seed)
{
    std::vector<Vec3> sites;
    sites.reserve(siteCount);

    std::uint32_t state = seed == 0 ? 1u : seed;
    for (std::uint32_t i = 0; i < siteCount; ++i) {
        sites.push_back({
            lerp01(bounds.min.x, bounds.max.x, nextUnit(state)),
            lerp01(bounds.min.y, bounds.max.y, nextUnit(state)),
            lerp01(bounds.min.z, bounds.max.z, nextUnit(state)),
        });
    }

    return sites;
}

Pattern makeVoronoiPattern(const VoronoiPatternOptions& options)
{
    Pattern pattern;
    pattern.name = options.name;
    pattern.cells.reserve(options.sites.size());

    Id nextId = 1;
    for (std::size_t i = 0; i < options.sites.size(); ++i) {
        ConvexPolyhedron cellShape = makeBox(options.bounds);
        bool empty = false;

        for (std::size_t j = 0; j < options.sites.size(); ++j) {
            if (i == j) {
                continue;
            }

            const Vec3 normal = options.sites[j] - options.sites[i];
            if (length(normal) <= std::numeric_limits<double>::epsilon()) {
                continue;
            }

            const Vec3 midpoint = (options.sites[i] + options.sites[j]) * 0.5;
            const ClipResult clipped = clipConvexByPlane(
                cellShape,
                Plane::fromPointNormal(midpoint, normal));

            if (clipped.empty) {
                empty = true;
                break;
            }

            cellShape = clipped.polyhedron;
        }

        if (empty) {
            continue;
        }

        PatternCell cell;
        cell.id = nextId++;
        cell.group = options.grouping == GridPatternGrouping::SingleGroup ? 1 : cell.id;
        cell.shape = std::move(cellShape);
        refreshDerivedData(cell);
        if (cell.volume > 0.0) {
            pattern.cells.push_back(std::move(cell));
        }
    }

    return pattern;
}

} // namespace bfx
