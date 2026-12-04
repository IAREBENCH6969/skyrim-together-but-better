#include "RuntimeFiles.h"

#include <TiltedCore/Filesystem.hpp>

#include <Windows.h>
#include <filesystem>

namespace fs = std::filesystem;

namespace loader
{
bool CheckOfficialRuntimeFiles()
{
    // Under Mod Organizer 2 this is the virtual Data\SkyrimTogetherReborn folder, where the add-on's mod and the
    // official Skyrim Together Reborn mod show up together. With Vortex or a manual install, both sets of files are
    // in that folder anyway. Nothing is copied: the browser runtime is loaded from the official files where they are.
    const fs::path appPath = TiltedPhoques::GetPath();
    std::error_code ec;
    if (fs::exists(appPath / L"libcef.dll", ec))
    {
        // TPProcessButBetter.exe (the browser helper) looks here for libcef.dll; under MO2 its own folder has none.
        SetEnvironmentVariableW(L"STBB_RUNTIME_DIR", appPath.c_str());
        return true;
    }

    MessageBoxW(
        nullptr,
        L"Skyrim Together But Better is an add-on: it needs the official Skyrim Together Reborn (1.8.1 or newer, "
        L"Nexus mod 69993) installed and working, and couldn't find it.\n\n"
        L"Mod Organizer 2: install Skyrim Together Reborn as its own mod and tick it, then tick this add-on too.\n\n"
        L"Vortex or manual install: install Skyrim Together Reborn so its files are in Data\\SkyrimTogetherReborn, "
        L"next to this add-on's files.",
        L"Skyrim Together But Better", MB_OK | MB_ICONERROR);
    return false;
}
} // namespace loader
