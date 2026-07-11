#pragma once

#include <chrono>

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
    bool hasLastPress_ = false;
    short lastPressX_ = 0;
    short lastPressY_ = 0;
    std::chrono::steady_clock::time_point lastPressTime_;
};

class BfxClickContextCommand : public MPxContextCommand {
public:
    static constexpr const char* kCommandName = "bfxClickFractureContext";

    static void* creator();
    MPxContext* makeObj() override;
};

} // namespace bfx::maya
