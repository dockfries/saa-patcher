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
int g_integrity_mode = 0;  // 1 = R1, 2 = R2, 0 = other/unknown (do not touch)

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
        // SAMP R1's archive branch would have hashed this filename and, on a match
        // against its expected digest, incremented CGame+0x61. Bypassing the branch
        // skips that increment; with the count below 3 SAMP punishes the next shot
        // via its VM (input patches rewritten to NOP). Recreate the increment here.
        if (g_samp_base != nullptr && g_integrity_mode != 0 && IsIntegrityCheckedName(filename)) {
            const std::uintptr_t g_rva = g_integrity_mode == 2 ? 0x21A114u : 0x21A10Cu;
            const std::size_t counter_offset = g_integrity_mode == 2 ? 0x55u : 0x61u;
            auto** cg_slot = reinterpret_cast<void**>(g_samp_base + g_rva);
            if (cg_slot != nullptr && *cg_slot != nullptr) {
                auto* counter = reinterpret_cast<unsigned long*>(
                    reinterpret_cast<std::uint8_t*>(*cg_slot) + counter_offset);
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
        const auto size_of_image = *reinterpret_cast<const std::uint32_t*>(g_samp_base + e_lfanew + 0x50);
        g_integrity_mode = size_of_image == 0x330000u ? 1 : (size_of_image == 0x335000u ? 2 : 0);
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
