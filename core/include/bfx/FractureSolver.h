#pragma once

#include "bfx/FractureTypes.h"

namespace bfx {

struct FractureOptions {
    double epsilon = 1.0e-8;
};

FractureResult fractureConvexProxies(
    const std::vector<ConvexProxy>& sourceConvexes,
    const Pattern& pattern,
    const FractureRequest& request,
    const FractureOptions& options = {});

} // namespace bfx
