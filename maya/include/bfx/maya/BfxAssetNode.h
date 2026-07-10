#pragma once

#include <maya/MObject.h>
#include <maya/MPxNode.h>
#include <maya/MStatus.h>
#include <maya/MTypeId.h>

namespace bfx::maya {

class BfxAssetNode : public MPxNode {
public:
    static void* creator();
    static MStatus initialize();

    static constexpr const char* kTypeName = "bfxAsset";
    static const MTypeId kTypeId;

    static MObject aAssetVersion;
    static MObject aProxyCount;
    static MObject aCompoundCount;
    static MObject aPatternCount;
    static MObject aPrepared;
    static MObject aCoreData;
    static MObject aSourceMesh;
};

} // namespace bfx::maya

