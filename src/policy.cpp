#include "policy.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

#include "diagnostics.h"

namespace saa {
namespace {

struct FileEntry {
    const char* name;
    bool bypass_default;
};

// Keep this list in sync with the 26 filename-addressable entries documented
// in docs/saa-reference.md. The first ten are identical to stock GTA:SA in the
// tested samp.saa, so bypassing them is safe and lets ModLoader replacements
// work. The last sixteen differ from stock GTA:SA and stay on SAA by default.
constexpr FileEntry kEntries[] = {
    {"melee.dat", true},
    {"carmods.dat", true},
    {"handling.cfg", true},
    {"object.dat", true},
    {"weapon.dat", true},
    {"surface.dat", true},
    {"timecyc.dat", true},
    {"vehicles.ide", true},
    {"ped.dat", true},
    {"shopping.dat", true},
    {"stream.ini", false},
    {"tracks2.dat", false},
    {"tracks4.dat", false},
    {"vehicle.txd", false},
    {"props.ide", false},
    {"LAn2.ide", false},
    {"script.img", false},
    {"peds.ide", false},
    {"default.ide", false},
    {"LAxref.ide", false},
    {"loadscs.txd", false},
    {"ar_stats.dat", false},
    {"default.dat", false},
    {"LAw2.ide", false},
    {"main.scm", false},
    {"gta.dat", false},
};

constexpr std::size_t kEntryCount = sizeof(kEntries) / sizeof(kEntries[0]);

bool g_bypass[kEntryCount] = {};

bool BuildIniPath(HMODULE module, wchar_t path[MAX_PATH]) {
    if (module == nullptr) {
        return false;
    }
    const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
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
    constexpr wchar_t kName[] = L"SaaPatcher.ini";
    constexpr DWORD kNameLength = static_cast<DWORD>(sizeof(kName) / sizeof(kName[0]));
    if (slash + 1 + kNameLength > MAX_PATH) {
        return false;
    }
    for (DWORD i = 0; i < kNameLength; ++i) {
        path[slash + 1 + i] = kName[i];
    }
    return true;
}

bool IsAsciiSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

void AppendDefaultIni(std::string& text) {
    text +=
        "; SaaPatcher.ini\r\n"
        "; 1 = skip samp.saa for this filename; read disk / ModLoader instead.\r\n"
        "; 0 = keep reading this filename from samp.saa.\r\n"
        "; Case-insensitive base filename. Restart the game after editing.\r\n"
        "[Files]\r\n"
        "; These 10 entries match stock single-player GTA:SA in the reference archive: bypass SAA.\r\n";
    for (std::size_t i = 0; i < kEntryCount; ++i) {
        if (!kEntries[i].bypass_default) {
            continue;
        }
        text += kEntries[i].name;
        text += "=1\r\n";
    }
    text += "; These 16 entries differ from stock single-player GTA:SA: keep using samp.saa.\r\n";
    for (std::size_t i = 0; i < kEntryCount; ++i) {
        if (kEntries[i].bypass_default) {
            continue;
        }
        text += kEntries[i].name;
        text += "=0\r\n";
    }
}

bool WriteNewIni(const wchar_t* path, const std::string& text) {
    HANDLE file = CreateFileW(
        path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const BOOL ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(file);
    return ok && written == text.size();
}

char FoldAscii(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool EqualsFold(const char* lhs, std::size_t lhs_length, const char* rhs) {
    std::size_t i = 0;
    for (; i < lhs_length && rhs[i] != '\0'; ++i) {
        if (FoldAscii(lhs[i]) != FoldAscii(rhs[i])) {
            return false;
        }
    }
    return i == lhs_length && rhs[i] == '\0';
}

}  // namespace

FilePolicySummary LoadFilePolicy(HMODULE self_module) {
    FilePolicySummary summary = {};
    summary.total_count = static_cast<int>(kEntryCount);

    wchar_t ini_path[MAX_PATH] = {};
    const bool have_path = BuildIniPath(self_module, ini_path);
    if (have_path) {
        const DWORD attributes = GetFileAttributesW(ini_path);
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            std::string text;
            AppendDefaultIni(text);
            summary.ini_created = WriteNewIni(ini_path, text);
        }
    }

    for (std::size_t i = 0; i < kEntryCount; ++i) {
        int value = kEntries[i].bypass_default ? 1 : 0;
        if (have_path) {
            wchar_t key[64] = {};
            if (MultiByteToWideChar(CP_UTF8, 0, kEntries[i].name, -1, key, 64) > 0) {
                value = GetPrivateProfileIntW(L"Files", key, value, ini_path);
            }
        }
        g_bypass[i] = value != 0;
        if (g_bypass[i]) {
            ++summary.bypass_count;
        }
    }
    return summary;
}

bool ShouldBypassSaa(const char* filename) {
    if (filename == nullptr || *filename == '\0') {
        return false;
    }
    const char* base = filename;
    for (const char* p = filename; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    std::size_t length = std::strlen(base);
    if (length > 0 && base[length - 1] == ' ') {
        --length;
    }
    if (length == 0 || length >= MAX_PATH) {
        return false;
    }
    for (std::size_t i = 0; i < kEntryCount; ++i) {
        if (g_bypass[i] && EqualsFold(base, length, kEntries[i].name)) {
            return true;
        }
    }
    return false;
}

}  // namespace saa
