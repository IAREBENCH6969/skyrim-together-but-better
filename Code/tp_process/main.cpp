
#include <windows.h>
#include <OverlayProc.hpp>
#include "ProcessHandler.h"

int APIENTRY WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    // libcef.dll is delay-loaded from the official Skyrim Together Reborn folder the game passes in (under Mod
    // Organizer 2 this program's own mod folder has no copy of it).
    wchar_t runtimeDir[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"STBB_RUNTIME_DIR", runtimeDir, MAX_PATH) > 0)
        SetDllDirectoryW(runtimeDir);

    TiltedPhoques::UIMain(lpCmdLine, hInstance, []() { return new ProcessHandler; });
}
