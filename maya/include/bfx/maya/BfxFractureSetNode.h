#pragma once

#include <maya/MObject.h>
#include <maya/MPxNode.h>
#include <maya/MStatus.h>
#include <maya/MTypeId.h>

namespace bfx::maya {

class BfxFractureSetNode : public MPxNode {
public:
    static void* creator();
    static MStatus initialize();

    static constexpr const char* kTypeName = "bfxFractureSet";
    static const MTypeId kTypeId;

    static MObject aSetVersion;
    static MObject aFractureSet;
    static MObject aAssetCount;
    static MObject aPieceCount;
    static MObject aActivePieceCount;
    static MObject aRetiredPieceCount;
    static MObject aSourcePatchCount;
    static MObject aInteriorVisualCount;
    static MObject aFractureCount;
    static MObject aImpactCount;
    static MObject aPhysicsHelperCount;
    static MObject aPreviewCount;
    static MObject aExpectRigidBodies;
    static MObject aExpectGround;
    static MObject aExpectGravity;
    static MObject aRuntimeGroundSize;
    static MObject aRuntimeGroundY;
    static MObject aRuntimeGravityMagnitude;
    static MObject aRuntimePlaybackStart;
    static MObject aRuntimePlaybackEnd;
    static MObject aRuntimeSolverStepSize;
    static MObject aRuntimeCollisionTolerance;
    static MObject aRuntimeFriction;
    static MObject aRuntimeBounciness;
    static MObject aLastFracture;
    static MObject aLastFracturePieceCount;
    static MObject aLastFractureElapsedMs;
    static MObject aLastImpactMarker;
    static MObject aLastImpactRadius;
    static MObject aLastImpactX;
    static MObject aLastImpactY;
    static MObject aLastImpactZ;
    static MObject aAssets;
    static MObject aPieces;
    static MObject aFractures;
    static MObject aImpactMarkers;
    static MObject aPhysicsHelpers;
    static MObject aPreviews;
};

} // namespace bfx::maya
