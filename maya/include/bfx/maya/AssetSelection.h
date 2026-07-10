#pragma once

#include <maya/MObject.h>
#include <maya/MSelectionList.h>
#include <maya/MStatus.h>

namespace bfx::maya {

bool isBfxAssetNode(MObject node);
MStatus resolveSelectedAsset(const MSelectionList& selection, MObject& assetObj);

} // namespace bfx::maya
