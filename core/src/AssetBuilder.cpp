#include "bfx/AssetBuilder.h"

#include <algorithm>
#include <cmath>

namespace bfx {
namespace {

std::uint32_t clampedCount(std::uint32_t value)
{
    return std::max<std::uint32_t>(value, 1);
}

double lerp(double low, double high, std::uint32_t index, std::uint32_t count)
{
    const double t = static_cast<double>(index) / static_cast<double>(count);
    return low + (high - low) * t;
}

Bounds subBounds(
    const Bounds& bounds,
    std::uint32_t x,
    std::uint32_t y,
    std::uint32_t z,
    std::uint32_t countX,
    std::uint32_t countY,
    std::uint32_t countZ)
{
    return {
        {
            lerp(bounds.min.x, bounds.max.x, x, countX),
            lerp(bounds.min.y, bounds.max.y, y, countY),
            lerp(bounds.min.z, bounds.max.z, z, countZ),
        },
        {
            lerp(bounds.min.x, bounds.max.x, x + 1, countX),
            lerp(bounds.min.y, bounds.max.y, y + 1, countY),
            lerp(bounds.min.z, bounds.max.z, z + 1, countZ),
        },
    };
}

std::size_t linearIndex(
    std::uint32_t x,
    std::uint32_t y,
    std::uint32_t z,
    std::uint32_t countX,
    std::uint32_t countY)
{
    return static_cast<std::size_t>(x)
        + static_cast<std::size_t>(countX) * (
            static_cast<std::size_t>(y)
            + static_cast<std::size_t>(countY) * static_cast<std::size_t>(z));
}

void addPreparedPattern(AssetCache& cache, const BoundsAssetOptions& options)
{
    if (options.patternKind == PreparedPatternKind::Voronoi) {
        std::vector<Vec3> sites = makeDeterministicSitesInBounds(
            options.proxyBounds, options.siteCount, options.seed);
        const Vec3 center = (options.proxyBounds.min + options.proxyBounds.max) * 0.5;
        for (std::size_t i = 0; i < sites.size(); ++i) {
            // Pull more sites toward the impact origin. After runtime
            // normalization this creates smaller central shards and larger
            // boundary shards without changing the outer damage envelope.
            const double t = sites.size() <= 1
                ? 1.0
                : static_cast<double>(i) / static_cast<double>(sites.size() - 1);
            const double factor = 0.28 + 0.72 * std::sqrt(t);
            sites[i] = center + (sites[i] - center) * factor;
        }
        cache.patterns.push_back(makeVoronoiPattern({
            options.patternName,
            options.proxyBounds,
            std::move(sites),
            options.grouping,
        }));
    } else if (options.patternKind == PreparedPatternKind::Radial) {
        RadialPatternOptions radial;
        radial.name = options.patternName;
        radial.bounds = options.proxyBounds;
        radial.center = (options.proxyBounds.min + options.proxyBounds.max) * 0.5;
        radial.sectorCount = options.sectorCount;
        radial.grouping = options.grouping;
        radial.seed = options.seed;
        radial.angleJitter = 0.18;
        cache.patterns.push_back(makeRadialPattern(radial));
    } else if (options.patternKind == PreparedPatternKind::Slice) {
        cache.patterns.push_back(makeSlicePattern({
            options.patternName,
            options.proxyBounds,
            {std::cos(options.sliceAngleRadians), std::sin(options.sliceAngleRadians), 0.0},
            options.cellsX,
            options.grouping,
        }));
    } else {
        cache.patterns.push_back(makeGridPattern({
            options.patternName,
            options.proxyBounds,
            options.cellsX,
            options.cellsY,
            options.cellsZ,
            options.grouping,
        }));
    }
}

} // namespace

AssetCache makeBoundsAssetCache(const BoundsAssetOptions& options)
{
    AssetCache cache;

    const std::uint32_t proxyCellsX = clampedCount(options.proxyCellsX);
    const std::uint32_t proxyCellsY = clampedCount(options.proxyCellsY);
    const std::uint32_t proxyCellsZ = clampedCount(options.proxyCellsZ);
    const std::size_t proxyCellCount =
        static_cast<std::size_t>(proxyCellsX)
        * static_cast<std::size_t>(proxyCellsY)
        * static_cast<std::size_t>(proxyCellsZ);
    const bool hasOccupancyMask = options.occupiedProxyCells.size() == proxyCellCount;

    Compound compound;
    compound.id = 1;

    Id nextProxyId = 1;
    double totalVolume = 0.0;
    for (std::uint32_t z = 0; z < proxyCellsZ; ++z) {
        for (std::uint32_t y = 0; y < proxyCellsY; ++y) {
            for (std::uint32_t x = 0; x < proxyCellsX; ++x) {
                if (hasOccupancyMask && !options.occupiedProxyCells[linearIndex(x, y, z, proxyCellsX, proxyCellsY)]) {
                    continue;
                }

                ConvexProxy proxy;
                proxy.id = nextProxyId++;
                proxy.shape = makeBox(subBounds(
                    options.proxyBounds,
                    x,
                    y,
                    z,
                    proxyCellsX,
                    proxyCellsY,
                    proxyCellsZ));
                refreshDerivedData(proxy);
                proxy.sourceBounds = proxy.bounds;

                compound.convexIds.push_back(proxy.id);
                compound.centroid += proxy.centroid * proxy.volume;
                totalVolume += proxy.volume;
                cache.proxies.push_back(std::move(proxy));
            }
        }
    }

    if (totalVolume != 0.0) {
        compound.centroid = compound.centroid / totalVolume;
    }
    if (!compound.convexIds.empty()) {
        cache.compounds.push_back(compound);
    }

    addPreparedPattern(cache, options);

    return cache;
}

AssetCache makeConvexAssetCache(
    const BoundsAssetOptions& options,
    std::vector<ConvexPolyhedron> convexShapes)
{
    AssetCache cache;
    Compound compound;
    compound.id = 1;
    double totalVolume = 0.0;

    Id nextProxyId = 1;
    for (ConvexPolyhedron& shape : convexShapes) {
        if (shape.vertices.size() < 4 || shape.faces.size() < 4) {
            continue;
        }
        orientFacesOutward(shape);
        ConvexProxy proxy;
        proxy.id = nextProxyId++;
        proxy.shape = std::move(shape);
        refreshDerivedData(proxy);
        if (proxy.volume <= 1.0e-12) {
            continue;
        }
        proxy.sourceBounds = proxy.bounds;
        compound.convexIds.push_back(proxy.id);
        compound.centroid += proxy.centroid * proxy.volume;
        totalVolume += proxy.volume;
        cache.proxies.push_back(std::move(proxy));
    }

    if (totalVolume > 0.0) {
        compound.centroid = compound.centroid / totalVolume;
        cache.compounds.push_back(std::move(compound));
    }
    addPreparedPattern(cache, options);
    return cache;
}

} // namespace bfx
