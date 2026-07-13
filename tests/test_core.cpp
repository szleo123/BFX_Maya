#include "bfx/AssetBuilder.h"
#include "bfx/AssetCache.h"
#include "bfx/ConvexClipper.h"
#include "bfx/FractureSolver.h"
#include "bfx/FractureTypes.h"
#include "bfx/PatternFactory.h"
#include "bfx/SourceMeshSnapshot.h"
#include "bfx/SolidFracture.h"
#include "bfx/VisualSolid.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <map>
#include <set>
#include <vector>

namespace {

bool nearlyEqual(double lhs, double rhs, double epsilon = 1.0e-8)
{
    return std::abs(lhs - rhs) <= epsilon;
}

bool hasClosedTwoManifoldEdges(const bfx::ConvexPolyhedron& polyhedron)
{
    std::map<std::pair<std::size_t, std::size_t>, int> edgeUses;
    for (const bfx::Face& face : polyhedron.faces) {
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            std::size_t lhs = face.vertices[i];
            std::size_t rhs = face.vertices[(i + 1) % face.vertices.size()];
            if (rhs < lhs) {
                std::swap(lhs, rhs);
            }
            ++edgeUses[{lhs, rhs}];
        }
    }
    return !edgeUses.empty() && std::all_of(
        edgeUses.begin(),
        edgeUses.end(),
        [](const auto& edge) { return edge.second == 2; });
}

void testBoxVolume()
{
    const bfx::ConvexPolyhedron box = bfx::makeBox({{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    assert(box.vertices.size() == 8);
    assert(box.faces.size() == 6);
    assert(nearlyEqual(bfx::volume(box), 8.0));
}

void testTriangleBoundsIntersectionUsesSeparatingAxes()
{
    const bfx::Bounds box{{-0.5, -0.5, -0.5}, {0.5, 0.5, 0.5}};
    assert(bfx::triangleIntersectsBounds(
        {-1.0, 0.0, 0.0},
        {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0},
        box));
    assert(bfx::triangleIntersectsBounds(
        {0.5, -0.25, -0.25},
        {0.5, 0.25, -0.25},
        {0.5, 0.0, 0.25},
        box));
    assert(!bfx::triangleIntersectsBounds(
        {0.4, 1.0, 0.0},
        {1.0, 0.4, 0.0},
        {1.0, 1.0, 0.0},
        box));
}

void testClipBoxInHalf()
{
    const bfx::ConvexPolyhedron box = bfx::makeBox({{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::Plane keepNegativeX = bfx::Plane::fromPointNormal({0.0, 0.0, 0.0}, {1.0, 0.0, 0.0});

    const bfx::ClipResult clipped = bfx::clipConvexByPlane(box, keepNegativeX);

    assert(!clipped.empty);
    assert(nearlyEqual(bfx::volume(clipped.polyhedron), 4.0));

    const bfx::Bounds clippedBounds = bfx::bounds(clipped.polyhedron);
    assert(nearlyEqual(clippedBounds.min.x, -1.0));
    assert(nearlyEqual(clippedBounds.max.x, 0.0));
}

void testFractureTypesAreCoreOnly()
{
    bfx::ConvexProxy proxy;
    proxy.id = 7;
    proxy.shape = bfx::makeBox({{0.0, 0.0, 0.0}, {1.0, 1.0, 1.0}});
    bfx::refreshDerivedData(proxy);

    bfx::Pattern pattern;
    pattern.name = "unit-test-pattern";
    pattern.cells.push_back({1, 1, proxy.shape, proxy.volume});

    bfx::FractureRequest request;
    request.impactPosition = {0.5, 0.5, 0.5};
    request.impactRadius = 1.0;

    assert(proxy.id == 7);
    assert(pattern.cells.size() == 1);
    assert(nearlyEqual(request.impactRadius, 1.0));
}

bfx::ConvexProxy makeProxy(bfx::Id id, const bfx::Bounds& bounds)
{
    bfx::ConvexProxy proxy;
    proxy.id = id;
    proxy.shape = bfx::makeBox(bounds);
    bfx::refreshDerivedData(proxy);
    proxy.sourceBounds = proxy.bounds;
    return proxy;
}

bfx::ConvexProxy makeTriangularPrism(
    bfx::Id id,
    const std::array<bfx::Vec3, 3>& triangle,
    double lowZ,
    double highZ)
{
    bfx::ConvexProxy proxy;
    proxy.id = id;
    proxy.shape.vertices = {
        {triangle[0].x, triangle[0].y, lowZ},
        {triangle[1].x, triangle[1].y, lowZ},
        {triangle[2].x, triangle[2].y, lowZ},
        {triangle[0].x, triangle[0].y, highZ},
        {triangle[1].x, triangle[1].y, highZ},
        {triangle[2].x, triangle[2].y, highZ},
    };
    proxy.shape.faces = {
        {{0, 1, 2}},
        {{3, 5, 4}},
        {{0, 3, 4, 1}},
        {{1, 4, 5, 2}},
        {{2, 5, 3, 0}},
    };
    bfx::orientFacesOutward(proxy.shape);
    bfx::refreshDerivedData(proxy);
    proxy.sourceBounds = proxy.bounds;
    return proxy;
}

bfx::Pattern makeTwoCellSplitPattern(bool sameGroup = false)
{
    return bfx::makeGridPattern({
        "split-x",
        {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}},
        2,
        1,
        1,
        sameGroup ? bfx::GridPatternGrouping::SingleGroup : bfx::GridPatternGrouping::PerCell,
    });
}

void testConvexPatternClipsBoxIntoTwoPieces()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::Pattern pattern = makeTwoCellSplitPattern();

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, {});

    assert(result.warnings.empty());
    assert(result.convexes.size() == 2);
    assert(result.compounds.size() == 2);
    assert(nearlyEqual(result.convexes[0].volume, 4.0));
    assert(nearlyEqual(result.convexes[1].volume, 4.0));

    const bfx::Bounds leftBounds = bfx::bounds(result.convexes[0].shape);
    const bfx::Bounds rightBounds = bfx::bounds(result.convexes[1].shape);
    assert(nearlyEqual(leftBounds.max.x, 0.0));
    assert(nearlyEqual(rightBounds.min.x, 0.0));
    assert(nearlyEqual(result.convexes[0].bounds.max.x, leftBounds.max.x));
    assert(nearlyEqual(result.convexes[1].bounds.min.x, rightBounds.min.x));
}

void testPatternOffsetMovesRuntimeSplit()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::Pattern pattern = bfx::makeGridPattern({
        "wide-offset-split",
        {{-1.5, -1.0, -1.0}, {1.5, 1.0, 1.0}},
        2,
        1,
        1,
        bfx::GridPatternGrouping::PerCell,
    });

    bfx::FractureRequest request;
    request.patternOffset = {0.5, 0.0, 0.0};

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, request);

    assert(result.warnings.empty());
    assert(result.convexes.size() == 2);
    assert(result.compounds.size() == 2);

    const bfx::Bounds leftBounds = bfx::bounds(result.convexes[0].shape);
    const bfx::Bounds rightBounds = bfx::bounds(result.convexes[1].shape);
    assert(nearlyEqual(leftBounds.max.x, 0.5));
    assert(nearlyEqual(rightBounds.min.x, 0.5));
    assert(nearlyEqual(result.convexes[0].volume, 6.0));
    assert(nearlyEqual(result.convexes[1].volume, 2.0));
}

void testPatternOffsetPreservesExteriorRemainder()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::Pattern pattern = makeTwoCellSplitPattern();

    bfx::FractureRequest request;
    request.patternOffset = {0.5, 0.0, 0.0};

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, request);

    assert(result.warnings.empty());
    assert(result.convexes.size() == 3);
    assert(result.compounds.size() == 3);
    assert(result.stats.exteriorPieceCount == 1);

    double totalVolume = 0.0;
    for (const bfx::ConvexProxy& proxy : result.convexes) {
        totalVolume += proxy.volume;
    }
    assert(nearlyEqual(totalVolume, source.volume));
    assert(nearlyEqual(result.convexes[0].bounds.min.x, -1.0));
    assert(nearlyEqual(result.convexes[0].bounds.max.x, -0.5));
    assert(nearlyEqual(result.convexes[1].bounds.min.x, -0.5));
    assert(nearlyEqual(result.convexes[1].bounds.max.x, 0.5));
    assert(nearlyEqual(result.convexes[2].bounds.min.x, 0.5));
    assert(nearlyEqual(result.convexes[2].bounds.max.x, 1.0));
}

