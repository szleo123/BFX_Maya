#include "bfx/maya/BfxInfoCmd.h"

#include "bfx/Version.h"

#include <maya/MGlobal.h>
#include <maya/MString.h>

namespace bfx::maya {

void* BfxInfoCmd::creator()
{
    return new BfxInfoCmd();
}

MStatus BfxInfoCmd::doIt(const MArgList&)
{
    MString info = "BFXMaya remake plugin; bfx_core ";
    info += kCoreVersionString;
    info += "; commands: bfxInfo, bfxPrepare, bfxFracture, bfxAssetInfo, bfxPreviewPattern, bfxPreviewProxies; context: bfxClickFractureContext; nodes: bfxAsset, bfxFractureSet";

    MGlobal::displayInfo(info);
    setResult(info);
    return MS::kSuccess;
}

} // namespace bfx::maya
