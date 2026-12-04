#pragma once

namespace loader
{
// The add-on ships only its own files. The browser overlay runtime (libcef.dll, chrome_elf.dll, the .pak files,
// locales...) is the official Skyrim Together Reborn install's, used where it is: nothing is copied. Returns false
// (after telling the user) when the official files aren't there.
bool CheckOfficialRuntimeFiles();
} // namespace loader
