#include "bfx/maya/AssetSelection.h"

#include "bfx/maya/BfxAssetNode.h"

#include <maya/MDagPath.h>
#include <maya/MFn.h>
#include <maya/MFnDagNode.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MPlug.h>
#include <maya/MPlugArray.h>
#include <maya/MString.h>

#include <cctype>
#include <string>
#include <vector>

namespace bfx::maya {
namespace {

struct AssetCandidate {
    MObject object;
    int trailingNumber = -1;
    unsigned int connectionIndex = 0;
};

int trailingNumber(const MString& name)
{
    const std::string text = name.asChar();
    if (text.empty() || !std::isdigit(static_cast<unsigned char>(text.back()))) {
        return -1;
    }

    std::size_t firstDigit = text.size();
    while (firstDigit > 0 && std::isdigit(static_cast<unsigned char>(text[firstDigit - 1]))) {
        --firstDigit;
    }

    try {
        return std::stoi(text.substr(firstDigit));
    } catch (...) {
        return -1;
    }
}

bool preferAssetCandidate(const AssetCandidate& lhs, const AssetCandidate& rhs)
{
    if (lhs.trailingNumber != rhs.trailingNumber) {
        return lhs.trailingNumber > rhs.trailingNumber;
    }
    return lhs.connectionIndex > rhs.connectionIndex;
}

bool connectedBfxAssetFromMessage(MObject node, MObject& assetObj)
{
    MStatus status;
    MFnDependencyNode depNode(node, &status);
    if (!status) {
        return false;
    }

    MPlug message = depNode.findPlug("message", true, &status);
    if (!status) {
        return false;
    }

    MPlugArray connections;
    if (!message.connectedTo(connections, false, true)) {
        return false;
    }

    std::vector<AssetCandidate> candidates;
    for (unsigned int i = 0; i < connections.length(); ++i) {
        MObject connectedNode = connections[i].node();
        if (isBfxAssetNode(connectedNode)) {
            MFnDependencyNode assetNode(connectedNode, &status);
            candidates.push_back({connectedNode, status ? trailingNumber(assetNode.name()) : -1, i});
        }
    }

    if (candidates.empty()) {
        return false;
    }

    AssetCandidate best = candidates.front();
    for (std::size_t i = 1; i < candidates.size(); ++i) {
        if (preferAssetCandidate(candidates[i], best)) {
            best = candidates[i];
        }
    }
    assetObj = best.object;
    return true;
}

} // namespace

bool isBfxAssetNode(MObject node)
{
    MStatus status;
    MFnDependencyNode depNode(node, &status);
    return status && depNode.typeName() == BfxAssetNode::kTypeName;
}

MStatus resolveSelectedAsset(const MSelectionList& selection, MObject& assetObj)
{
    MStatus status;
    MObject selectedObj;
    status = selection.getDependNode(0, selectedObj);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    if (isBfxAssetNode(selectedObj)) {
        assetObj = selectedObj;
        return MS::kSuccess;
    }

    if (connectedBfxAssetFromMessage(selectedObj, assetObj)) {
        return MS::kSuccess;
    }

    MDagPath selectedPath;
    status = selection.getDagPath(0, selectedPath);
    if (status) {
        MObject parentObj = MObject::kNullObj;
        if (!selectedPath.node().hasFn(MFn::kTransform)) {
            MFnDagNode dagNode(selectedPath.node(), &status);
            if (status && dagNode.parentCount() > 0) {
                parentObj = dagNode.parent(0, &status);
            }
        }

        if (!parentObj.isNull() && connectedBfxAssetFromMessage(parentObj, assetObj)) {
            return MS::kSuccess;
        }
    }

    return MS::kNotFound;
}

bool assetUsesObjectSpace(MObject assetObj)
{
    MStatus status;
    MFnDependencyNode assetNode(assetObj, &status);
    if (!status || !assetNode.hasAttribute("bfxCoordinateSpace")) {
        return false;
    }

    const MPlug coordinateSpacePlug = assetNode.findPlug("bfxCoordinateSpace", true, &status);
    if (!status) {
        return false;
    }

    MString coordinateSpace;
    if (coordinateSpacePlug.getValue(coordinateSpace) != MS::kSuccess) {
        return false;
    }
    return coordinateSpace == "object";
}

MStatus assetSourceDagPath(MObject assetObj, MDagPath& sourcePath)
{
    MStatus status;
    const MPlug sourcePlug(assetObj, BfxAssetNode::aSourceMesh);
    MPlugArray connections;
    const bool connected = sourcePlug.connectedTo(connections, true, false, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    if (!connected || connections.length() == 0) {
        return MS::kNotFound;
    }

    const MObject sourceObject = connections[0].node();
    if (!sourceObject.hasFn(MFn::kDagNode)) {
        return MS::kInvalidParameter;
    }

    MFnDagNode sourceNode(sourceObject, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    status = sourceNode.getPath(sourcePath);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    return MS::kSuccess;
}

MStatus assetSourceWorldMatrix(MObject assetObj, MMatrix& worldMatrix)
{
    MDagPath sourcePath;
    MStatus status = assetSourceDagPath(assetObj, sourcePath);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    worldMatrix = sourcePath.inclusiveMatrix(&status);
    return status;
}

} // namespace bfx::maya
