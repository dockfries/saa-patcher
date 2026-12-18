#pragma once

#include <windows.h>

namespace saa {

// Supplies the module path used for the log file beside the ASI.
void SetLogModule(HMODULE module);

// Appends one timestamped diagnostic line. Logging failure is non-fatal.
void Log(const char* format, ...);

}  // namespace saa
