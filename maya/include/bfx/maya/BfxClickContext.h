#pragma once

#include <maya/MPxContext.h>
#include <maya/MPxContextCommand.h>

namespace bfx::maya {

class BfxClickContext : public MPxContext {
public:
    void toolOnSetup(MEvent& event) override;
    void toolOffCleanup() override;
    MStatus doPress(MEvent& event) override;
    MStatus doPress(
        MEvent& event,
        MHWRender::MUIDrawManager& drawManager,
        const MHWRender::MFrameContext& frameContext) override;

private:
    MStatus fractureAtEvent(MEvent& event);
};

class BfxClickContextCommand : public MPxContextCommand {
public:
    static constexpr const char* kCommandName = "bfxClickFractureContext";

    static void* creator();
    MPxContext* makeObj() override;
};

} // namespace bfx::maya
