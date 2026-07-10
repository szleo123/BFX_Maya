#pragma once

#include <maya/MDagPath.h>
#include <maya/MMatrix.h>
#include <maya/MObject.h>
#include <maya/MSelectionList.h>
#include <maya/MStatus.h>

namespace bfx::maya {

bool isBfxAssetNode(MObject node);
MStatus resolveSelectedAsset(const MSelectionList& selection, MObject& assetObj);
bool assetUsesObjectSpace(MObject assetObj);
MStatus assetSourceDagPath(MObject assetObj, MDagPath& sourcePath);
MStatus assetSourceWorldMatrix(MObject assetObj, MMatrix& worldMatrix);

} // namespace bfx::maya
