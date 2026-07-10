#include "bfx/maya/BfxAssetNode.h"

#include "bfx/AssetCache.h"
#include "bfx/Version.h"

#include <maya/MFnMessageAttribute.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnStringData.h>
#include <maya/MFnTypedAttribute.h>

namespace bfx::maya {

const MTypeId BfxAssetNode::kTypeId(0x0013B001);

MObject BfxAssetNode::aAssetVersion;
MObject BfxAssetNode::aProxyCount;
MObject BfxAssetNode::aCompoundCount;
MObject BfxAssetNode::aPatternCount;
MObject BfxAssetNode::aPrepared;
MObject BfxAssetNode::aCoreData;
MObject BfxAssetNode::aSourceMesh;

void* BfxAssetNode::creator()
{
    return new BfxAssetNode();
}

MStatus BfxAssetNode::initialize()
{
    MStatus status;

    MFnNumericAttribute nAttr;
    MFnTypedAttribute tAttr;
    MFnMessageAttribute mAttr;
    MFnStringData stringData;

    aAssetVersion = nAttr.create("assetVersion", "av", MFnNumericData::kInt, kCoreVersionMajor, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    nAttr.setStorable(true);
    nAttr.setWritable(false);
    addAttribute(aAssetVersion);

    aProxyCount = nAttr.create("proxyCount", "pc", MFnNumericData::kInt, 0, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    nAttr.setStorable(true);
    nAttr.setWritable(true);
    addAttribute(aProxyCount);

    aCompoundCount = nAttr.create("compoundCount", "cc", MFnNumericData::kInt, 0, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    nAttr.setStorable(true);
    nAttr.setWritable(true);
    addAttribute(aCompoundCount);

    aPatternCount = nAttr.create("patternCount", "ptc", MFnNumericData::kInt, 0, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    nAttr.setStorable(true);
    nAttr.setWritable(true);
    addAttribute(aPatternCount);

    aPrepared = nAttr.create("prepared", "prd", MFnNumericData::kBoolean, false, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    nAttr.setStorable(true);
    nAttr.setWritable(true);
    addAttribute(aPrepared);

    const MObject emptyString = stringData.create(serializeAssetCache({}).c_str(), &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    aCoreData = tAttr.create("coreData", "cd", MFnData::kString, emptyString, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    tAttr.setStorable(true);
    tAttr.setWritable(true);
    addAttribute(aCoreData);

    aSourceMesh = mAttr.create("sourceMesh", "sm", &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    mAttr.setStorable(true);
    mAttr.setWritable(true);
    addAttribute(aSourceMesh);

    return MS::kSuccess;
}

} // namespace bfx::maya
