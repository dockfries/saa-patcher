#include "file_filter.h"

#include <cstring>

#include "policy.h"

namespace saa {
namespace {

using GetFileIndexCharFn = DWORD(__thiscall*)(void*, char*);

GetFileIndexCharFn g_original_get_file_index = nullptr;
void* g_proxy_vtable[16] = {};
bool g_installed = false;
std::uint8_t* g_samp_base = nullptr;
std::uintptr_t g_integrity_global_rva = 0;
std::size_t g_integrity_counter_offset = 0;

bool IsIntegrityCheckedName(const char* filename) {
    if (filename == nullptr) return false;
    const char* base = filename;
    for (const char* p = filename; *p != '\0'; ++p) {
        if (*p == '\\' || *p == '/') base = p + 1;
    }
    return _stricmp(base, "handling.cfg") == 0 ||
           _stricmp(base, "melee.dat") == 0 ||
           _stricmp(base, "weapon.dat") == 0;
}

DWORD __fastcall HookGetFileIndex(void* archive, void* /*unused*/, char* filename) {
    if (filename != nullptr && ShouldBypassSaa(filename)) {
        // SAMP's archive branch hashes these filenames and, on a match against its
        // expected digest, increments the CGame integrity counter. Bypassing the
        // branch skips that increment, leaving the counter below the original
        // value of 3 (in R1/R2 this also gates the input-lockout trigger).
        // Recreate the increment here for every supported client layout.
        if (g_samp_base != nullptr && g_integrity_global_rva != 0 && IsIntegrityCheckedName(filename)) {
            auto** cg_slot = reinterpret_cast<void**>(g_samp_base + g_integrity_global_rva);
            if (cg_slot != nullptr && *cg_slot != nullptr) {
                auto* counter = reinterpret_cast<unsigned long*>(
                    reinterpret_cast<std::uint8_t*>(*cg_slot) + g_integrity_counter_offset);
                ++*counter;
            }
        }
        return 0xFFFFFFFFu;
    }
    return g_original_get_file_index(archive, filename);
}

void* GetSlot(const void* base, std::size_t offset) {
    return *reinterpret_cast<void* const*>(reinterpret_cast<const std::uint8_t*>(base) + offset);
}

bool Readable(const void* address, std::size_t size) {
    MEMORY_BASIC_INFORMATION info = {};
    if (VirtualQuery(address, &info, sizeof(info)) != sizeof(info)) {
        return false;
    }
    const std::uintptr_t begin = reinterpret_cast<std::uintptr_t>(address);
    const std::uintptr_t region =
        reinterpret_cast<std::uintptr_t>(info.BaseAddress);
    return info.State == MEM_COMMIT &&
           (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0 &&
           begin >= region &&
           begin + size >= begin &&
           begin + size <= region + info.RegionSize;
}

}  // namespace

FilterInstallResult InstallArchiveFileFilter(HMODULE samp_module, std::uintptr_t global_address) {
    if (g_installed) {
        return FilterInstallResult::Installed;
    }
    if (samp_module == nullptr || global_address == 0 || !Readable(reinterpret_cast<void*>(global_address), sizeof(void*))) {
        return FilterInstallResult::Failed;
    }
    g_samp_base = reinterpret_cast<std::uint8_t*>(samp_module);
    {
        const auto e_lfanew = *reinterpret_cast<const std::uint32_t*>(g_samp_base + 0x3C);
        const auto entry_point = *reinterpret_cast<const std::uint32_t*>(g_samp_base + e_lfanew + 0x28);
        switch (entry_point) {
            case 0x31DF13u:  // 0.3.7-R1
                g_integrity_global_rva = 0x21A10C;
                g_integrity_counter_offset = 0x61;
                break;
            case 0x3195DDu:  // 0.3.7-R2
                g_integrity_global_rva = 0x21A114;
                g_integrity_counter_offset = 0x55;
                break;
            case 0xCC490u:   // 0.3.7-R3
            case 0xCC4D0u:   // 0.3.7-R3-1
                g_integrity_global_rva = 0x26E8F4;
                g_integrity_counter_offset = 0x55;
                break;
            case 0xCBCB0u:   // 0.3.7-R4
                g_integrity_global_rva = 0x26EA24;
                g_integrity_counter_offset = 0x55;
                break;
            case 0xCBC90u:   // 0.3.7-R5
                g_integrity_global_rva = 0x26EBAC;
                g_integrity_counter_offset = 0x55;
                break;
            case 0xFDB60u:   // 0.3.DL
                g_integrity_global_rva = 0x2ACA3C;
                g_integrity_counter_offset = 0x55;
                break;
            default:
                g_integrity_global_rva = 0;
                g_integrity_counter_offset = 0;
                break;
        }
    }

    void* archive = *reinterpret_cast<void**>(global_address);
    if (archive == nullptr) {
        return FilterInstallResult::WaitForArchive;
    }
    if (!Readable(archive, sizeof(void*))) {
        return FilterInstallResult::Failed;
    }

    void** original_vtable = *reinterpret_cast<void***>(archive);
    if (original_vtable == nullptr || !Readable(original_vtable, sizeof(g_proxy_vtable))) {
        return FilterInstallResult::Failed;
    }

    // CArchiveFS inherits CFileSystem's virtual GetFileIndex(char*) slot at
    // offset 0x0C. Arch_CreateFileA calls it through [vtable+0C].
    void* original = GetSlot(original_vtable, 0x0C);
    if (original == nullptr) {
        return FilterInstallResult::Failed;
    }
    if (original == reinterpret_cast<void*>(&HookGetFileIndex)) {
        g_installed = true;
        return FilterInstallResult::Installed;
    }

    g_original_get_file_index = reinterpret_cast<GetFileIndexCharFn>(original);
    std::memcpy(g_proxy_vtable, original_vtable, sizeof(g_proxy_vtable));
    g_proxy_vtable[3] = reinterpret_cast<void*>(&HookGetFileIndex);

    DWORD old_protection = 0;
    if (!VirtualProtect(archive, sizeof(void*), PAGE_READWRITE, &old_protection)) {
        return FilterInstallResult::Failed;
    }
    *reinterpret_cast<void***>(archive) = g_proxy_vtable;
    FlushInstructionCache(GetCurrentProcess(), archive, sizeof(void*));
    DWORD ignored = 0;
    VirtualProtect(archive, sizeof(void*), old_protection, &ignored);

    g_installed = true;
    return FilterInstallResult::Installed;
}

}  // namespace saa
