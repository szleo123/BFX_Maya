#pragma once

#include <maya/MArgList.h>
#include <maya/MPxCommand.h>
#include <maya/MStatus.h>

namespace bfx::maya {

class BfxInfoCmd : public MPxCommand {
public:
    static void* creator();
    MStatus doIt(const MArgList& args) override;

    static constexpr const char* kCommandName = "bfxInfo";
};

} // namespace bfx::maya

