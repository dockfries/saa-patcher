#include "diagnostics.h"

#include <cstdarg>
#include <cstdio>

namespace saa {
namespace {

HMODULE g_log_module = nullptr;

bool GetLogPath(wchar_t path[MAX_PATH]) {
    if (g_log_module == nullptr) {
        return false;
    }

    const DWORD length = GetModuleFileNameW(g_log_module, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return false;
    }

    DWORD slash = length;
    while (slash > 0) {
        --slash;
        if (path[slash] == L'\\' || path[slash] == L'/') {
            break;
        }
    }
    if (slash == 0) {
        return false;
    }

    constexpr wchar_t kLogName[] = L"saa-patcher.log";
    constexpr DWORD kLogNameLength = static_cast<DWORD>(sizeof(kLogName) / sizeof(kLogName[0]));
    if (slash + 1 + kLogNameLength > MAX_PATH) {
        return false;
    }

    for (DWORD index = 0; index < kLogNameLength; ++index) {
        path[slash + 1 + index] = kLogName[index];
    }
    return true;
}

}  // namespace

void SetLogModule(HMODULE module) {
    g_log_module = module;
}

void Log(const char* format, ...) {
    char detail[768] = {};
    va_list arguments;
    va_start(arguments, format);
    const int detail_length = std::vsnprintf(detail, sizeof(detail), format, arguments);
    va_end(arguments);
    if (detail_length < 0) {
        detail[0] = '\0';
    }

    SYSTEMTIME now = {};
    GetLocalTime(&now);

    char line[1024] = {};
    const int line_length = std::snprintf(
        line,
        sizeof(line),
        "[%04u-%02u-%02u %02u:%02u:%02u.%03u][pid %lu] %s\r\n",
        static_cast<unsigned int>(now.wYear),
        static_cast<unsigned int>(now.wMonth),
        static_cast<unsigned int>(now.wDay),
        static_cast<unsigned int>(now.wHour),
        static_cast<unsigned int>(now.wMinute),
        static_cast<unsigned int>(now.wSecond),
        static_cast<unsigned int>(now.wMilliseconds),
        static_cast<unsigned long>(GetCurrentProcessId()),
        detail);

    if (line_length > 0) {
        OutputDebugStringA(line);
    }

    wchar_t path[MAX_PATH] = {};
    if (!GetLogPath(path) || line_length <= 0) {
        return;
    }

    HANDLE file = CreateFileW(
        path,
        FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }

    const DWORD bytes_to_write = static_cast<DWORD>(
        line_length < static_cast<int>(sizeof(line)) ? line_length : sizeof(line) - 1);
    DWORD written = 0;
    WriteFile(file, line, bytes_to_write, &written, nullptr);
    CloseHandle(file);
}

}  // namespace saa
