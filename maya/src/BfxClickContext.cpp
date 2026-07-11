#include "bfx/maya/BfxClickContext.h"

#include <sstream>

#include <maya/MEvent.h>
#include <maya/MGlobal.h>
#include <maya/MString.h>

namespace bfx::maya {

void BfxClickContext::toolOnSetup(MEvent&)
{
    setTitleString("BFX Click Fracture");
    setHelpString("Click a prepared source or live fragment to fracture it at the cursor.");
    MGlobal::executePythonCommandOnIdle(
        "import bfx_interactive; bfx_interactive.show_click_context_status()",
        false);
}

void BfxClickContext::toolOffCleanup()
{
    MPxContext::toolOffCleanup();
}

MStatus BfxClickContext::fractureAtEvent(MEvent& event)
{
    short x = 0;
    short y = 0;
    MStatus status = event.getPosition(x, y);
    if (!status) {
        return status;
    }

    std::ostringstream command;
    command << "import bfx_interactive; bfx_interactive._context_press_native("
            << static_cast<int>(x) << ", " << static_cast<int>(y) << ")";
    // DG edits and legacy rigid-body creation are unsafe while Maya is still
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

void* BfxClickContextCommand::creator()
{
    return new BfxClickContextCommand();
}

MPxContext* BfxClickContextCommand::makeObj()
{
    return new BfxClickContext();
}

} // namespace bfx::maya
