#include "bfx/maya/BfxAssetInfoCmd.h"
#include "bfx/maya/BfxAssetNode.h"
#include "bfx/maya/BfxClickContext.h"
#include "bfx/maya/BfxFractureCmd.h"
#include "bfx/maya/BfxFractureSetNode.h"
#include "bfx/maya/BfxInfoCmd.h"
#include "bfx/maya/BfxPrepareCmd.h"
#include "bfx/maya/BfxPreviewPatternCmd.h"
#include "bfx/maya/BfxPreviewProxiesCmd.h"
#include "bfx/Version.h"

#include <maya/MFnPlugin.h>
#include <maya/MGlobal.h>
#include <maya/MStatus.h>

MStatus initializePlugin(MObject obj)
{
    MStatus status;
    MFnPlugin plugin(obj, "BFXPlugin Remake", bfx::kCoreVersionString, "Any", &status);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.registerCommand(
        bfx::maya::BfxInfoCmd::kCommandName,
        bfx::maya::BfxInfoCmd::creator);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.registerCommand(
        bfx::maya::BfxPrepareCmd::kCommandName,
        bfx::maya::BfxPrepareCmd::creator,
        bfx::maya::BfxPrepareCmd::newSyntax);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.registerCommand(
        bfx::maya::BfxFractureCmd::kCommandName,
        bfx::maya::BfxFractureCmd::creator,
        bfx::maya::BfxFractureCmd::newSyntax);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.registerCommand(
        bfx::maya::BfxAssetInfoCmd::kCommandName,
        bfx::maya::BfxAssetInfoCmd::creator,
        bfx::maya::BfxAssetInfoCmd::newSyntax);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.registerCommand(
        bfx::maya::BfxPreviewPatternCmd::kCommandName,
        bfx::maya::BfxPreviewPatternCmd::creator,
        bfx::maya::BfxPreviewPatternCmd::newSyntax);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.registerCommand(
        bfx::maya::BfxPreviewProxiesCmd::kCommandName,
        bfx::maya::BfxPreviewProxiesCmd::creator,
        bfx::maya::BfxPreviewProxiesCmd::newSyntax);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.registerContextCommand(
        bfx::maya::BfxClickContextCommand::kCommandName,
        bfx::maya::BfxClickContextCommand::creator);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.registerNode(
        bfx::maya::BfxAssetNode::kTypeName,
        bfx::maya::BfxAssetNode::kTypeId,
        bfx::maya::BfxAssetNode::creator,
        bfx::maya::BfxAssetNode::initialize);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.registerNode(
        bfx::maya::BfxFractureSetNode::kTypeName,
        bfx::maya::BfxFractureSetNode::kTypeId,
        bfx::maya::BfxFractureSetNode::creator,
        bfx::maya::BfxFractureSetNode::initialize);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    MGlobal::executePythonCommandOnIdle(
        "import bfx_interactive; bfx_interactive.bootstrap_plugin_ui()",
        false);

    return MS::kSuccess;
}

MStatus uninitializePlugin(MObject obj)
{
    MStatus status;
    MFnPlugin plugin(obj);

    MGlobal::executePythonCommand(
        "import bfx_interactive; bfx_interactive.remove_menu()",
        false,
        false);

    status = plugin.deregisterNode(bfx::maya::BfxFractureSetNode::kTypeId);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.deregisterNode(bfx::maya::BfxAssetNode::kTypeId);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.deregisterContextCommand(bfx::maya::BfxClickContextCommand::kCommandName);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.deregisterCommand(bfx::maya::BfxFractureCmd::kCommandName);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.deregisterCommand(bfx::maya::BfxAssetInfoCmd::kCommandName);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.deregisterCommand(bfx::maya::BfxPreviewPatternCmd::kCommandName);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.deregisterCommand(bfx::maya::BfxPreviewProxiesCmd::kCommandName);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.deregisterCommand(bfx::maya::BfxPrepareCmd::kCommandName);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    status = plugin.deregisterCommand(bfx::maya::BfxInfoCmd::kCommandName);
    CHECK_MSTATUS_AND_RETURN_IT(status);

    return MS::kSuccess;
}
