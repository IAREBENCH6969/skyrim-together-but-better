#include <windows.h>
#include <tlhelp32.h>
#include <OverlayProc.hpp>
#include "ProcessHandler.h"

namespace
{
// Every TPProcessButBetter.exe (renderer, GPU, network...) is started by the game, which hosts the CEF browser
// process. If the game is killed or crashes, CEF does not always take these helpers down with it, so they were
// left running. This watches the process that started us and ends this helper as soon as it is gone.
DWORD FindParentProcessId() noexcept
{
    const DWORD self = GetCurrentProcessId();
    DWORD parent = 0;

    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return 0;

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry))
    {
        if (entry.th32ProcessID == self)
        {
            parent = entry.th32ParentProcessID;
            break;
        }
    }

    CloseHandle(snapshot);
    return parent;
}

ULONGLONG CreationTime(HANDLE aProcess) noexcept
{
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(aProcess, &created, &exited, &kernel, &user))
        return 0;
    return (static_cast<ULONGLONG>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
}

DWORD WINAPI WatchParent(LPVOID apParent)
{
    const HANDLE parent = static_cast<HANDLE>(apParent);
    WaitForSingleObject(parent, INFINITE);
    // The game is gone: nothing can use this helper any more. Don't run CEF shutdown, it can hang waiting on the
    // dead browser process.
    TerminateProcess(GetCurrentProcess(), 0);
    return 0;
}

void StartParentWatchdog() noexcept
{
    const DWORD parentId = FindParentProcessId();
    if (parentId == 0)
        return;

    const HANDLE parent = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, parentId);
    if (!parent)
    {
        // Parent already gone (or not ours to open). If it is gone, quit right away.
        if (GetLastError() == ERROR_INVALID_PARAMETER)
            TerminateProcess(GetCurrentProcess(), 0);
        return;
    }

    // Windows reuses process ids: a parent created after us is an unrelated process that took a dead parent's id.
    const ULONGLONG parentCreated = CreationTime(parent);
    const ULONGLONG selfCreated = CreationTime(GetCurrentProcess());
    if (parentCreated == 0 || selfCreated == 0 || parentCreated > selfCreated)
    {
        CloseHandle(parent);
        TerminateProcess(GetCurrentProcess(), 0);
        return;
    }

    const HANDLE thread = CreateThread(nullptr, 0, &WatchParent, parent, 0, nullptr);
    if (thread)
        CloseHandle(thread);
    else
        CloseHandle(parent);
}
} // namespace

int APIENTRY WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    StartParentWatchdog();

    // libcef.dll is delay-loaded from the official Skyrim Together Reborn folder the game passes in (under Mod
    // Organizer 2 this program's own mod folder has no copy of it).
    wchar_t runtimeDir[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"STBB_RUNTIME_DIR", runtimeDir, MAX_PATH) > 0)
        SetDllDirectoryW(runtimeDir);

    return TiltedPhoques::UIMain(lpCmdLine, hInstance, []() { return new ProcessHandler; });
}
