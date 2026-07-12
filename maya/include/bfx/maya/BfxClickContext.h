#pragma once

#include <chrono>

#include <maya/MPxContext.h>
#include <maya/MPxContextCommand.h>
#include <maya/MPoint.h>
#include <maya/MVector.h>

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
    MStatus doPtrMoved(MEvent& event) override;
    MStatus doPtrMoved(
        MEvent& event,
        MHWRender::MUIDrawManager& drawManager,
        const MHWRender::MFrameContext& frameContext) override;
    MStatus drawFeedback(
        MHWRender::MUIDrawManager& drawManager,
        const MHWRender::MFrameContext& frameContext) override;

private:
    MStatus fractureAtEvent(MEvent& event);
    MStatus updateCursorAtEvent(MEvent& event);
    bool hasLastPress_ = false;
    short lastPressX_ = 0;
    short lastPressY_ = 0;
    std::chrono::steady_clock::time_point lastPressTime_;
    std::chrono::steady_clock::time_point lastHoverTime_;
    bool cursorValid_ = false;
    MPoint cursorPoint_;
    MVector cursorNormal_ {0.0, 1.0, 0.0};
    double cursorRadius_ = 0.0;
    double cursorDepth_ = 0.0;
};

class BfxClickContextCommand : public MPxContextCommand {
public:
    static constexpr const char* kCommandName = "bfxClickFractureContext";

    static void* creator();
    MPxContext* makeObj() override;
};

} // namespace bfx::maya
