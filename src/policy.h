#pragma once

#include <windows.h>

namespace saa {

struct FilePolicySummary {
    int bypass_count = 0;
    int total_count = 0;
    bool ini_created = false;
};

// Loads the per-file bypass switches from SaaPatcher.ini next to the ASI.
// A missing INI is created with the safe defaults.
FilePolicySummary LoadFilePolicy(HMODULE self_module);

// True when the named file should skip SAA and go to the real CreateFileA.
bool ShouldBypassSaa(const char* filename);

}  // namespace saa
