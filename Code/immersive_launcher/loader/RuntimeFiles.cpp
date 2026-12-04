#include "RuntimeFiles.h"

#include "TargetConfig.h"
#include "utils/Registry.h"

#include <TiltedCore/Filesystem.hpp>

#include <Windows.h>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace loader
{
namespace
{
constexpr wchar_t kTiltedRegistryPath[] = LR"(Software\TiltedPhoques\TiltedEvolution\)" SHORT_NAME;
constexpr wchar_t kRuntimeMarker[] = L"libcef.dll";
constexpr wchar_t kOfficialFolder[] = L"SkyrimTogetherReborn";

// Official Skyrim Together files the add-on doesn't need: its own programs, its UI and its settings.
constexpr const wchar_t* kSkipped[] = {L"SkyrimTogether.exe", L"SkyrimTogetherServer.exe", L"STServer.dll", L"TPProcess.exe", L"EarlyLoad.dll", L"UI", L"config", L"logs"};

bool IsSkipped(const fs::path& aName) noexcept
{
    for (const wchar_t* cName : kSkipped)
    {
        if (_wcsicmp(aName.c_str(), cName) == 0)
            return true;
    }
    return false;
}

bool IsOfficialFolder(const fs::path& aFolder) noexcept
{
    std::error_code ec;
    return fs::exists(aFolder / kRuntimeMarker, ec) && fs::exists(aFolder / L"SkyrimTogether.exe", ec);
}

// Where the official runtime may be, best first.
std::vector<fs::path> FindOfficialFolders(const fs::path& acAppPath) noexcept
{
    std::vector<fs::path> folders;
    std::error_code ec;

    // Mod Organizer 2: <instance>\mods\<add-on mod>\SkyrimTogetherReborn, the official mod is a sibling mod.
    const fs::path modsFolder = acAppPath.parent_path().parent_path();
    for (fs::directory_iterator it(modsFolder, ec), end; !ec && it != end; it.increment(ec))
    {
        const fs::path candidate = it->path() / kOfficialFolder;
        if (candidate != acAppPath && IsOfficialFolder(candidate))
            folders.push_back(candidate);
    }

    // The game's Data folder (a manual or Vortex install, or Mod Organizer's virtual Data folder).
    const std::wstring titlePath = Registry::ReadString<wchar_t>(HKEY_CURRENT_USER, kTiltedRegistryPath, L"TitlePath");
    if (!titlePath.empty())
    {
        const fs::path candidate = fs::path(titlePath) / L"Data" / kOfficialFolder;
        if (candidate != acAppPath && IsOfficialFolder(candidate))
            folders.push_back(candidate);
    }

    return folders;
}

bool CopyMissing(const fs::path& acFrom, const fs::path& acTo) noexcept
{
    std::error_code ec;
    for (fs::directory_iterator it(acFrom, ec), end; !ec && it != end; it.increment(ec))
    {
        const fs::path name = it->path().filename();
        if (IsSkipped(name))
            continue;

        std::error_code copyEc;
        fs::copy(it->path(), acTo / name, fs::copy_options::recursive | fs::copy_options::skip_existing, copyEc);
    }
    return fs::exists(acTo / kRuntimeMarker, ec);
}
} // namespace

bool EnsureOfficialRuntimeFiles()
{
    const fs::path appPath = TiltedPhoques::GetPath();
    std::error_code ec;
    if (fs::exists(appPath / kRuntimeMarker, ec))
        return true;

    for (const fs::path& folder : FindOfficialFolders(appPath))
    {
        if (CopyMissing(folder, appPath))
            return true;
    }

    MessageBoxW(
        nullptr,
        L"Skyrim Together But Better is an add-on: it needs the official Skyrim Together Reborn (1.8.1 or newer) "
        L"installed and working, and couldn't find it.\n\n"
        L"Mod Organizer 2: install Skyrim Together Reborn as a mod, tick it, start it once with SkyrimTogether.exe, "
        L"then tick this add-on and put it below Skyrim Together Reborn (or merge the add-on into the Skyrim "
        L"Together Reborn mod).\n\n"
        L"Vortex or manual install: put the add-on's files in the same Data\\SkyrimTogetherReborn folder as the "
        L"official files.",
        L"Skyrim Together But Better", MB_OK | MB_ICONERROR);
    return false;
}
} // namespace loader
