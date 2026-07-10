#pragma once

#include <maya/MArgList.h>
#include <maya/MPxCommand.h>
#include <maya/MStatus.h>
#include <maya/MSyntax.h>

namespace bfx::maya {

class BfxAssetInfoCmd : public MPxCommand {
public:
    static void* creator();
    static MSyntax newSyntax();
    MStatus doIt(const MArgList& args) override;

    static constexpr const char* kCommandName = "bfxAssetInfo";
};

} // namespace bfx::maya