void testPatternNormalRotatesRuntimeSplit()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::Pattern pattern = makeTwoCellSplitPattern();
    bfx::FractureRequest request;
    request.patternNormal = {1.0, 0.0, 0.0};

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, request);
    assert(result.warnings.empty());
    assert(result.convexes.size() == 2);
    assert(result.compounds.size() == 2);

    const bfx::Bounds first = result.convexes[0].bounds;
    const bfx::Bounds second = result.convexes[1].bounds;
    assert(
        (nearlyEqual(first.max.z, 0.0) && nearlyEqual(second.min.z, 0.0))
        || (nearlyEqual(second.max.z, 0.0) && nearlyEqual(first.min.z, 0.0)));
}

void testRotatedPatternDomainPreservesExteriorVolume()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-2.0, -2.0, -2.0}, {2.0, 2.0, 2.0}});
    const bfx::Pattern pattern = bfx::makeGridPattern({
        "rotated-small-domain",
        {{-1.0, -0.75, -0.5}, {1.0, 0.75, 0.5}},
        2,
        1,
        1,
        bfx::GridPatternGrouping::PerCell,
    });
    bfx::FractureRequest request;
    request.patternOffset = {0.2, -0.1, 0.3};
    request.patternNormal = {1.0, 1.0, 1.0};

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, request);
    assert(result.warnings.empty());
    assert(result.stats.exteriorPieceCount > 0);
    double resultVolume = 0.0;
    for (const bfx::ConvexProxy& proxy : result.convexes) {
        resultVolume += proxy.ghost ? -proxy.volume : proxy.volume;
    }
    assert(nearlyEqual(resultVolume, source.volume, 1.0e-6));
}

void testPatternCellGroupsFormOneCompound()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::Pattern pattern = makeTwoCellSplitPattern(true);

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, {});

    assert(result.convexes.size() == 2);
    assert(result.compounds.size() == 1);
    assert(result.compounds[0].convexIds.size() == 2);
    assert(nearlyEqual(result.compounds[0].centroid.x, 0.0));
}

void testDisconnectedPiecesInSamePatternGroupRemainOneShard()
{
    const bfx::ConvexProxy left = makeProxy(1, {{-3.0, -0.5, -0.5}, {-2.0, 0.5, 0.5}});
    const bfx::ConvexProxy right = makeProxy(2, {{2.0, -0.5, -0.5}, {3.0, 0.5, 0.5}});

    bfx::Pattern pattern;
    pattern.name = "single-large-cell";
    bfx::PatternCell cell;
    cell.id = 1;
    cell.group = 9;
    cell.shape = bfx::makeBox({{-4.0, -1.0, -1.0}, {4.0, 1.0, 1.0}});
    bfx::refreshDerivedData(cell);
    pattern.cells.push_back(cell);

    const bfx::FractureResult result = bfx::fractureConvexProxies({left, right}, pattern, {});

    assert(result.convexes.size() == 2);
    assert(result.compounds.size() == 1);
    assert(result.compounds[0].convexIds.size() == 2);
}

void testCoplanarFaceBoundsDoNotCreateFalseContact()
{
    const bfx::ConvexProxy lower = makeTriangularPrism(
        1,
        {{{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {0.0, 2.0, 0.0}}},
        -1.0,
        0.0);
    const bfx::ConvexProxy upper = makeTriangularPrism(
        2,
        {{{2.0, 2.0, 0.0}, {2.0, 0.9, 0.0}, {0.9, 2.0, 0.0}}},
        0.0,
        1.0);

    // Their coplanar triangular faces have overlapping 2D AABBs but a real
    // gap between the polygons. A bounds-only test incorrectly joins them.
    assert(!bfx::coplanarOpposingFacesOverlapWithArea(
        lower.shape,
        lower.shape.faces[1],
        upper.shape,
        upper.shape.faces[0]));

    bfx::Pattern pattern;
    pattern.name = "triangular-prism-contact";
    bfx::PatternCell cell;
    cell.id = 1;
    cell.group = 1;
    cell.shape = bfx::makeBox({{-1.0, -1.0, -1.0}, {3.0, 3.0, 1.0}});
    bfx::refreshDerivedData(cell);
    pattern.cells.push_back(cell);

    const bfx::FractureResult result = bfx::fractureConvexProxies({lower, upper}, pattern, {});
    assert(result.convexes.size() == 2);
    assert(result.compounds.size() == 1);
    assert(result.compounds[0].convexIds.size() == 2);
}

void testPartialFractureSkipsUnaffectedProxy()
{
    const bfx::ConvexProxy source = makeProxy(9, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::Pattern pattern = makeTwoCellSplitPattern();

    bfx::FractureRequest request;
    request.impactPosition = {10.0, 0.0, 0.0};
    request.impactRadius = 1.0;

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, request);

    assert(result.convexes.size() == 1);
    assert(result.compounds.size() == 1);
    assert(nearlyEqual(result.convexes[0].volume, source.volume));
    assert(nearlyEqual(result.compounds[0].centroid.x, 0.0));
}

void testPartialFractureWithPreparedProxyGrid()
{
    bfx::BoundsAssetOptions options;
    options.patternName = "partial-proxy-grid";
    options.proxyBounds = {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    options.proxyCellsX = 2;
    options.cellsX = 2;
    options.cellsY = 1;
    options.cellsZ = 1;
    options.grouping = bfx::GridPatternGrouping::PerCell;

    const bfx::AssetCache cache = bfx::makeBoundsAssetCache(options);
    assert(cache.proxies.size() == 2);
    assert(cache.compounds.size() == 1);
    assert(cache.compounds[0].convexIds.size() == 2);
    assert(nearlyEqual(cache.compounds[0].centroid.x, 0.0));

    bfx::FractureRequest request;
    request.impactPosition = {-0.5, 0.0, 0.0};
    request.impactRadius = 0.25;

    const bfx::FractureResult result = bfx::fractureConvexProxies(cache.proxies, cache.patterns[0], request);

    assert(result.warnings.empty());
    assert(result.convexes.size() == 2);
    assert(result.compounds.size() == 2);
    assert(result.stats.clipTestCount == 2);

    bool foundUnchangedRightProxy = false;
    for (const bfx::ConvexProxy& proxy : result.convexes) {
        if (nearlyEqual(proxy.bounds.min.x, 0.0) && nearlyEqual(proxy.bounds.max.x, 1.0)) {
            foundUnchangedRightProxy = true;
            assert(nearlyEqual(proxy.volume, 4.0));
        }
    }
    assert(foundUnchangedRightProxy);
}

void testLocalizedPatternPreservesRemainderVolume()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-2.0, -2.0, -2.0}, {2.0, 2.0, 2.0}});
    const bfx::Pattern pattern = bfx::makeGridPattern({
        "localized-impact",
        source.bounds,
        2,
        1,
        1,
        bfx::GridPatternGrouping::PerCell,
    });
    bfx::FractureRequest request;
    request.impactPosition = {2.0, 0.0, 0.0};
    request.patternOffset = {2.0, 0.0, 0.0};
    request.impactRadius = 0.5;
    request.localizePatternToImpactRadius = true;

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, request);
    double outputVolume = 0.0;
    for (const bfx::ConvexProxy& proxy : result.convexes) {
        outputVolume += proxy.volume;
    }
    assert(result.compounds.size() >= 2);
    assert(result.stats.exteriorPieceCount > 0);
    assert(nearlyEqual(outputVolume, source.volume, 1.0e-5));
}

void testFractureStatsAndMaxPieces()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::Pattern pattern = bfx::makeGridPattern({
        "limited-grid",
        {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}},
        2,
        2,
        1,
        bfx::GridPatternGrouping::PerCell,
    });

    bfx::FractureRequest request;
    request.maxPieces = 3;

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, request);

    assert(result.convexes.size() == 1);
    assert(result.compounds.size() == 1);
    assert(!result.warnings.empty());
    assert(result.warnings[0].find("source geometry was preserved") != std::string::npos);
    assert(nearlyEqual(result.convexes[0].volume, source.volume));
    assert(result.stats.sourceConvexCount == 1);
    assert(result.stats.patternCellCount == 4);
    assert(result.stats.clipTestCount == 4);
    assert(result.stats.broadPhaseRejectCount == 0);
    assert(result.stats.exteriorPieceCount == 0);
    assert(result.stats.generatedConvexCount == 1);
    assert(result.stats.outputCompoundCount == 1);
    assert(result.stats.elapsedMilliseconds >= 0.0);

    bfx::BoundsAssetOptions preparedOptions;
    preparedOptions.proxyCellsX = 2;
    preparedOptions.cellsX = 4;
    const bfx::AssetCache prepared = bfx::makeBoundsAssetCache(preparedOptions);
    bfx::FractureRequest preparedRequest;
    preparedRequest.maxPieces = 1;
    const bfx::FractureResult preparedResult =
        bfx::fractureConvexProxies(prepared.proxies, prepared.patterns[0], preparedRequest);
    assert(preparedResult.convexes.size() == 2);
    assert(preparedResult.compounds.size() == 1);
    double preservedVolume = 0.0;
    for (const bfx::ConvexProxy& proxy : preparedResult.convexes) {
        preservedVolume += proxy.volume;
    }
    assert(nearlyEqual(preservedVolume, 8.0));
}

