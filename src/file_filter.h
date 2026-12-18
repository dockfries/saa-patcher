#pragma once

#include <windows.h>

#include <cstdint>

namespace saa {

enum class FilterInstallResult {
    Installed,
    WaitForArchive,
    Failed,
};

// Replaces the per-object virtual GetFileIndex(char*) slot with a filter that
// sends configured filenames to the real CreateFileA and leaves all others to
// SAMP's original SAA lookup.
FilterInstallResult InstallArchiveFileFilter(HMODULE samp_module, std::uintptr_t global_address);

}  // namespace saa
