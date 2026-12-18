#include <windows.h>

#include <cstdint>

#include "diagnostics.h"
#include "file_filter.h"
#include "policy.h"
#include "target.h"

namespace {

HMODULE g_self_module = nullptr;

DWORD WINAPI WorkerProc(void*) {
    saa::Log("SaaPatcher: ASI loaded; waiting for samp.dll");
    const saa::FilePolicySummary policy = saa::LoadFilePolicy(g_self_module);
    saa::Log(
        "SaaPatcher.ini %s: %d of %d filenames bypass samp.saa, the rest stay on SAA",
        policy.ini_created ? "created with defaults" : "loaded",
        policy.bypass_count,
        policy.total_count);

    for (;;) {
        HMODULE samp = GetModuleHandleW(L"samp.dll");
        if (samp != nullptr) {
            std::uint8_t* site = nullptr;
            const saa::SiteState state = saa::FindPatchSite(samp, &site);

            if (state == saa::SiteState::Original) {
                std::uintptr_t global_address = 0;
                if (!saa::FindArchiveGlobalAddress(samp, site, &global_address)) {
                    saa::Log(
                        "samp.dll loaded, but the g_pArchive reference before the "
                        "archive branch was not recognized; no filter installed");
                    return 0;
                }

                // samp.dll's own initialization allocates CArchiveFS after the
                // module becomes visible to GetModuleHandleW. Install the
                // per-file filter once that object exists.
                for (int attempt = 0; attempt < 3000; ++attempt) {
                    const auto result = saa::InstallArchiveFileFilter(samp, global_address);
                    if (result == saa::FilterInstallResult::Installed) {
                        const auto rva = static_cast<unsigned long>(
                            reinterpret_cast<std::uintptr_t>(site) -
                            reinterpret_cast<std::uintptr_t>(samp));
                        saa::Log(
                            "samp.dll+0x%04lX: per-file archive filter installed; "
                            "%d of %d filenames bypass SAA, remainder still read SAA",
                            rva,
                            policy.bypass_count,
                            policy.total_count);
                        return 0;
                    }
                    if (result == saa::FilterInstallResult::Failed) {
                        saa::Log(
                            "samp.dll loaded, but installing the per-file archive "
                            "filter failed; no filenames were changed");
                        return 0;
                    }
                    if (GetModuleHandleW(L"samp.dll") != samp) {
                        saa::Log("samp.dll unloaded while waiting for CArchiveFS; no filter installed");
                        return 0;
                    }
                    Sleep(10);
                }
                saa::Log("timed out waiting for samp.dll's CArchiveFS; no filter installed");
                return 0;
            } else if (state == saa::SiteState::AlreadyPatched) {
                saa::Log(
                    "samp.dll already has the global 0xEB branch bypass; "
                    "this prevents per-file SAA fallback, so SaaPatcher left it unchanged");
            } else if (state == saa::SiteState::Ambiguous) {
                saa::Log("samp.dll signature matched more than once; refusing to patch");
            } else {
                saa::Log("samp.dll loaded, but no compatible archive-branch signature was found; left untouched");
            }
            return 0;
        }

        Sleep(50);
    }
}

}  // namespace

extern "C" BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        g_self_module = module;
        saa::SetLogModule(module);

        // The worker calls loader APIs (GetModuleHandleW). Waiting for it from
        // DllMain could deadlock on the loader lock if an ASI loader tried to
        // unload us while we were still waiting for samp.dll. Pin the plugin
        // for the life of the game process instead; the one-byte change is
        // memory-only and disappears when the process exits.
        HMODULE pinned = nullptr;
        if (!GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                reinterpret_cast<LPCWSTR>(&DllMain),
                &pinned)) {
            return FALSE;
        }

        HANDLE worker = CreateThread(nullptr, 0, WorkerProc, nullptr, 0, nullptr);
        if (worker != nullptr) {
            CloseHandle(worker);
        }
    }
    return TRUE;
}