void testFractureBroadPhaseSkipsSeparatedCells()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});

    bfx::Pattern pattern;
    pattern.name = "broad-phase-pattern";
    bfx::PatternCell overlappingCell;
    overlappingCell.id = 1;
    overlappingCell.group = 1;
    overlappingCell.shape = bfx::makeBox({{-1.0, -1.0, -1.0}, {0.0, 1.0, 1.0}});
    bfx::refreshDerivedData(overlappingCell);
    pattern.cells.push_back(overlappingCell);

    bfx::PatternCell separatedCell;
    separatedCell.id = 2;
    separatedCell.group = 2;
    separatedCell.shape = bfx::makeBox({{10.0, 10.0, 10.0}, {11.0, 11.0, 11.0}});
    bfx::refreshDerivedData(separatedCell);
    pattern.cells.push_back(separatedCell);

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, {});

    assert(result.warnings.empty());
    assert(result.convexes.size() == 1);
    assert(result.compounds.size() == 1);
    assert(result.stats.patternCellCount == 2);
    assert(result.stats.clipTestCount == 1);
    assert(result.stats.broadPhaseRejectCount == 1);
}

void testGridPatternGeneration()
{
    const bfx::Pattern pattern = bfx::makeGridPattern({
        "four-cell-grid",
        {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}},
        2,
        2,
        1,
        bfx::GridPatternGrouping::SingleGroup,
    });

    assert(pattern.name == "four-cell-grid");
    assert(pattern.cells.size() == 4);

    double totalVolume = 0.0;
    for (const bfx::PatternCell& cell : pattern.cells) {
        totalVolume += cell.volume;
        assert(cell.group == 1);
        assert(nearlyEqual(cell.volume, 2.0));
    }
    assert(nearlyEqual(totalVolume, 8.0));
}

void testGridPatternFracturesIntoConnectedGroup()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::Pattern pattern = bfx::makeGridPattern({
        "connected-grid",
        {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}},
        2,
        2,
        1,
        bfx::GridPatternGrouping::SingleGroup,
    });

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, {});

    assert(result.warnings.empty());
    assert(result.convexes.size() == 4);
    assert(result.compounds.size() == 1);
    assert(result.compounds[0].convexIds.size() == 4);
}

void testDeterministicVoronoiSites()
{
    const bfx::Bounds sourceBounds{{-2.0, -1.0, -3.0}, {2.0, 1.0, 3.0}};
    const std::vector<bfx::Vec3> first = bfx::makeDeterministicSitesInBounds(sourceBounds, 6, 42);
    const std::vector<bfx::Vec3> second = bfx::makeDeterministicSitesInBounds(sourceBounds, 6, 42);

    assert(first.size() == 6);
    assert(second.size() == 6);

    for (std::size_t i = 0; i < first.size(); ++i) {
        assert(nearlyEqual(first[i].x, second[i].x));
        assert(nearlyEqual(first[i].y, second[i].y));
        assert(nearlyEqual(first[i].z, second[i].z));
        assert(first[i].x >= sourceBounds.min.x && first[i].x <= sourceBounds.max.x);
        assert(first[i].y >= sourceBounds.min.y && first[i].y <= sourceBounds.max.y);
        assert(first[i].z >= sourceBounds.min.z && first[i].z <= sourceBounds.max.z);
    }
}

void testVoronoiPatternTwoSitesSplitsBox()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::Pattern pattern = bfx::makeVoronoiPattern({
        "two-site-voronoi",
        {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}},
        {{-0.5, 0.0, 0.0}, {0.5, 0.0, 0.0}},
        bfx::GridPatternGrouping::PerCell,
    });

    assert(pattern.name == "two-site-voronoi");
    assert(pattern.cells.size() == 2);

    double totalVolume = 0.0;
    for (const bfx::PatternCell& cell : pattern.cells) {
        totalVolume += cell.volume;
        assert(nearlyEqual(cell.volume, 4.0));
    }
    assert(nearlyEqual(totalVolume, 8.0));

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, {});
    assert(result.warnings.empty());
    assert(result.convexes.size() == 2);
    assert(result.compounds.size() == 2);
}

void testRadialPatternGeneration()
{
    const bfx::Pattern pattern = bfx::makeRadialPattern({
        "four-sector-radial",
        {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}},
        {0.0, 0.0, 0.0},
        4,
        0.0,
        bfx::GridPatternGrouping::PerCell,
    });

    assert(pattern.name == "four-sector-radial");
    assert(pattern.cells.size() == 4);

    double totalVolume = 0.0;
    for (const bfx::PatternCell& cell : pattern.cells) {
        totalVolume += cell.volume;
        assert(nearlyEqual(cell.volume, 2.0));
    }
    assert(nearlyEqual(totalVolume, 8.0));
}

void testRadialPatternFracturesBox()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::Pattern pattern = bfx::makeRadialPattern({
        "radial-fracture",
        {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}},
        {0.0, 0.0, 0.0},
        8,
        0.0,
        bfx::GridPatternGrouping::PerCell,
    });

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, {});

    assert(result.warnings.empty());
    assert(result.convexes.size() == 8);
    assert(result.compounds.size() == 8);
    for (const bfx::ConvexProxy& proxy : result.convexes) {
        assert(hasClosedTwoManifoldEdges(proxy.shape));
    }
}

void testSlicePatternGeneration()
{
    const bfx::Pattern pattern = bfx::makeSlicePattern({
        "four-slice-pattern",
        {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}},
        {1.0, 1.0, 0.0},
        4,
        bfx::GridPatternGrouping::PerCell,
    });

    assert(pattern.name == "four-slice-pattern");
    assert(pattern.cells.size() == 4);

    double totalVolume = 0.0;
    for (const bfx::PatternCell& cell : pattern.cells) {
        totalVolume += cell.volume;
        assert(cell.volume > 0.0);
    }
    assert(nearlyEqual(totalVolume, 8.0, 1.0e-6));
}

void testSlicePatternFracturesBox()
{
    const bfx::ConvexProxy source = makeProxy(1, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::Pattern pattern = bfx::makeSlicePattern({
        "slice-fracture",
        {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}},
        {1.0, 0.5, 0.0},
        5,
        bfx::GridPatternGrouping::PerCell,
    });

    const bfx::FractureResult result = bfx::fractureConvexProxies({source}, pattern, {});

    assert(result.warnings.empty());
    assert(result.convexes.size() == 5);
    assert(result.compounds.size() == 5);
}

