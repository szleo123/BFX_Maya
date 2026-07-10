#pragma once

#include "bfx/FractureTypes.h"

#include <cstddef>
#include <string>
#include <vector>

namespace bfx {

struct AssetCache {
    int formatVersion = 1;
    std::vector<ConvexProxy> proxies;
    std::vector<Compound> compounds;
    std::vector<Pattern> patterns;
};

struct AssetCacheParseResult {
    AssetCache cache;
    bool ok = false;
    std::vector<std::string> errors;
};

struct AssetPatternSummary {
    std::string name;
    std::size_t cellCount = 0;
    std::size_t groupCount = 0;
    double totalCellVolume = 0.0;
    double minCellVolume = 0.0;
    double maxCellVolume = 0.0;
};

struct AssetCacheSummary {
    std::size_t proxyCount = 0;
    std::size_t compoundCount = 0;
    std::size_t patternCount = 0;
    double totalProxyVolume = 0.0;
    std::vector<AssetPatternSummary> patterns;
};

std::string serializeAssetCache(const AssetCache& cache);
AssetCacheParseResult deserializeAssetCache(const std::string& text);
AssetCacheSummary summarizeAssetCache(const AssetCache& cache);

} // namespace bfx
