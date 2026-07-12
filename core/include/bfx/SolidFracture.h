#pragma once

#include "bfx/FractureTypes.h"
#include "bfx/VisualSolid.h"

#include <vector>

namespace bfx {

struct SolidShard {
    Id groupId = 0;
    VisualSolid solid;
};

struct SolidFractureStats {
    std::size_t testedCellCount = 0;
    std::size_t generatedShardCount = 0;
    double inputVolume = 0.0;
    double shardVolume = 0.0;
    double remainderVolume = 0.0;
    double elapsedMilliseconds = 0.0;
};

struct SolidFractureResult {
    std::vector<SolidShard> shards;
    // Aggregate remainder is retained for recursive Boolean fracture. Maya and
    // other physics consumers must instantiate remainderIslands instead.
    VisualSolid remainder;
    std::vector<VisualSolid> remainderIslands;
    std::vector<std::string> warnings;
    SolidStatus status = SolidStatus::InvalidMesh;
    SolidFractureStats stats;

    explicit operator bool() const { return status == SolidStatus::Ok; }
};

// Fractures the persistent render solid. Pattern cells are Boolean cutters;
// collision proxies are intentionally absent from this API.
SolidFractureResult fractureVisualSolid(
    const VisualSolid& source,
    const Pattern& pattern,
    const FractureRequest& request,
    double epsilon = 1.0e-8);

} // namespace bfx