void testBoundsAssetBuilderCreatesFracturableCache()
{
    bfx::BoundsAssetOptions options;
    options.patternName = "prepared-test-grid";
    options.proxyBounds = {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    options.cellsX = 2;
    options.cellsY = 1;
    options.cellsZ = 1;
    options.grouping = bfx::GridPatternGrouping::PerCell;

    const bfx::AssetCache cache = bfx::makeBoundsAssetCache(options);

    assert(cache.proxies.size() == 1);
    assert(cache.compounds.size() == 1);
    assert(cache.patterns.size() == 1);
    assert(cache.patterns[0].cells.size() == 2);
    assert(nearlyEqual(cache.proxies[0].volume, 8.0));

    const bfx::FractureResult result = bfx::fractureConvexProxies(cache.proxies, cache.patterns[0], {});
    assert(result.warnings.empty());
    assert(result.convexes.size() == 2);
    assert(result.compounds.size() == 2);
}

void testConvexAssetBuilderUsesProvidedHulls()
{
    bfx::BoundsAssetOptions options;
    options.proxyBounds = {{-2.0, -1.0, -1.0}, {2.0, 1.0, 1.0}};
    options.cellsX = 4;
    std::vector<bfx::ConvexPolyhedron> hulls;
    hulls.push_back(bfx::makeBox({{-2.0, -1.0, -1.0}, {0.0, 1.0, 1.0}}));
    hulls.push_back(bfx::makeBox({{0.0, -1.0, -1.0}, {2.0, 1.0, 1.0}}));

    const bfx::AssetCache cache = bfx::makeConvexAssetCache(options, std::move(hulls));
    assert(cache.proxies.size() == 2);
    assert(cache.compounds.size() == 1);
    assert(cache.compounds.front().convexIds.size() == 2);
    assert(cache.patterns.size() == 1);
    assert(cache.patterns.front().cells.size() == 4);
    assert(nearlyEqual(cache.proxies[0].volume + cache.proxies[1].volume, 16.0));
}

void testBoundsAssetBuilderCreatesProxyGridCache()
{
    bfx::BoundsAssetOptions options;
    options.patternName = "prepared-proxy-grid";
    options.proxyBounds = {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    options.proxyCellsX = 2;
    options.proxyCellsY = 2;
    options.proxyCellsZ = 1;
    options.cellsX = 2;
    options.cellsY = 2;
    options.cellsZ = 1;

    const bfx::AssetCache cache = bfx::makeBoundsAssetCache(options);

    assert(cache.proxies.size() == 4);
    assert(cache.compounds.size() == 1);
    assert(cache.compounds[0].convexIds.size() == 4);
    assert(cache.patterns.size() == 1);
    assert(cache.patterns[0].cells.size() == 4);
    assert(nearlyEqual(cache.proxies[0].volume, 2.0));
    assert(nearlyEqual(cache.compounds[0].centroid.x, 0.0));
    assert(nearlyEqual(cache.compounds[0].centroid.y, 0.0));
}

void testBoundsAssetBuilderCreatesMaskedProxyGridCache()
{
    bfx::BoundsAssetOptions options;
    options.patternName = "masked-proxy-grid";
    options.proxyBounds = {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    options.proxyCellsX = 2;
    options.proxyCellsY = 2;
    options.proxyCellsZ = 1;
    options.cellsX = 2;
    options.cellsY = 2;
    options.cellsZ = 1;
    options.occupiedProxyCells = {true, false, false, true};

    const bfx::AssetCache cache = bfx::makeBoundsAssetCache(options);

    assert(cache.proxies.size() == 2);
    assert(cache.compounds.size() == 1);
    assert(cache.compounds[0].convexIds.size() == 2);
    assert(nearlyEqual(cache.proxies[0].bounds.min.x, -1.0));
    assert(nearlyEqual(cache.proxies[0].bounds.max.x, 0.0));
    assert(nearlyEqual(cache.proxies[0].bounds.min.y, -1.0));
    assert(nearlyEqual(cache.proxies[0].bounds.max.y, 0.0));
    assert(nearlyEqual(cache.proxies[1].bounds.min.x, 0.0));
    assert(nearlyEqual(cache.proxies[1].bounds.max.x, 1.0));
    assert(nearlyEqual(cache.proxies[1].bounds.min.y, 0.0));
    assert(nearlyEqual(cache.proxies[1].bounds.max.y, 1.0));
    assert(nearlyEqual(cache.compounds[0].centroid.x, 0.0));
    assert(nearlyEqual(cache.compounds[0].centroid.y, 0.0));
}

void testBoundsAssetBuilderCreatesVoronoiCache()
{
    bfx::BoundsAssetOptions options;
    options.patternName = "prepared-test-voronoi";
    options.proxyBounds = {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    options.patternKind = bfx::PreparedPatternKind::Voronoi;
    options.siteCount = 8;
    options.seed = 7;
    options.grouping = bfx::GridPatternGrouping::PerCell;

    const bfx::AssetCache cache = bfx::makeBoundsAssetCache(options);

    assert(cache.proxies.size() == 1);
    assert(cache.compounds.size() == 1);
    assert(cache.patterns.size() == 1);
    assert(cache.patterns[0].name == "prepared-test-voronoi");
    assert(cache.patterns[0].cells.size() == 8);

    const bfx::FractureResult result = bfx::fractureConvexProxies(cache.proxies, cache.patterns[0], {});
    assert(result.warnings.empty());
    assert(result.convexes.size() == 8);
    assert(result.compounds.size() == 8);
}

void testBoundsAssetBuilderCreatesRadialCache()
{
    bfx::BoundsAssetOptions options;
    options.patternName = "prepared-test-radial";
    options.proxyBounds = {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    options.patternKind = bfx::PreparedPatternKind::Radial;
    options.sectorCount = 6;
    options.grouping = bfx::GridPatternGrouping::PerCell;

    const bfx::AssetCache cache = bfx::makeBoundsAssetCache(options);

    assert(cache.proxies.size() == 1);
    assert(cache.compounds.size() == 1);
    assert(cache.patterns.size() == 1);
    assert(cache.patterns[0].name == "prepared-test-radial");
    assert(cache.patterns[0].cells.size() == 6);

    const bfx::FractureResult result = bfx::fractureConvexProxies(cache.proxies, cache.patterns[0], {});
    assert(result.warnings.empty());
    assert(result.convexes.size() == 6);
    assert(result.compounds.size() == 6);
}

void testBoundsAssetBuilderCreatesSliceCache()
{
    bfx::BoundsAssetOptions options;
    options.patternName = "prepared-test-slice";
    options.proxyBounds = {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    options.patternKind = bfx::PreparedPatternKind::Slice;
    options.cellsX = 5;
    options.sliceAngleRadians = 0.25;
    options.grouping = bfx::GridPatternGrouping::PerCell;

    const bfx::AssetCache cache = bfx::makeBoundsAssetCache(options);

    assert(cache.proxies.size() == 1);
    assert(cache.compounds.size() == 1);
    assert(cache.patterns.size() == 1);
    assert(cache.patterns[0].name == "prepared-test-slice");
    assert(cache.patterns[0].cells.size() == 5);

    const bfx::FractureResult result = bfx::fractureConvexProxies(cache.proxies, cache.patterns[0], {});
    assert(result.warnings.empty());
    assert(result.convexes.size() == 5);
    assert(result.compounds.size() == 5);
}

void testAssetCacheSummary()
{
    bfx::BoundsAssetOptions options;
    options.patternName = "summary-grid";
    options.proxyBounds = {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
    options.cellsX = 2;
    options.cellsY = 2;
    options.cellsZ = 1;
    options.grouping = bfx::GridPatternGrouping::SingleGroup;

    const bfx::AssetCache cache = bfx::makeBoundsAssetCache(options);
    const bfx::AssetCacheSummary summary = bfx::summarizeAssetCache(cache);

    assert(summary.proxyCount == 1);
    assert(summary.compoundCount == 1);
    assert(summary.patternCount == 1);
    assert(nearlyEqual(summary.totalProxyVolume, 8.0));
    assert(summary.patterns.size() == 1);
    assert(summary.patterns[0].name == "summary-grid");
    assert(summary.patterns[0].cellCount == 4);
    assert(summary.patterns[0].groupCount == 1);
    assert(nearlyEqual(summary.patterns[0].totalCellVolume, 8.0));
    assert(nearlyEqual(summary.patterns[0].minCellVolume, 2.0));
    assert(nearlyEqual(summary.patterns[0].maxCellVolume, 2.0));
}

void testBoundsAssetBuilderCacheRoundTrip()
{
    bfx::BoundsAssetOptions options;
    options.patternName = "roundtrip-prepared-grid";
    options.proxyBounds = {{-2.0, -1.0, -1.0}, {2.0, 1.0, 1.0}};
    options.cellsX = 4;
    options.cellsY = 1;
    options.cellsZ = 1;
    options.grouping = bfx::GridPatternGrouping::SingleGroup;

    const bfx::AssetCache cache = bfx::makeBoundsAssetCache(options);

    const bfx::AssetCacheParseResult parsed = bfx::deserializeAssetCache(bfx::serializeAssetCache(cache));

    assert(parsed.ok);
    assert(parsed.cache.proxies.size() == 1);
    assert(parsed.cache.compounds.size() == 1);
    assert(parsed.cache.patterns.size() == 1);
    assert(parsed.cache.patterns[0].cells.size() == 4);
    assert(parsed.cache.patterns[0].cells[0].group == 1);
    assert(nearlyEqual(parsed.cache.proxies[0].bounds.min.x, -2.0));
    assert(nearlyEqual(parsed.cache.proxies[0].bounds.max.x, 2.0));
    assert(nearlyEqual(parsed.cache.patterns[0].cells[0].bounds.min.x, -2.0));
    assert(nearlyEqual(parsed.cache.patterns[0].cells[0].bounds.max.x, -1.0));
}

void testAssetCacheSerializationRoundTrip()
{
    bfx::AssetCache cache;
    cache.proxies.push_back(makeProxy(11, {{-1.0, -2.0, -3.0}, {1.0, 2.0, 3.0}}));
    cache.compounds.push_back({3, 0, {11}, cache.proxies[0].centroid});
    cache.patterns.push_back(makeTwoCellSplitPattern(true));
    cache.patterns[0].name = "split pattern with spaces";

    const std::string serialized = bfx::serializeAssetCache(cache);
    const bfx::AssetCacheParseResult parsed = bfx::deserializeAssetCache(serialized);

    assert(parsed.ok);
    assert(parsed.errors.empty());
    assert(parsed.cache.proxies.size() == 1);
    assert(parsed.cache.compounds.size() == 1);
    assert(parsed.cache.patterns.size() == 1);
    assert(parsed.cache.patterns[0].name == "split pattern with spaces");
    assert(parsed.cache.patterns[0].cells.size() == 2);
    assert(parsed.cache.compounds[0].convexIds[0] == 11);
    assert(nearlyEqual(parsed.cache.proxies[0].volume, cache.proxies[0].volume));
    assert(nearlyEqual(bfx::volume(parsed.cache.proxies[0].shape), cache.proxies[0].volume));
}

void testAssetCacheRejectsMalformedInput()
{
    const bfx::AssetCacheParseResult parsed = bfx::deserializeAssetCache("BFXCACHE 99\n");

    assert(!parsed.ok);
    assert(!parsed.errors.empty());
}

void testSourceMeshSnapshotParser()
{
    const std::string text =
        "BFXSRCMESH 1\n"
        "vertices 4\n"
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 1 1 0\n"
        "v 0 1 0\n"
        "faces 1\n"
        "f 4 0 1 2 3\n"
        "faceShadingGroups 1\n"
        "m 0\n"
        "shadingGroups 1\n"
        "sg testMaterialSG\n";

    const bfx::SourceMeshSnapshotParseResult parsed = bfx::deserializeSourceMeshSnapshot(text);

    assert(parsed.ok);
    assert(parsed.errors.empty());
    assert(parsed.snapshot.vertices.size() == 4);
    assert(parsed.snapshot.faces.size() == 1);
    assert(parsed.snapshot.faces[0].vertices.size() == 4);
    assert(parsed.snapshot.faces[0].vertices[2] == 2);
    assert(parsed.snapshot.faceShadingGroups.size() == 1);
    assert(parsed.snapshot.faceShadingGroups[0] == 0);
    assert(parsed.snapshot.shadingGroups.size() == 1);
    assert(parsed.snapshot.shadingGroups[0] == "testMaterialSG");
    assert(nearlyEqual(parsed.snapshot.vertices[2].x, 1.0));
    assert(nearlyEqual(parsed.snapshot.vertices[2].y, 1.0));
    assert(parsed.snapshot.vertexNormals.empty());

    const std::string textWithNormals =
        "BFXSRCMESH 2\n"
        "vertices 4\n"
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 1 1 0\n"
        "v 0 1 0\n"
        "vertexNormals 4\n"
        "vn 0 0 1\n"
        "vn 0 0 1\n"
        "vn 0 0 1\n"
        "vn 0 0 1\n"
        "faces 1\n"
        "f 4 0 1 2 3\n"
        "faceShadingGroups 1\n"
        "m 0\n"
        "shadingGroups 1\n"
        "sg testMaterialSG\n";

    const bfx::SourceMeshSnapshotParseResult parsedWithNormals =
        bfx::deserializeSourceMeshSnapshot(textWithNormals);

    assert(parsedWithNormals.ok);
    assert(parsedWithNormals.errors.empty());
    assert(parsedWithNormals.snapshot.vertices.size() == 4);
    assert(parsedWithNormals.snapshot.vertexNormals.size() == 4);
    assert(nearlyEqual(parsedWithNormals.snapshot.vertexNormals[0].z, 1.0));

    const std::string textWithUvs =
        "BFXSRCMESH 3\n"
        "vertices 4\n"
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 1 1 0\n"
        "v 0 1 0\n"
        "vertexNormals 4\n"
        "vn 0 0 1\n"
        "vn 0 0 1\n"
        "vn 0 0 1\n"
        "vn 0 0 1\n"
        "faces 1\n"
        "f 4 0 1 2 3\n"
        "faceVertexUVs 4\n"
        "uv 0 0\n"
        "uv 1 0\n"
        "uv 1 1\n"
        "uv 0 1\n"
        "faceShadingGroups 1\n"
        "m 0\n"
        "shadingGroups 1\n"
        "sg testMaterialSG\n";

    const bfx::SourceMeshSnapshotParseResult parsedWithUvs =
        bfx::deserializeSourceMeshSnapshot(textWithUvs);

    assert(parsedWithUvs.ok);
    assert(parsedWithUvs.errors.empty());
    assert(parsedWithUvs.snapshot.vertices.size() == 4);
    assert(parsedWithUvs.snapshot.vertexNormals.size() == 4);
    assert(parsedWithUvs.snapshot.faceVertexUvs.size() == 4);
    assert(nearlyEqual(parsedWithUvs.snapshot.faceVertexUvs[2].u, 1.0));
    assert(nearlyEqual(parsedWithUvs.snapshot.faceVertexUvs[2].v, 1.0));

    const std::string textWithoutAssignedShadingGroup =
        "BFXSRCMESH 1\n"
        "vertices 3\n"
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "faces 1\n"
        "f 3 0 1 2\n"
        "faceShadingGroups 1\n"
        "m -1\n"
        "shadingGroups 0\n";
    const bfx::SourceMeshSnapshotParseResult parsedWithoutAssignedShadingGroup =
        bfx::deserializeSourceMeshSnapshot(textWithoutAssignedShadingGroup);
    assert(parsedWithoutAssignedShadingGroup.ok);
    assert(parsedWithoutAssignedShadingGroup.errors.empty());
    assert(parsedWithoutAssignedShadingGroup.snapshot.faceShadingGroups[0] == -1);
}

void testSourceMeshSnapshotMapsFacesToBounds()
{
    bfx::SourceMeshSnapshot snapshot;
    snapshot.vertices = {
        {-1.0, -1.0, 0.0},
        {0.0, -1.0, 0.0},
        {1.0, -1.0, 0.0},
        {-1.0, 1.0, 0.0},
        {0.0, 1.0, 0.0},
        {1.0, 1.0, 0.0},
    };
    snapshot.vertexNormals = {
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
    };
    snapshot.faces = {
        {{0, 1, 4, 3}},
        {{1, 2, 5, 4}},
    };
    snapshot.faceShadingGroups = {2, 4};
    snapshot.shadingGroups = {"unused0", "unused1", "leftSG", "unused3", "rightSG"};

    const bfx::SourceFaceOwnership leftOwnership =
        bfx::mapSourceFacesToBounds(snapshot, {{{-1.0, -2.0, -1.0}, {0.0, 2.0, 1.0}}});
    assert(leftOwnership.faceIndices.size() == 1);
    assert(leftOwnership.faceIndices[0] == 0);
    assert(leftOwnership.materialIndices.size() == 1);
    assert(leftOwnership.materialIndices[0] == 2);
    assert(leftOwnership.uniqueMaterialCount == 1);

    const bfx::SourceFaceOwnership bothOwnership =
        bfx::mapSourceFacesToBounds(snapshot, {{{-1.0, -2.0, -1.0}, {1.0, 2.0, 1.0}}});
    assert(bothOwnership.faceIndices.size() == 2);
    assert(bothOwnership.materialIndices.size() == 2);
    assert(bothOwnership.uniqueMaterialCount == 2);
}

void testSourceMeshSnapshotExtractsPatch()
{
    bfx::SourceMeshSnapshot snapshot;
    snapshot.vertices = {
        {-1.0, -1.0, 0.0},
        {0.0, -1.0, 0.0},
        {1.0, -1.0, 0.0},
        {-1.0, 1.0, 0.0},
        {0.0, 1.0, 0.0},
        {1.0, 1.0, 0.0},
    };
    snapshot.vertexNormals = {
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
    };
    snapshot.faces = {
        {{0, 1, 4, 3}},
        {{1, 2, 5, 4}},
    };
    snapshot.faceShadingGroups = {2, 4};
    snapshot.shadingGroups = {"unused0", "unused1", "leftSG", "unused3", "rightSG"};

    bfx::SourceFaceOwnership ownership;
    ownership.faceIndices = {0, 1};
    ownership.materialIndices = {2, 4};
    ownership.uniqueMaterialCount = 2;

    const bfx::SourceMeshPatch patch = bfx::extractSourceMeshPatch(snapshot, ownership);

    assert(patch.vertices.size() == 6);
    assert(patch.vertexNormals.size() == 6);
    assert(patch.faces.size() == 2);
    assert(patch.sourceFaceIndices.size() == 2);
    assert(patch.sourceFaceIndices[0] == 0);
    assert(patch.sourceFaceIndices[1] == 1);
    assert(patch.faceShadingGroups.size() == 2);
    assert(patch.faceShadingGroups[0] == 2);
    assert(patch.faceShadingGroups[1] == 4);
    assert(patch.uniqueMaterialCount == 2);
    assert(nearlyEqual(patch.surfaceArea, 4.0));
    assert(nearlyEqual(bfx::sourceMeshPatchArea(patch), 4.0));
    assert(patch.faces[0].vertices == std::vector<std::size_t>({0, 1, 2, 3}));
    assert(patch.faces[1].vertices == std::vector<std::size_t>({1, 4, 5, 2}));
    assert(nearlyEqual(patch.vertices[2].x, 0.0));
    assert(nearlyEqual(patch.vertices[2].y, 1.0));
    assert(nearlyEqual(patch.vertexNormals[2].z, 1.0));
}

void testSourceMeshSnapshotExtractsClippedPatch()
{
    bfx::SourceMeshSnapshot snapshot;
    snapshot.vertices = {
        {-1.0, -1.0, 0.0},
        {1.0, -1.0, 0.0},
        {1.0, 1.0, 0.0},
        {-1.0, 1.0, 0.0},
    };
    snapshot.vertexNormals = {
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
        {0.0, 0.0, 1.0},
    };
    snapshot.faces = {
        {{0, 1, 2, 3}},
    };
    snapshot.faceVertexUvs = {
        {0.0, 0.0},
        {1.0, 0.0},
        {1.0, 1.0},
        {0.0, 1.0},
    };
    snapshot.faceShadingGroups = {3};
    snapshot.shadingGroups = {"unused0", "unused1", "unused2", "surfaceSG"};

    const bfx::SourceMeshPatch patch = bfx::extractSourceMeshPatchClippedToBounds(
        snapshot,
        {{{-1.0, -1.0, -0.5}, {0.0, 1.0, 0.5}}});

    assert(patch.faces.size() == 1);
    assert(patch.vertices.size() == 4);
    assert(patch.vertexNormals.size() == 4);
    assert(patch.vertexUvs.size() == 4);
    assert(patch.faceShadingGroups.size() == 1);
    assert(patch.faceShadingGroups[0] == 3);
    assert(patch.sourceFaceIndices.size() == 1);
    assert(patch.sourceFaceIndices[0] == 0);
    assert(patch.uniqueMaterialCount == 1);
    assert(nearlyEqual(patch.surfaceArea, 2.0));
    assert(nearlyEqual(bfx::sourceMeshPatchArea(patch), 2.0));

    double minX = 10.0;
    double maxX = -10.0;
    for (const bfx::Vec3& vertex : patch.vertices) {
        minX = std::min(minX, vertex.x);
        maxX = std::max(maxX, vertex.x);
        assert(vertex.x <= 1.0e-8);
        assert(vertex.x >= -1.0 - 1.0e-8);
    }
    assert(nearlyEqual(minX, -1.0));
    assert(nearlyEqual(maxX, 0.0));
    for (const bfx::Vec3& normal : patch.vertexNormals) {
        assert(nearlyEqual(normal.z, 1.0));
    }
    bool sawCutUv = false;
    for (const bfx::SourceMeshUv& uv : patch.vertexUvs) {
        assert(uv.u >= -1.0e-8);
        assert(uv.u <= 0.5 + 1.0e-8);
        if (nearlyEqual(uv.u, 0.5)) {
            sawCutUv = true;
        }
    }
    assert(sawCutUv);
}

void testSourceMeshSnapshotClipsPatchToActualConvex()
{
    bfx::SourceMeshSnapshot snapshot;
    snapshot.vertices = {
        {-1.0, -1.0, 0.0},
        {1.0, -1.0, 0.0},
        {1.0, 1.0, 0.0},
        {-1.0, 1.0, 0.0},
    };
    snapshot.vertexNormals.assign(4, {0.0, 0.0, 1.0});
    snapshot.faces = {{{0, 1, 2, 3}}};
    snapshot.faceVertexUvs = {{0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}};
    snapshot.faceShadingGroups = {0};
    snapshot.shadingGroups = {"surfaceSG"};

    bfx::ConvexPolyhedron diamond = bfx::makeBox({{-0.5, -0.5, -0.5}, {0.5, 0.5, 0.5}});
    const double cosine = std::sqrt(0.5);
    for (bfx::Vec3& vertex : diamond.vertices) {
        const double x = vertex.x;
        const double y = vertex.y;
        vertex.x = cosine * (x - y);
        vertex.y = cosine * (x + y);
    }
    bfx::orientFacesOutward(diamond);

    const bfx::SourceMeshPatch exactPatch =
        bfx::extractSourceMeshPatchClippedToConvexes(snapshot, {diamond});
    const bfx::SourceMeshPatch boundsPatch =
        bfx::extractSourceMeshPatchClippedToBounds(snapshot, {bfx::bounds(diamond)});

    assert(exactPatch.faces.size() == 1);
    assert(exactPatch.vertices.size() == 4);
    assert(exactPatch.vertexNormals.size() == 4);
    assert(exactPatch.vertexUvs.size() == 4);
    assert(nearlyEqual(exactPatch.surfaceArea, 1.0));
    assert(nearlyEqual(boundsPatch.surfaceArea, 2.0));
    for (const bfx::Vec3& vertex : exactPatch.vertices) {
        assert(std::abs(vertex.x) + std::abs(vertex.y) <= std::sqrt(0.5) + 1.0e-8);
    }
}

void testSourceMeshSnapshotBuildsCapLoopFromCutSurface()
{
    const bfx::ConvexPolyhedron sourceBox = bfx::makeBox({{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    bfx::SourceMeshSnapshot snapshot;
    snapshot.vertices = sourceBox.vertices;
    for (const bfx::Face& face : sourceBox.faces) {
        snapshot.faces.push_back({face.vertices});
        snapshot.faceShadingGroups.push_back(0);
    }
    snapshot.shadingGroups = {"sourceSG"};

    const bfx::ConvexPolyhedron leftHalf = bfx::makeBox({{-1.0, -1.0, -1.0}, {0.0, 1.0, 1.0}});
    const bfx::SourceMeshShardSurface surface =
        bfx::extractSourceMeshShardSurface(snapshot, {leftHalf});

    assert(surface.caps.openChainCount == 0);
    assert(surface.caps.faces.size() == 4);
    assert(nearlyEqual(surface.exterior.surfaceArea, 12.0));
    assert(nearlyEqual(surface.caps.surfaceArea, 4.0));
    for (const bfx::SourceMeshCapFace& cap : surface.caps.faces) {
        assert(cap.vertices.size() == 3);
        assert(nearlyEqual(cap.normal.x, 1.0));
        assert(nearlyEqual(cap.normal.y, 0.0));
        assert(nearlyEqual(cap.normal.z, 0.0));
        for (const bfx::Vec3& vertex : cap.vertices) {
            assert(nearlyEqual(vertex.x, 0.0));
        }
    }
}

void testSourceMeshSnapshotOmitsCapsBetweenSiblingConvexes()
{
    const bfx::ConvexPolyhedron sourceBox = bfx::makeBox({{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    bfx::SourceMeshSnapshot snapshot;
    snapshot.vertices = sourceBox.vertices;
    for (const bfx::Face& face : sourceBox.faces) {
        snapshot.faces.push_back({face.vertices});
        snapshot.faceShadingGroups.push_back(0);
    }
    snapshot.shadingGroups = {"sourceSG"};

    const bfx::ConvexPolyhedron leftHalf = bfx::makeBox({{-1.0, -1.0, -1.0}, {0.0, 1.0, 1.0}});
    const bfx::ConvexPolyhedron rightHalf = bfx::makeBox({{0.0, -1.0, -1.0}, {1.0, 1.0, 1.0}});
    const bfx::SourceMeshShardSurface surface =
        bfx::extractSourceMeshShardSurface(snapshot, {leftHalf, rightHalf});

    assert(surface.caps.openChainCount == 0);
    assert(surface.caps.faces.empty());
    assert(surface.caps.omittedSiblingFaceCount == 0);
    assert(nearlyEqual(surface.caps.surfaceArea, 0.0));
    assert(nearlyEqual(surface.exterior.surfaceArea, 24.0));
}

void appendBoxToSnapshot(
    bfx::SourceMeshSnapshot& snapshot,
    const bfx::Bounds& bounds,
    bool reverseFaces = false)
{
    bfx::ConvexPolyhedron box = bfx::makeBox(bounds);
    const std::size_t vertexOffset = snapshot.vertices.size();
    snapshot.vertices.insert(snapshot.vertices.end(), box.vertices.begin(), box.vertices.end());
    for (bfx::Face face : box.faces) {
        if (reverseFaces) {
            std::reverse(face.vertices.begin(), face.vertices.end());
        }
        for (std::size_t& vertex : face.vertices) {
            vertex += vertexOffset;
        }
        snapshot.faces.push_back({face.vertices});
        snapshot.faceShadingGroups.push_back(0);
    }
    if (snapshot.shadingGroups.empty()) {
        snapshot.shadingGroups = {"sourceSG"};
    }
}

void testSourceMeshSnapshotAcceptsDisjointCapLoops()
{
    bfx::SourceMeshSnapshot snapshot;
    appendBoxToSnapshot(snapshot, {{-1.0, -3.0, -1.0}, {1.0, -1.0, 1.0}});
    appendBoxToSnapshot(snapshot, {{-1.0, 1.0, -1.0}, {1.0, 3.0, 1.0}});
    const bfx::ConvexPolyhedron leftHalf = bfx::makeBox({{-1.0, -4.0, -1.0}, {0.0, 4.0, 1.0}});
    const bfx::SourceMeshShardSurface surface =
        bfx::extractSourceMeshShardSurface(snapshot, {leftHalf});

    assert(surface.caps.faces.size() == 8);
    assert(surface.caps.openChainCount == 0);
    assert(surface.caps.holedLoopSetCount == 0);
    assert(surface.caps.nonManifoldVertexCount == 0);
    assert(nearlyEqual(surface.caps.surfaceArea, 8.0));
}

void testSourceMeshSnapshotDiagnosesHoledCapLoops()
{
    bfx::SourceMeshSnapshot snapshot;
    appendBoxToSnapshot(snapshot, {{-2.0, -2.0, -2.0}, {2.0, 2.0, 2.0}});
    appendBoxToSnapshot(snapshot, {{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}}, true);
    const bfx::ConvexPolyhedron leftHalf = bfx::makeBox({{-2.0, -2.0, -2.0}, {0.0, 2.0, 2.0}});
    const bfx::SourceMeshShardSurface surface =
        bfx::extractSourceMeshShardSurface(snapshot, {leftHalf});

    assert(surface.caps.faces.size() == 8);
    assert(surface.caps.openChainCount == 0);
    assert(surface.caps.holedLoopSetCount == 0);
    assert(surface.caps.nonManifoldVertexCount == 0);
}

void testSourceMeshSnapshotDiagnosesIntersectingCapLoops()
{
    bfx::SourceMeshSnapshot snapshot;
    appendBoxToSnapshot(snapshot, {{-1.0, -2.0, -1.0}, {1.0, 2.0, 1.0}});
    appendBoxToSnapshot(snapshot, {{-1.0, -1.0, -2.0}, {1.0, 1.0, 2.0}});
    const bfx::ConvexPolyhedron leftHalf = bfx::makeBox({{-1.0, -3.0, -3.0}, {0.0, 3.0, 3.0}});
    const bfx::SourceMeshShardSurface surface =
        bfx::extractSourceMeshShardSurface(snapshot, {leftHalf});

    assert(surface.caps.faces.size() == 8);
    assert(surface.caps.ambiguousLoopSetCount == 0);
    assert(surface.caps.holedLoopSetCount == 0);
}

void testSourceMeshSnapshotRejectsMalformedInput()
{
    const bfx::SourceMeshSnapshotParseResult badVersion =
        bfx::deserializeSourceMeshSnapshot("BFXSRCMESH 99\n");
    assert(!badVersion.ok);
    assert(!badVersion.errors.empty());

    const bfx::SourceMeshSnapshotParseResult badFaceIndex =
        bfx::deserializeSourceMeshSnapshot(
            "BFXSRCMESH 1\n"
            "vertices 1\n"
            "v 0 0 0\n"
            "faces 1\n"
            "f 3 0 1 0\n"
            "faceShadingGroups 1\n"
            "m 0\n"
            "shadingGroups 1\n"
            "sg sg\n");
    assert(!badFaceIndex.ok);
    assert(!badFaceIndex.errors.empty());
}

void testVisualSolidBuildsManifoldBox()
{
    const bfx::VisualSolidResult result = bfx::makeVisualSolid(
        bfx::makeBox({{-1.0, -2.0, -3.0}, {1.0, 2.0, 3.0}}));

    assert(result);
    assert(result.solid.valid());
    assert(!result.solid.empty());
    assert(result.solid.triangleCount() == 12);
    assert(nearlyEqual(result.solid.volume(), 48.0));
    assert(nearlyEqual(result.solid.surfaceArea(), 88.0));
    assert(result.solid.mesh().triangles.size() == 12);
}

void testVisualSolidRejectsOpenMesh()
{
    bfx::SolidTriangleMesh open;
    open.vertices = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
    open.triangles = {{{0, 1, 2}}};

    const bfx::VisualSolidResult result = bfx::makeVisualSolid(open);
    assert(!result);
    assert(result.status == bfx::SolidStatus::NotManifold);
}

void testVisualSolidBooleanConservesVolume()
{
    const bfx::VisualSolidResult source = bfx::makeVisualSolid(
        bfx::makeBox({{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}}));
    const bfx::VisualSolidResult cutter = bfx::makeVisualSolid(
        bfx::makeBox({{0.0, -2.0, -2.0}, {2.0, 2.0, 2.0}}));
    assert(source && cutter);

    const bfx::VisualSolidResult shard = bfx::intersectVisualSolids(source.solid, cutter.solid);
    const bfx::VisualSolidResult remainder = bfx::subtractVisualSolids(source.solid, cutter.solid);
    assert(shard && remainder);
    assert(nearlyEqual(shard.solid.volume(), 4.0));
    assert(nearlyEqual(remainder.solid.volume(), 4.0));
    assert(nearlyEqual(shard.solid.volume() + remainder.solid.volume(), source.solid.volume()));

    const bfx::SolidTriangleMesh output = shard.solid.mesh();
    assert(std::find(
        output.triangleOriginalIds.begin(),
        output.triangleOriginalIds.end(),
        source.solid.originalId()) != output.triangleOriginalIds.end());
    assert(std::find(
        output.triangleOriginalIds.begin(),
        output.triangleOriginalIds.end(),
        cutter.solid.originalId()) != output.triangleOriginalIds.end());
}

void testVisualSolidSupportsRepeatedFracture()
{
    bfx::VisualSolidResult remainder = bfx::makeVisualSolid(
        bfx::makeBox({{-2.0, -1.0, -1.0}, {2.0, 1.0, 1.0}}));
    assert(remainder);
    const double originalVolume = remainder.solid.volume();
    double removedVolume = 0.0;

    const std::array<bfx::Bounds, 3> impacts = {
        bfx::Bounds{{-2.0, -2.0, -2.0}, {-1.0, 2.0, 2.0}},
        bfx::Bounds{{-1.0, -2.0, -2.0}, {0.0, 2.0, 2.0}},
        bfx::Bounds{{0.0, -2.0, -2.0}, {1.0, 2.0, 2.0}},
    };
    for (const bfx::Bounds& impact : impacts) {
        const bfx::VisualSolidResult cutter = bfx::makeVisualSolid(bfx::makeBox(impact));
        assert(cutter);
        const bfx::VisualSolidResult shard = bfx::intersectVisualSolids(remainder.solid, cutter.solid);
        const bfx::VisualSolidResult next = bfx::subtractVisualSolids(remainder.solid, cutter.solid);
        assert(shard && next);
        removedVolume += shard.solid.volume();
        remainder = next;
    }

    assert(nearlyEqual(removedVolume + remainder.solid.volume(), originalVolume));
    assert(nearlyEqual(remainder.solid.volume(), 4.0));
    assert(remainder.solid.valid());
}

void testPersistentSolidFractureSupportsRepeatedImpacts()
{
    bfx::VisualSolidResult source = bfx::makeVisualSolid(
        bfx::makeBox({{-2.0, -1.0, -1.0}, {2.0, 1.0, 1.0}}));
    assert(source);
    const bfx::Pattern pattern = bfx::makeGridPattern({
        "persistent-split",
        {{-2.0, -1.0, -1.0}, {2.0, 1.0, 1.0}},
        2,
        1,
        1,
        bfx::GridPatternGrouping::PerCell,
    });

    bfx::FractureRequest firstRequest;
    firstRequest.impactPosition = {-1.0, 0.0, 0.0};
    firstRequest.patternOffset = {-1.0, 0.0, 0.0};
    firstRequest.impactRadius = 0.5;
    firstRequest.localizePatternToImpactRadius = true;
    const bfx::SolidFractureResult first = bfx::fractureVisualSolid(
        source.solid, pattern, firstRequest);
    assert(first);
    assert(first.shards.size() == 2);
    assert(first.remainder.valid());
    assert(nearlyEqual(
        first.stats.shardVolume + first.stats.remainderVolume,
        first.stats.inputVolume,
        1.0e-7));

    bfx::FractureRequest secondRequest = firstRequest;
    secondRequest.impactPosition = {1.0, 0.0, 0.0};
    secondRequest.patternOffset = {1.0, 0.0, 0.0};
    const bfx::SolidFractureResult second = bfx::fractureVisualSolid(
        first.remainder, pattern, secondRequest);
    assert(second);
    assert(second.shards.size() == 2);
    assert(second.remainder.valid());
    assert(nearlyEqual(
        second.stats.shardVolume + second.stats.remainderVolume,
        second.stats.inputVolume,
        1.0e-7));
    assert(second.remainder.volume() < first.remainder.volume());
}

void testPersistentSolidSerializationRoundTrip()
{
    const bfx::VisualSolidResult source = bfx::makeVisualSolid(
        bfx::makeBox({{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}}));
    assert(source);
    const bfx::SolidTriangleMesh original = source.solid.mesh();
    const bfx::SolidTriangleMeshParseResult parsed = bfx::deserializeSolidTriangleMesh(
        bfx::serializeSolidTriangleMesh(original));
    assert(parsed.ok);
    assert(parsed.errors.empty());
    assert(parsed.mesh.vertices.size() == original.vertices.size());
    assert(parsed.mesh.triangles == original.triangles);
    assert(parsed.mesh.triangleOriginalIds == original.triangleOriginalIds);
    const bfx::VisualSolidResult restored = bfx::makeVisualSolid(parsed.mesh);
    assert(restored);
    assert(nearlyEqual(restored.solid.volume(), source.solid.volume()));
}

void testVisualSolidDecomposesDisconnectedIslands()
{
    const bfx::VisualSolidResult left = bfx::makeVisualSolid(
        bfx::makeBox({{-3.0, -1.0, -1.0}, {-1.0, 1.0, 1.0}}));
    const bfx::VisualSolidResult right = bfx::makeVisualSolid(
        bfx::makeBox({{1.0, -1.0, -1.0}, {3.0, 1.0, 1.0}}));
    assert(left);
    assert(right);
    const bfx::VisualSolidResult aggregate = bfx::unionVisualSolids({left.solid, right.solid});
    assert(aggregate);

    const std::vector<bfx::VisualSolid> islands = bfx::decomposeVisualSolid(aggregate.solid);
    assert(islands.size() == 2);
    double decomposedVolume = 0.0;
    for (const bfx::VisualSolid& island : islands) {
        assert(island.valid());
        assert(bfx::decomposeVisualSolid(island).size() == 1);
        decomposedVolume += island.volume();
    }
    assert(nearlyEqual(decomposedVolume, aggregate.solid.volume()));
}

void testPersistentSolidUsesRoundedImpactEnvelope()
{
    const bfx::VisualSolidResult source = bfx::makeVisualSolid(
        bfx::makeBox({{-2.0, -2.0, -2.0}, {2.0, 2.0, 2.0}}));
    assert(source);
    const bfx::Pattern pattern = bfx::makeRadialPattern({
        "rounded-impact",
        {{-2.0, -2.0, -2.0}, {2.0, 2.0, 2.0}},
        {0.0, 0.0, 0.0},
        12,
        0.0,
        bfx::GridPatternGrouping::PerCell,
    });
    bfx::FractureRequest request;
    request.impactPosition = {2.0, 0.0, 0.0};
    request.patternNormal = {1.0, 0.0, 0.0};
    request.impactRadius = 1.0;
    request.localizePatternToImpactRadius = true;
    request.damageDepthRatio = 1.0;
    request.damageSurfaceSpread = 1.0;
    request.damageIrregularity = 0.0;

    const bfx::SolidFractureResult result = bfx::fractureVisualSolid(
        source.solid, pattern, request);
    assert(result);
    assert(result.remainder.valid());
    assert(result.stats.shardVolume > 1.0);
    assert(result.stats.shardVolume < 3.5); // A 2x2x1 rectangular plug is volume 4.
    assert(nearlyEqual(
        result.stats.shardVolume + result.stats.remainderVolume,
        result.stats.inputVolume,
        1.0e-6));

    const bfx::SolidTriangleMesh mesh = result.remainder.mesh();
    std::set<int> roundedY;
    std::set<int> roundedZ;
    for (std::size_t triangle = 0; triangle < mesh.triangles.size(); ++triangle) {
        if (triangle >= mesh.triangleOriginalIds.size()
            || mesh.triangleOriginalIds[triangle] == source.solid.originalId()) {
            continue;
        }
        for (std::uint32_t vertex : mesh.triangles[triangle]) {
            roundedY.insert(static_cast<int>(std::round(mesh.vertices[vertex].y * 1000.0)));
            roundedZ.insert(static_cast<int>(std::round(mesh.vertices[vertex].z * 1000.0)));
        }
    }
    assert(roundedY.size() > 8);
    assert(roundedZ.size() > 8);

    const bfx::SolidTriangleMesh collision = result.remainder.collisionMesh(64);
    assert(!collision.vertices.empty());
    assert(!collision.triangles.empty());
    assert(collision.triangles.size() < mesh.triangles.size());
    const bfx::VisualSolidResult collisionSolid = bfx::makeVisualSolid(collision, false);
    assert(static_cast<bool>(collisionSolid));
    assert(collisionSolid.solid.valid());
}

} // namespace

int main()
{
    testBoxVolume();
    testTriangleBoundsIntersectionUsesSeparatingAxes();
    testClipBoxInHalf();
    testFractureTypesAreCoreOnly();
    testConvexPatternClipsBoxIntoTwoPieces();
    testPatternOffsetMovesRuntimeSplit();
    testPatternOffsetPreservesExteriorRemainder();
    testPatternNormalRotatesRuntimeSplit();
    testRotatedPatternDomainPreservesExteriorVolume();
    testPatternCellGroupsFormOneCompound();
    testDisconnectedPiecesInSamePatternGroupRemainOneShard();
    testCoplanarFaceBoundsDoNotCreateFalseContact();
    testPartialFractureSkipsUnaffectedProxy();
    testPartialFractureWithPreparedProxyGrid();
    testLocalizedPatternPreservesRemainderVolume();
    testFractureStatsAndMaxPieces();
    testFractureBroadPhaseSkipsSeparatedCells();
    testGridPatternGeneration();
    testGridPatternFracturesIntoConnectedGroup();
    testDeterministicVoronoiSites();
    testVoronoiPatternTwoSitesSplitsBox();
    testRadialPatternGeneration();
    testRadialPatternFracturesBox();
    testSlicePatternGeneration();
    testSlicePatternFracturesBox();
    testBoundsAssetBuilderCreatesFracturableCache();
    testConvexAssetBuilderUsesProvidedHulls();
    testBoundsAssetBuilderCreatesProxyGridCache();
    testBoundsAssetBuilderCreatesMaskedProxyGridCache();
    testBoundsAssetBuilderCreatesVoronoiCache();
    testBoundsAssetBuilderCreatesRadialCache();
    testBoundsAssetBuilderCreatesSliceCache();
    testAssetCacheSummary();
    testBoundsAssetBuilderCacheRoundTrip();
    testAssetCacheSerializationRoundTrip();
    testAssetCacheRejectsMalformedInput();
    testSourceMeshSnapshotParser();
    testSourceMeshSnapshotMapsFacesToBounds();
    testSourceMeshSnapshotExtractsPatch();
    testSourceMeshSnapshotExtractsClippedPatch();
    testSourceMeshSnapshotClipsPatchToActualConvex();
    testSourceMeshSnapshotBuildsCapLoopFromCutSurface();
    testSourceMeshSnapshotOmitsCapsBetweenSiblingConvexes();
    testSourceMeshSnapshotAcceptsDisjointCapLoops();
    testSourceMeshSnapshotDiagnosesHoledCapLoops();
    testSourceMeshSnapshotDiagnosesIntersectingCapLoops();
    testSourceMeshSnapshotRejectsMalformedInput();
    testVisualSolidBuildsManifoldBox();
    testVisualSolidRejectsOpenMesh();
    testVisualSolidBooleanConservesVolume();
    testVisualSolidSupportsRepeatedFracture();
    testVisualSolidDecomposesDisconnectedIslands();
    testPersistentSolidFractureSupportsRepeatedImpacts();
    testPersistentSolidUsesRoundedImpactEnvelope();
    testPersistentSolidSerializationRoundTrip();

    std::cout << "bfx_core_tests passed\n";
    return 0;
}
