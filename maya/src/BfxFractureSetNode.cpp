#include "bfx/maya/BfxFractureSetNode.h"

#include "bfx/Version.h"

#include <maya/MFnMessageAttribute.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnStringData.h>
#include <maya/MFnTypedAttribute.h>

namespace bfx::maya {

const MTypeId BfxFractureSetNode::kTypeId(0x0013B002);

MObject BfxFractureSetNode::aSetVersion;
MObject BfxFractureSetNode::aFractureSet;
MObject BfxFractureSetNode::aAssetCount;
MObject BfxFractureSetNode::aPieceCount;
MObject BfxFractureSetNode::aActivePieceCount;
MObject BfxFractureSetNode::aRetiredPieceCount;
MObject BfxFractureSetNode::aSourcePatchCount;
MObject BfxFractureSetNode::aInteriorVisualCount;
MObject BfxFractureSetNode::aFractureCount;
MObject BfxFractureSetNode::aImpactCount;
MObject BfxFractureSetNode::aPhysicsHelperCount;
MObject BfxFractureSetNode::aPreviewCount;
MObject BfxFractureSetNode::aExpectRigidBodies;
MObject BfxFractureSetNode::aExpectGround;
MObject BfxFractureSetNode::aExpectGravity;
MObject BfxFractureSetNode::aRuntimeGroundSize;
MObject BfxFractureSetNode::aRuntimeGroundY;
MObject BfxFractureSetNode::aRuntimeGravityMagnitude;
MObject BfxFractureSetNode::aRuntimePlaybackStart;
MObject BfxFractureSetNode::aRuntimePlaybackEnd;
MObject BfxFractureSetNode::aRuntimeSolverStepSize;
MObject BfxFractureSetNode::aRuntimeCollisionTolerance;
MObject BfxFractureSetNode::aRuntimeFriction;
MObject BfxFractureSetNode::aRuntimeBounciness;
MObject BfxFractureSetNode::aLastFracture;
MObject BfxFractureSetNode::aLastFracturePieceCount;
MObject BfxFractureSetNode::aLastFractureElapsedMs;
MObject BfxFractureSetNode::aLastImpactMarker;
MObject BfxFractureSetNode::aLastImpactRadius;
MObject BfxFractureSetNode::aLastImpactX;
MObject BfxFractureSetNode::aLastImpactY;
MObject BfxFractureSetNode::aLastImpactZ;
MObject BfxFractureSetNode::aAssets;
MObject BfxFractureSetNode::aPieces;
MObject BfxFractureSetNode::aFractures;
MObject BfxFractureSetNode::aImpactMarkers;
MObject BfxFractureSetNode::aPhysicsHelpers;
MObject BfxFractureSetNode::aPreviews;

namespace {

MStatus addIntAttribute(MObject& attribute, const char* longName, const char* shortName, int value, bool writable)
{
    MStatus status;
    MFnNumericAttribute nAttr;
    attribute = nAttr.create(longName, shortName, MFnNumericData::kInt, value, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    nAttr.setStorable(true);
    nAttr.setWritable(writable);
    return BfxFractureSetNode::addAttribute(attribute);
}

MStatus addBoolAttribute(MObject& attribute, const char* longName, const char* shortName, bool value, bool writable)
{
    MStatus status;
    MFnNumericAttribute nAttr;
    attribute = nAttr.create(longName, shortName, MFnNumericData::kBoolean, value, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    nAttr.setStorable(true);
    nAttr.setWritable(writable);
    return BfxFractureSetNode::addAttribute(attribute);
}

MStatus addDoubleAttribute(MObject& attribute, const char* longName, const char* shortName, double value, bool writable)
{
    MStatus status;
    MFnNumericAttribute nAttr;
    attribute = nAttr.create(longName, shortName, MFnNumericData::kDouble, value, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    nAttr.setStorable(true);
    nAttr.setWritable(writable);
    return BfxFractureSetNode::addAttribute(attribute);
}

MStatus addStringAttribute(MObject& attribute, const char* longName, const char* shortName, const char* value, bool writable)
{
    MStatus status;
    MFnStringData stringData;
    const MObject defaultValue = stringData.create(value, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MFnTypedAttribute tAttr;
    attribute = tAttr.create(longName, shortName, MFnData::kString, defaultValue, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    tAttr.setStorable(true);
    tAttr.setWritable(writable);
    return BfxFractureSetNode::addAttribute(attribute);
}

MStatus addMessageArrayAttribute(MObject& attribute, const char* longName, const char* shortName)
{
    MStatus status;
    MFnMessageAttribute mAttr;
    attribute = mAttr.create(longName, shortName, &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);
    mAttr.setArray(true);
    mAttr.setIndexMatters(false);
    mAttr.setStorable(true);
    mAttr.setWritable(true);
    return BfxFractureSetNode::addAttribute(attribute);
}

} // namespace

void* BfxFractureSetNode::creator()
{
    return new BfxFractureSetNode();
}

MStatus BfxFractureSetNode::initialize()
{
    MStatus status;

    status = addIntAttribute(aSetVersion, "setVersion", "sv", kCoreVersionMajor, false);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addBoolAttribute(aFractureSet, "bfxFractureSet", "bfxfs", true, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(aAssetCount, "bfxAssetCount", "bfxac", 0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(aPieceCount, "bfxPieceCount", "bfxpc", 0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(aActivePieceCount, "bfxActivePieceCount", "bfxapc", 0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(aRetiredPieceCount, "bfxRetiredPieceCount", "bfxrpc", 0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(aSourcePatchCount, "bfxSourcePatchCount", "bfxspc", 0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(aInteriorVisualCount, "bfxInteriorVisualCount", "bfxivc", 0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(aFractureCount, "bfxFractureCount", "bfxfc", 0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(aImpactCount, "bfxImpactCount", "bfxic", 0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(aPhysicsHelperCount, "bfxPhysicsHelperCount", "bfxphc", 0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(aPreviewCount, "bfxPreviewCount", "bfxprc", 0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addBoolAttribute(aExpectRigidBodies, "bfxExpectRigidBodies", "bfxerb", false, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addBoolAttribute(aExpectGround, "bfxExpectGround", "bfxeg", false, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addBoolAttribute(aExpectGravity, "bfxExpectGravity", "bfxegv", false, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aRuntimeGroundSize, "bfxRuntimeGroundSize", "bfxrgs", 0.0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aRuntimeGroundY, "bfxRuntimeGroundY", "bfxrgy", 0.0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aRuntimeGravityMagnitude, "bfxRuntimeGravityMagnitude", "bfxrgm", 0.0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aRuntimePlaybackStart, "bfxRuntimePlaybackStart", "bfxrps", 1.0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aRuntimePlaybackEnd, "bfxRuntimePlaybackEnd", "bfxrpe", 120.0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aRuntimeSolverStepSize, "bfxRuntimeSolverStepSize", "bfxrss", 0.03, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aRuntimeCollisionTolerance, "bfxRuntimeCollisionTolerance", "bfxrct", 0.02, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aRuntimeFriction, "bfxRuntimeFriction", "bfxrf", 0.5, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aRuntimeBounciness, "bfxRuntimeBounciness", "bfxrb", 0.15, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addStringAttribute(aLastFracture, "bfxLastFracture", "bfxlf", "", true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addIntAttribute(aLastFracturePieceCount, "bfxLastFracturePieceCount", "bfxlfp", 0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aLastFractureElapsedMs, "bfxLastFractureElapsedMs", "bfxlfe", 0.0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addStringAttribute(aLastImpactMarker, "bfxLastImpactMarker", "bfxlim", "", true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aLastImpactRadius, "bfxLastImpactRadius", "bfxlir", 0.0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aLastImpactX, "bfxLastImpactX", "bfxlix", 0.0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aLastImpactY, "bfxLastImpactY", "bfxliy", 0.0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addDoubleAttribute(aLastImpactZ, "bfxLastImpactZ", "bfxliz", 0.0, true);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addMessageArrayAttribute(aAssets, "bfxAssets", "bfxas");
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addMessageArrayAttribute(aPieces, "bfxPieces", "bfxps");
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addMessageArrayAttribute(aFractures, "bfxFractures", "bfxfr");
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addMessageArrayAttribute(aImpactMarkers, "bfxImpactMarkers", "bfxim");
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addMessageArrayAttribute(aPhysicsHelpers, "bfxPhysicsHelpers", "bfxph");
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = addMessageArrayAttribute(aPreviews, "bfxPreviews", "bfxpr");
    CHECK_MSTATUS_AND_RETURN_IT(status);

    return MS::kSuccess;
}

} // namespace bfx::maya
