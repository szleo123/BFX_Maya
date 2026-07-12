#pragma once

#include <maya/MArgList.h>
#include <maya/MObjectHandle.h>
#include <maya/MPxCommand.h>
#include <maya/MSelectionList.h>
#include <maya/MStatus.h>
#include <maya/MString.h>
#include <maya/MStringArray.h>
#include <maya/MSyntax.h>

namespace bfx::maya {

class BfxFractureCmd : public MPxCommand {
public:
    static void* creator();
    static MSyntax newSyntax();
    MStatus doIt(const MArgList& args) override;
    MStatus undoIt() override;
    MStatus redoIt() override;
    bool isUndoable() const override;

    static constexpr const char* kCommandName = "bfxFracture";

private:
    void clearUndoState();

    MSelectionList previousSelection_;
    MObjectHandle assetObjectHandle_;
    MString assetNodeName_;
    MString outputGroupName_;
    MString sourceNodeName_;
    bool sourceVisibilityChanged_ = false;
    bool sourceWasVisible_ = true;

    int patternIndex_ = 0;
    bool hasImpactPosition_ = false;
    double impactX_ = 0.0;
    double impactY_ = 0.0;
    double impactZ_ = 0.0;
    bool hasImpactNormal_ = false;
    double normalX_ = 0.0;
    double normalY_ = 0.0;
    double normalZ_ = 1.0;
    double radius_ = -1.0;
    double damageDepthRatio_ = 1.0;
    double damageSurfaceSpread_ = 1.0;
    double damageIrregularity_ = 0.08;
    int seed_ = 1;
    bool localizePattern_ = false;
    double explode_ = 0.0;
    bool hideSource_ = false;
    int maxPieces_ = 0;
    bool sourcePatches_ = false;
    bool sourcePatchVisuals_ = false;
    double density_ = 1.0;
};

} // namespace bfx::maya
