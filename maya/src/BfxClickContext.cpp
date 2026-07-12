#include "bfx/maya/BfxClickContext.h"

#include <algorithm>
#include <cmath>
#include <sstream>

#include <maya/MColor.h>
#include <maya/MDoubleArray.h>
#include <maya/MEvent.h>
#include <maya/MGlobal.h>
#include <maya/MString.h>
#include <maya/MUIDrawManager.h>

namespace bfx::maya {

void BfxClickContext::toolOnSetup(MEvent&)
{
    hasLastPress_ = false;
    cursorValid_ = false;
    setTitleString("BFX Click Fracture");
    setHelpString("Click a prepared source or live fragment to fracture it at the cursor.");
    MGlobal::executePythonCommandOnIdle(
        "import bfx_interactive; bfx_interactive.show_click_context_status()",
        false);
}

void BfxClickContext::toolOffCleanup()
{
    cursorValid_ = false;
    MPxContext::toolOffCleanup();
}

MStatus BfxClickContext::updateCursorAtEvent(MEvent& event)
{
    short x = 0;
    short y = 0;
    MStatus status = event.getPosition(x, y);
    if (!status) {
        cursorValid_ = false;
        return status;
    }

    const auto now = std::chrono::steady_clock::now();
    if (lastHoverTime_.time_since_epoch().count() != 0
        && std::chrono::duration_cast<std::chrono::milliseconds>(now - lastHoverTime_).count() < 16) {
        return MS::kSuccess;
    }
    lastHoverTime_ = now;

    std::ostringstream command;
    command << "__import__('bfx_interactive')._context_hover_native("
            << static_cast<int>(x) << ", " << static_cast<int>(y) << ")";
    MDoubleArray feedback;
    status = MGlobal::executePythonCommand(command.str().c_str(), feedback, false, false);
    if (!status || feedback.length() < 9 || feedback[0] < 0.5) {
        cursorValid_ = false;
        return MS::kSuccess;
    }

    cursorPoint_ = MPoint(feedback[1], feedback[2], feedback[3]);
    cursorNormal_ = MVector(feedback[4], feedback[5], feedback[6]);
    cursorRadius_ = std::max(feedback[7], 0.0);
    cursorDepth_ = std::max(feedback[8], 0.0);
    cursorValid_ = cursorRadius_ > 0.0 && cursorNormal_.length() > 1.0e-8;
    if (cursorValid_) {
        cursorNormal_.normalize();
    }
    return MS::kSuccess;
}

MStatus BfxClickContext::fractureAtEvent(MEvent& event)
{
    cursorValid_ = false;
    short x = 0;
    short y = 0;
    MStatus status = event.getPosition(x, y);
    if (!status) {
        return status;
    }

    const auto now = std::chrono::steady_clock::now();
    if (hasLastPress_
        && x == lastPressX_
        && y == lastPressY_
        && std::chrono::duration_cast<std::chrono::milliseconds>(now - lastPressTime_).count() < 250) {
        // Maya 2025 can invoke both MPxContext press overloads for one VP2
        // mouse event. Queueing both would fracture once and then raycast the
        // same stale screen point again after the scene has changed.
        return MS::kSuccess;
    }
    hasLastPress_ = true;
    lastPressX_ = x;
    lastPressY_ = y;
    lastPressTime_ = now;

    std::ostringstream command;
    command << "import bfx_interactive; bfx_interactive._context_press_native("
            << static_cast<int>(x) << ", " << static_cast<int>(y) << ")";
    // DG edits and Bullet body creation are unsafe while Maya is still
    // inside the viewport mouse callback (and can re-enter its undo stack).
    // Queue the complete click transaction for the next idle cycle instead.
    MGlobal::executePythonCommandOnIdle(command.str().c_str(), false);
    return MS::kSuccess;
}

MStatus BfxClickContext::doPress(MEvent& event)
{
    return fractureAtEvent(event);
}

MStatus BfxClickContext::doPress(
    MEvent& event,
    MHWRender::MUIDrawManager&,
    const MHWRender::MFrameContext&)
{
    return fractureAtEvent(event);
}

MStatus BfxClickContext::doPtrMoved(MEvent& event)
{
    return updateCursorAtEvent(event);
}

MStatus BfxClickContext::doPtrMoved(
    MEvent& event,
    MHWRender::MUIDrawManager& drawManager,
    const MHWRender::MFrameContext& frameContext)
{
    updateCursorAtEvent(event);
    return drawFeedback(drawManager, frameContext);
}

MStatus BfxClickContext::drawFeedback(
    MHWRender::MUIDrawManager& drawManager,
    const MHWRender::MFrameContext&)
{
    if (!cursorValid_) {
        return MS::kSuccess;
    }

    MDoubleArray dimensions;
    const MStatus dimensionStatus = MGlobal::executePythonCommand(
        "__import__('bfx_interactive')._context_cursor_dimensions_native()",
        dimensions,
        false,
        false);
    if (!dimensionStatus || dimensions.length() < 3 || dimensions[0] < 0.5) {
        cursorValid_ = false;
        return MS::kSuccess;
    }
    cursorRadius_ = std::max(dimensions[1], 0.0);
    cursorDepth_ = std::max(dimensions[2], 0.0);
    if (cursorRadius_ <= 0.0) {
        cursorValid_ = false;
        return MS::kSuccess;
    }

    const double offset = std::max(cursorRadius_ * 0.002, 1.0e-4);
    const MPoint center = cursorPoint_ + cursorNormal_ * offset;
    const MVector reference = std::abs(cursorNormal_.y) < 0.9
        ? MVector(0.0, 1.0, 0.0)
        : MVector(1.0, 0.0, 0.0);
    MVector tangent = cursorNormal_ ^ reference;
    tangent.normalize();
    MVector bitangent = cursorNormal_ ^ tangent;
    bitangent.normalize();
    const double crossRadius = cursorRadius_ * 0.12;

    drawManager.beginDrawable(MHWRender::MUIDrawManager::kNonSelectable);
    drawManager.setColor(MColor(1.0f, 0.48f, 0.08f, 1.0f));
    drawManager.setLineWidth(2.0f);
    drawManager.circle(center, cursorNormal_, cursorRadius_, 64, false);
    drawManager.line(center - tangent * crossRadius, center + tangent * crossRadius);
    drawManager.line(center - bitangent * crossRadius, center + bitangent * crossRadius);
    drawManager.endDrawable();
    return MS::kSuccess;
}

void* BfxClickContextCommand::creator()
{
    return new BfxClickContextCommand();
}

MPxContext* BfxClickContextCommand::makeObj()
{
    return new BfxClickContext();
}

} // namespace bfx::maya
