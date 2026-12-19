// Optional OpenVWorlds Lab build only. No changes to registered RenderHost.
#pragma once
#include "../vwcommon/portable_settings.h"

static bool LabReady()
{
    // A bare executable from the build tree has no embedded class redirects.
    // Never fall back to a registered installation.
    if (!LabLocalModule(L"openvworlds_view.exe") ||
        GetFileAttributesW(L"heartbeat") == INVALID_FILE_ATTRIBUTES ||
        GetFileAttributesW(L"ready") == INVALID_FILE_ATTRIBUTES)
        return false;
    const wchar_t* required[] = {L"VWSYSTEM.Client.1", L"VWSYSTEM.RenderRoot.1",
        L"VWSYSTEM.Frame.1", L"VWSYSTEM.Render3D.1", L"VWSYSTEM.Render2D.1",
        L"VWSYSTEM.NavigationTool3D.1", L"VWSYSTEM.PickTool.1", L"VWSYSTEM.PickData.1",
        L"VWSYSTEM.MultimediaEx.1", L"VWSTUDIO.StudioEx.1", L"VWEXEMP.FoundationExemplars.1"};
    for (auto name : required) {
        ACTCTX_SECTION_KEYED_DATA data = {};
        data.cbSize = sizeof data;
        if (!FindActCtxSectionStringW(0, nullptr, ACTIVATION_CONTEXT_SECTION_COM_PROGID_REDIRECTION,
                                     name, &data)) return false;
    }
    ACTCTX_SECTION_KEYED_DATA data = {};
    data.cbSize = sizeof data;
    return FindActCtxSectionGuid(0, nullptr, ACTIVATION_CONTEXT_SECTION_COM_SERVER_REDIRECTION,
                                 &CLSID_VWRenderView, &data) != FALSE;
}
