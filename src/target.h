#pragma once

#include <windows.h>

#include <cstdint>

namespace saa {

enum class SiteState {
    NotFound,
    Ambiguous,
    Original,
    AlreadyPatched,
};

// Finds the SA-MP CreateFileA hook's archive-vs-filesystem decision.
// On Original or AlreadyPatched, *site points at the conditional jump opcode.
SiteState FindPatchSite(HMODULE samp_module, std::uint8_t** site);

// Reads the relocated g_pArchive pointer load immediately before the decision
// branch. Returns the address of that global pointer (not the archive object).
bool FindArchiveGlobalAddress(
    HMODULE samp_module,
    std::uint8_t* decision_site,
    std::uintptr_t* global_address);

// Changes the original "je +0x66" (0x74) into "jmp +0x66" (0xEB).
bool EnablePatch(std::uint8_t* site);

// Restores "jmp +0x66" to the original "je +0x66".
bool DisablePatch(std::uint8_t* site);

}  // namespace saa
