#include "bfx/maya/BfxAssetInfoCmd.h"

#include "bfx/AssetCache.h"
#include "bfx/SourceMeshSnapshot.h"
#include "bfx/maya/AssetSelection.h"
#include "bfx/maya/BfxAssetNode.h"

#include <sstream>

#include <maya/MArgDatabase.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MGlobal.h>
#include <maya/MObject.h>
#include <maya/MPlug.h>
#include <maya/MSelectionList.h>
#include <maya/MString.h>
#include <maya/MStringArray.h>

namespace bfx::maya {
namespace {

constexpr const char* kPatternFlag = "-p";
constexpr const char* kPatternLongFlag = "-patternIndex";

int readIntFlag(const MArgDatabase& args, const char* flag, int fallback)
{
    if (!args.isFlagSet(flag)) {
        return fallback;
    }

    int value = fallback;
    args.getFlagArgument(flag, 0, value);
    return value;
}

void appendLine(MStringArray& lines, const std::string& text)
{
    lines.append(text.c_str());
}

template <typename Value>
void appendKeyValue(MStringArray& lines, const char* key, const Value& value)
{
    std::ostringstream out;
    out << key << '=' << value;
    appendLine(lines, out.str());
}

void appendIntPlugIfPresent(MStringArray& lines, MObject node, const char* key, const char* plugName)
{
    MStatus status;
    MFnDependencyNode depNode(node, &status);
    if (!status) {
        return;
    }
    MPlug plug = depNode.findPlug(plugName, true, &status);
    if (!status) {
        return;
    }
    appendKeyValue(lines, key, plug.asInt());
}

void appendDoublePlugIfPresent(MStringArray& lines, MObject node, const char* key, const char* plugName)
{
    MStatus status;
    MFnDependencyNode depNode(node, &status);
    if (!status) {
        return;
    }
    MPlug plug = depNode.findPlug(plugName, true, &status);
    if (!status) {
        return;
    }
    appendKeyValue(lines, key, plug.asDouble());
}

bool readStringPlugIfPresent(MObject node, const char* plugName, std::string& value)
{
    MStatus status;
    MFnDependencyNode depNode(node, &status);
    if (!status) {
        return false;
    }
    MPlug plug = depNode.findPlug(plugName, true, &status);
    if (!status) {
        return false;
    }
    value = plug.asString().asChar();
    return true;
}

} // namespace

void* BfxAssetInfoCmd::creator()
{
    return new BfxAssetInfoCmd();
}

MSyntax BfxAssetInfoCmd::newSyntax()
{
    MSyntax syntax;
    syntax.addFlag(kPatternFlag, kPatternLongFlag, MSyntax::kLong);
    return syntax;
}

MStatus BfxAssetInfoCmd::doIt(const MArgList& args)
{
    MStatus status;
    MArgDatabase argData(syntax(), args, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MSelectionList selection;
    MGlobal::getActiveSelectionList(selection);
    if (selection.length() != 1) {
        MGlobal::displayError("bfxAssetInfo requires exactly one selected bfxAsset or connected prepared source mesh.");
        return MS::kFailure;
    }

    MObject assetObj;
    status = resolveSelectedAsset(selection, assetObj);
    if (!status) {
        MGlobal::displayError("bfxAssetInfo selection must be a bfxAsset node or a mesh/transform connected to one.");
        return MS::kFailure;
    }

    MFnDependencyNode assetNode(assetObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MString cacheText;
    status = MPlug(assetObj, BfxAssetNode::aCoreData).getValue(cacheText);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    const bfx::AssetCacheParseResult parsed = bfx::deserializeAssetCache(cacheText.asChar());
    if (!parsed.ok) {
        MString error = "bfxAssetInfo failed to parse bfxAsset.coreData";
        if (!parsed.errors.empty()) {
            error += ": ";
            error += parsed.errors.front().c_str();
        }
        MGlobal::displayError(error);
        return MS::kFailure;
    }

    const bfx::AssetCacheSummary summary = bfx::summarizeAssetCache(parsed.cache);
    const int patternIndex = readIntFlag(argData, kPatternFlag, -1);
    if (patternIndex >= 0 && static_cast<std::size_t>(patternIndex) >= summary.patterns.size()) {
        MGlobal::displayError("bfxAssetInfo patternIndex is out of range.");
        return MS::kFailure;
    }

    MStringArray lines;
    appendKeyValue(lines, "asset", assetNode.name().asChar());
    appendKeyValue(lines, "proxies", summary.proxyCount);
    appendKeyValue(lines, "compounds", summary.compoundCount);
    appendKeyValue(lines, "patterns", summary.patternCount);
    appendKeyValue(lines, "proxyVolume", summary.totalProxyVolume);
    appendKeyValue(lines, "coordinateSpace", assetUsesObjectSpace(assetObj) ? "object" : "world");
    appendIntPlugIfPresent(lines, assetObj, "sourceMeshStatsCaptured", "bfxSourceMeshStatsCaptured");
    appendIntPlugIfPresent(lines, assetObj, "sourceVertices", "bfxSourceVertexCount");
    appendIntPlugIfPresent(lines, assetObj, "sourceEdges", "bfxSourceEdgeCount");
    appendIntPlugIfPresent(lines, assetObj, "sourceFaces", "bfxSourceFaceCount");
    appendIntPlugIfPresent(lines, assetObj, "sourceTriangles", "bfxSourceTriangleCount");
    appendIntPlugIfPresent(lines, assetObj, "sourceShadingGroups", "bfxSourceShadingGroupCount");
    appendDoublePlugIfPresent(lines, assetObj, "sourceBoundsMinX", "bfxSourceBoundsMinX");
    appendDoublePlugIfPresent(lines, assetObj, "sourceBoundsMinY", "bfxSourceBoundsMinY");
    appendDoublePlugIfPresent(lines, assetObj, "sourceBoundsMinZ", "bfxSourceBoundsMinZ");
    appendDoublePlugIfPresent(lines, assetObj, "sourceBoundsMaxX", "bfxSourceBoundsMaxX");
    appendDoublePlugIfPresent(lines, assetObj, "sourceBoundsMaxY", "bfxSourceBoundsMaxY");
    appendDoublePlugIfPresent(lines, assetObj, "sourceBoundsMaxZ", "bfxSourceBoundsMaxZ");
    appendDoublePlugIfPresent(lines, assetObj, "sourceExtentX", "bfxSourceExtentX");
    appendDoublePlugIfPresent(lines, assetObj, "sourceExtentY", "bfxSourceExtentY");
    appendDoublePlugIfPresent(lines, assetObj, "sourceExtentZ", "bfxSourceExtentZ");
    appendDoublePlugIfPresent(lines, assetObj, "sourceBoundsDiagonal", "bfxSourceBoundsDiagonal");
    appendIntPlugIfPresent(lines, assetObj, "sourceMeshSnapshotBytes", "bfxSourceMeshSnapshotBytes");
    std::string sourceMeshSnapshot;
    if (readStringPlugIfPresent(assetObj, "bfxSourceMeshSnapshot", sourceMeshSnapshot) && !sourceMeshSnapshot.empty()) {
        const bfx::SourceMeshSnapshotParseResult parsedSnapshot =
            bfx::deserializeSourceMeshSnapshot(sourceMeshSnapshot);
        appendKeyValue(lines, "sourceMeshSnapshotParsed", parsedSnapshot.ok ? 1 : 0);
        if (parsedSnapshot.ok) {
            appendKeyValue(lines, "sourceSnapshotVertices", parsedSnapshot.snapshot.vertices.size());
            appendKeyValue(lines, "sourceSnapshotVertexNormals", parsedSnapshot.snapshot.vertexNormals.size());
            appendKeyValue(lines, "sourceSnapshotFaceVertexUvs", parsedSnapshot.snapshot.faceVertexUvs.size());
            appendKeyValue(lines, "sourceSnapshotFaces", parsedSnapshot.snapshot.faces.size());
            appendKeyValue(lines, "sourceSnapshotShadingGroups", parsedSnapshot.snapshot.shadingGroups.size());
        } else if (!parsedSnapshot.errors.empty()) {
            appendKeyValue(lines, "sourceMeshSnapshotError", parsedSnapshot.errors.front());
        }
    }

    const std::size_t firstPattern = patternIndex < 0 ? 0 : static_cast<std::size_t>(patternIndex);
    const std::size_t endPattern = patternIndex < 0 ? summary.patterns.size() : firstPattern + 1;
    for (std::size_t i = firstPattern; i < endPattern; ++i) {
        const bfx::AssetPatternSummary& pattern = summary.patterns[i];

        std::ostringstream prefix;
        prefix << "pattern[" << i << "].";

        appendKeyValue(lines, (prefix.str() + "name").c_str(), pattern.name);
        appendKeyValue(lines, (prefix.str() + "cells").c_str(), pattern.cellCount);
        appendKeyValue(lines, (prefix.str() + "groups").c_str(), pattern.groupCount);
        appendKeyValue(lines, (prefix.str() + "cellVolume").c_str(), pattern.totalCellVolume);
        appendKeyValue(lines, (prefix.str() + "minCellVolume").c_str(), pattern.minCellVolume);
        appendKeyValue(lines, (prefix.str() + "maxCellVolume").c_str(), pattern.maxCellVolume);
    }

    setResult(lines);

    MString info = "bfxAssetInfo inspected ";
    info += assetNode.name();
    info += " with ";
    info += static_cast<int>(summary.proxyCount);
    info += " proxy/proxies and ";
    info += static_cast<int>(summary.patternCount);
    info += " pattern(s).";
    MGlobal::displayInfo(info);

    return MS::kSuccess;
}

} // namespace bfx::maya
