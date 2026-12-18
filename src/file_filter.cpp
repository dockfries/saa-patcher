#include "file_filter.h"

#include <cstring>

#include "policy.h"

namespace saa {
namespace {

using GetFileIndexCharFn = DWORD(__thiscall*)(void*, char*);

GetFileIndexCharFn g_original_get_file_index = nullptr;
void* g_proxy_vtable[16] = {};
bool g_installed = false;

DWORD __fastcall HookGetFileIndex(void* archive, void* /*unused*/, char* filename) {
    if (filename != nullptr && ShouldBypassSaa(filename)) {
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
