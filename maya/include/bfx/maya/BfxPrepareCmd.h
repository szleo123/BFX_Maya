#pragma once

#include <maya/MArgList.h>
#include <maya/MPxCommand.h>
#include <maya/MSelectionList.h>
#include <maya/MStatus.h>
#include <maya/MString.h>
#include <maya/MSyntax.h>

namespace bfx::maya {

class BfxPrepareCmd : public MPxCommand {
public:
    static void* creator();
    static MSyntax newSyntax();
    MStatus doIt(const MArgList& args) override;
    MStatus undoIt() override;
    MStatus redoIt() override;
    bool isUndoable() const override;

    static constexpr const char* kCommandName = "bfxPrepare";

private:
    void clearUndoState();

    MSelectionList previousSelection_;
    MString sourceNodeName_;
    MString assetNodeName_;

    int cellsX_ = 2;
    int cellsY_ = 1;
    int cellsZ_ = 1;
    int proxyX_ = 1;
    int proxyY_ = 1;
    int proxyZ_ = 1;
    bool singleGroup_ = false;
    MString pattern_ = "grid";
    int sites_ = 8;
    int sectors_ = 8;
    int seed_ = 1;
    double sliceAngle_ = 35.0;
    bool meshOccupancy_ = false;
    MString proxyCacheData_;
    MString proxyBackend_ = "bounds";
};

} // namespace bfx::maya
