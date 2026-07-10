#pragma once

#include "bfx/Geometry.h"

namespace bfx {

struct ClipOptions {
    double epsilon = 1.0e-8;
};

struct ClipResult {
    ConvexPolyhedron polyhedron;
    bool empty = false;
};

ClipResult clipConvexByPlane(
    const ConvexPolyhedron& input,
    const Plane& clippingPlane,
    const ClipOptions& options = {});

ClipResult clipConvexByConvex(
    const ConvexPolyhedron& input,
    const ConvexPolyhedron& clippingConvex,
    const ClipOptions& options = {});

} // namespace bfx
