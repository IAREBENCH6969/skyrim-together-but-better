#pragma once

namespace loader
{
// The add-on ships only its own files. The browser overlay runtime (libcef.dll, chrome_elf.dll, the .pak files,
// locales...) comes from the official Skyrim Together Reborn install. When the add-on runs from its own folder
// (a separate Mod Organizer 2 mod), copies the missing runtime files from the user's official install into that
// folder. Returns false (after telling the user) when libcef.dll is still missing.
bool EnsureOfficialRuntimeFiles();
} // namespace loader
