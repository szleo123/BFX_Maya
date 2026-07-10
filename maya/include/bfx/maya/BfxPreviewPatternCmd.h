#pragma once

#include <maya/MArgList.h>
#include <maya/MPxCommand.h>
#include <maya/MSelectionList.h>
#include <maya/MStatus.h>
#include <maya/MString.h>
#include <maya/MStringArray.h>
#include <maya/MSyntax.h>

namespace bfx::maya {

class BfxPreviewPatternCmd : public MPxCommand {
public:
    static void* creator();
    static MSyntax newSyntax();
    MStatus doIt(const MArgList& args) override;
    MStatus undoIt() override;
    MStatus redoIt() override;
    bool isUndoable() const override;

    static constexpr const char* kCommandName = "bfxPreviewPattern";

private:
    void clearUndoState();

    MSelectionList previousSelection_;
    MString assetNodeName_;
    MStringArray createdNodes_;
    int patternIndex_ = 0;
    int limit_ = 0;
};

} // namespace bfx::maya
