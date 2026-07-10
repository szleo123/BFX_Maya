#include "bfx/maya/BfxPreviewProxiesCmd.h"

#include "bfx/AssetCache.h"
#include "bfx/maya/AssetSelection.h"
#include "bfx/maya/BfxAssetNode.h"

#include <algorithm>

#include <maya/MArgDatabase.h>
#include <maya/MDagModifier.h>
#include <maya/MFnDagNode.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnMesh.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnNumericData.h>
#include <maya/MFnTransform.h>
#include <maya/MGlobal.h>
#include <maya/MIntArray.h>
#include <maya/MObject.h>
#include <maya/MPlug.h>
#include <maya/MPointArray.h>
#include <maya/MSelectionList.h>
#include <maya/MString.h>
#include <maya/MStringArray.h>
#include <maya/MTransformationMatrix.h>

namespace bfx::maya {
namespace {

constexpr const char* kLimitFlag = "-l";
constexpr const char* kLimitLongFlag = "-limit";

int readIntFlag(const MArgDatabase& args, const char* flag, int fallback)
{
    if (!args.isFlagSet(flag)) {
        return fallback;
    }

    int value = fallback;
    args.getFlagArgument(flag, 0, value);
    return value;
}

void appendPolyhedron(
    const bfx::ConvexPolyhedron& polyhedron,
    MPointArray& points,
    MIntArray& faceCounts,
    MIntArray& faceConnects)
{
    const int startIndex = static_cast<int>(points.length());
    for (const bfx::Vec3& vertex : polyhedron.vertices) {
        points.append(vertex.x, vertex.y, vertex.z);
    }

    for (const bfx::Face& face : polyhedron.faces) {
        faceCounts.append(static_cast<int>(face.vertices.size()));
        for (std::size_t vertexIndex : face.vertices) {
            faceConnects.append(startIndex + static_cast<int>(vertexIndex));
        }
    }
}

MStatus addIntAttribute(MObject node, const char* longName, const char* shortName, int value)
{
    MStatus status;
    MFnNumericAttribute attrFn;
    const MObject attr = attrFn.create(longName, shortName, MFnNumericData::kInt, value, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    attrFn.setStorable(true);
    attrFn.setKeyable(false);
    attrFn.setReadable(true);
    attrFn.setWritable(false);

    MFnDependencyNode depNode(node, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = depNode.addAttribute(attr);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    return depNode.findPlug(longName, true, &status).setInt(value);
}

MStatus createPreviewGroup(MObject& groupObj, MString& groupName, const MMatrix* sourceWorldMatrix)
{
    MStatus status;
    MDagModifier dag;
    groupObj = dag.createNode("transform", MObject::kNullObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = dag.doIt();
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDagNode groupFn(groupObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    groupName = groupFn.setName("bfxProxyPreview#", false, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    if (sourceWorldMatrix) {
        MFnTransform groupTransform(groupObj, &status);
        CHECK_MSTATUS_AND_RETURN_IT(status);
        status = groupTransform.set(MTransformationMatrix(*sourceWorldMatrix));
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }

    return MS::kSuccess;
}

MStatus createProxyMesh(
    const bfx::ConvexProxy& proxy,
    const MObject& parent,
    MString& createdName)
{
    MStatus status;

    MPointArray points;
    MIntArray faceCounts;
    MIntArray faceConnects;
    appendPolyhedron(proxy.shape, points, faceCounts, faceConnects);

    if (points.length() == 0 || faceCounts.length() == 0) {
        return MS::kFailure;
    }

    MDagModifier dag;
    const MObject transform = dag.createNode("transform", parent, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = dag.doIt();
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDagNode transformFn(transform, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    createdName = transformFn.setName("bfxProxyPreviewCell#", false, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(transform, "bfxProxyId", "bfxPrx", static_cast<int>(proxy.id));
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnMesh meshFn;
    const MObject mesh = meshFn.create(
        points.length(),
        faceCounts.length(),
        points,
        faceCounts,
        faceConnects,
        transform,
        &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnDagNode meshDag(mesh, &status);
    if (status) {
        MString shapeName = createdName;
        shapeName += "Shape";
        meshDag.setName(shapeName, false, &status);
    }

    return MS::kSuccess;
}

void deleteNodeIfExists(const MString& nodeName)
{
    if (nodeName.length() == 0) {
        return;
    }

    MSelectionList selection;
    if (selection.add(nodeName) != MS::kSuccess) {
        return;
    }

    MString command = "delete \"";
    command += nodeName;
    command += "\"";
    MGlobal::executeCommand(command, false, false);
}

} // namespace

void* BfxPreviewProxiesCmd::creator()
{
    return new BfxPreviewProxiesCmd();
}

void BfxPreviewProxiesCmd::clearUndoState()
{
    previousSelection_.clear();
    assetNodeName_ = "";
    createdNodes_.clear();
}

MSyntax BfxPreviewProxiesCmd::newSyntax()
{
    MSyntax syntax;
    syntax.addFlag(kLimitFlag, kLimitLongFlag, MSyntax::kLong);
    return syntax;
}

MStatus BfxPreviewProxiesCmd::doIt(const MArgList& args)
{
    clearUndoState();

    MStatus status;
    MArgDatabase argData(syntax(), args, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MSelectionList selection;
    MGlobal::getActiveSelectionList(selection);
    previousSelection_ = selection;
    if (selection.length() != 1) {
        MGlobal::displayError("bfxPreviewProxies requires exactly one selected bfxAsset or connected prepared source mesh.");
        return MS::kFailure;
    }

    MObject assetObj;
    status = resolveSelectedAsset(selection, assetObj);
    if (!status) {
        MGlobal::displayError("bfxPreviewProxies selection must be a bfxAsset node or a mesh/transform connected to one.");
        return MS::kFailure;
    }

    MFnDependencyNode assetNode(assetObj, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    assetNodeName_ = assetNode.name();

    MString cacheText;
    status = MPlug(assetObj, BfxAssetNode::aCoreData).getValue(cacheText);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    const bfx::AssetCacheParseResult parsed = bfx::deserializeAssetCache(cacheText.asChar());
    if (!parsed.ok) {
        MString error = "bfxPreviewProxies failed to parse bfxAsset.coreData";
        if (!parsed.errors.empty()) {
            error += ": ";
            error += parsed.errors.front().c_str();
        }
        MGlobal::displayError(error);
        return MS::kFailure;
    }

    if (parsed.cache.proxies.empty()) {
        MGlobal::displayError("bfxPreviewProxies selected asset has no proxies.");
        return MS::kFailure;
    }

    const int limit = readIntFlag(argData, kLimitFlag, 0);
    limit_ = limit;
    const std::size_t proxyCount = limit > 0
        ? std::min<std::size_t>(parsed.cache.proxies.size(), static_cast<std::size_t>(limit))
        : parsed.cache.proxies.size();

    MObject groupObj;
    MString groupName;
    MMatrix sourceWorldMatrix;
    const bool objectSpace = assetUsesObjectSpace(assetObj);
    if (objectSpace) {
        status = assetSourceWorldMatrix(assetObj, sourceWorldMatrix);
        CHECK_MSTATUS_AND_RETURN_IT(status);
    }
    status = createPreviewGroup(groupObj, groupName, objectSpace ? &sourceWorldMatrix : nullptr);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MStringArray createdNodes;
    createdNodes.append(groupName);

    for (std::size_t i = 0; i < proxyCount; ++i) {
        MString createdName;
        status = createProxyMesh(parsed.cache.proxies[i], groupObj, createdName);
        if (status) {
            createdNodes.append(createdName);
        }
    }

    MSelectionList outputSelection;
    outputSelection.add(groupObj);
    MGlobal::setActiveSelectionList(outputSelection);

    setResult(createdNodes);
    createdNodes_ = createdNodes;

    MString info = "bfxPreviewProxies created ";
    info += static_cast<int>(createdNodes.length() - 1);
    info += " preview proxy mesh(es) under ";
    info += groupName;
    info += ".";
    MGlobal::displayInfo(info);

    return createdNodes.length() > 1 ? MS::kSuccess : MS::kFailure;
}

MStatus BfxPreviewProxiesCmd::undoIt()
{
    for (int i = static_cast<int>(createdNodes_.length()) - 1; i >= 0; --i) {
        deleteNodeIfExists(createdNodes_[static_cast<unsigned int>(i)]);
    }
    MGlobal::setActiveSelectionList(previousSelection_);
    return MS::kSuccess;
}

MStatus BfxPreviewProxiesCmd::redoIt()
{
    if (assetNodeName_.length() == 0) {
        return MS::kFailure;
    }

    MSelectionList savedPreviousSelection = previousSelection_;
    MSelectionList selection;
    MStatus status = selection.add(assetNodeName_);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    MGlobal::setActiveSelectionList(selection);

    MArgList replayArgs;
    replayArgs.addArg(MString(kLimitLongFlag));
    replayArgs.addArg(limit_);

    status = doIt(replayArgs);
    previousSelection_ = savedPreviousSelection;
    return status;
}

bool BfxPreviewProxiesCmd::isUndoable() const
{
    return true;
}

} // namespace bfx::maya
