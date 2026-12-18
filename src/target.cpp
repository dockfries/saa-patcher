#include "target.h"

#include <cstring>
#include <limits>

namespace saa {
namespace {

// This is the code at the archive decision in SA-MP's CreateFileA detour.
// The first byte is "je +0x66": the archive index (EAX) was just compared
// with 0xFFFFFFFF. The branch target is the real CreateFileA path; falling
// through creates SAMP's archive-backed handle for the requested path.
//
// The bytes were checked against these x86 clients:
//   0.3.7-R1, 0.3.7-R2, 0.3.7-R3, 0.3.7-R3-1,
//   0.3.7-R4, 0.3.7-R5, and 0.3.DL-R1.
// Keep this as a full instruction window rather than matching a short opcode
// sequence: a unique match is required before any byte is changed.
constexpr std::uint8_t kSiteOriginal[] = {
    0x74, 0x66, 0x50, 0xE8, 0x6C, 0xFA, 0xFF, 0xFF,
    0x56, 0x8B, 0xF8, 0xE8, 0x04, 0xFE, 0xFF, 0xFF,
    0x83, 0xC4, 0x08, 0x8D, 0x54, 0x24, 0x1C, 0x8A,
    0x08, 0x40, 0x88, 0x0A, 0x42, 0x84, 0xC9, 0x75,
};

constexpr std::uint8_t kSitePatched[] = {
    0xEB, 0x66, 0x50, 0xE8, 0x6C, 0xFA, 0xFF, 0xFF,
    0x56, 0x8B, 0xF8, 0xE8, 0x04, 0xFE, 0xFF, 0xFF,
    0x83, 0xC4, 0x08, 0x8D, 0x54, 0x24, 0x1C, 0x8A,
    0x08, 0x40, 0x88, 0x0A, 0x42, 0x84, 0xC9, 0x75,
};

struct MatchCounts {
    unsigned int original = 0;
    unsigned int patched = 0;
    std::uint8_t* original_site = nullptr;
    std::uint8_t* patched_site = nullptr;
};

bool RangeIsReadable(const std::uint8_t* address, std::size_t length) {
    if (length == 0) {
        return true;
    }

    std::uintptr_t cursor = reinterpret_cast<std::uintptr_t>(address);
    const std::uintptr_t end = cursor + length;
    if (end < cursor) {
        return false;
    }

    while (cursor < end) {
        MEMORY_BASIC_INFORMATION info = {};
        if (VirtualQuery(reinterpret_cast<const void*>(cursor), &info, sizeof(info)) != sizeof(info)) {
            return false;
        }
        if (info.State != MEM_COMMIT || (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) {
            return false;
        }

        const DWORD base_protection = info.Protect & 0xFF;
        if (base_protection == PAGE_NOACCESS || base_protection == PAGE_EXECUTE) {
            return false;
        }

        const std::uintptr_t region_end =
            reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize;
        if (region_end <= cursor) {
            return false;
        }
        cursor = region_end;
    }

    return true;
}

void CountMatches(const std::uint8_t* begin, const std::uint8_t* end, MatchCounts& counts) {
    constexpr std::size_t kSignatureSize = sizeof(kSiteOriginal);
    if (end < begin || static_cast<std::size_t>(end - begin) < kSignatureSize) {
        return;
    }

    const std::uint8_t* last = end - kSignatureSize;
    for (const std::uint8_t* cursor = begin; cursor <= last; ++cursor) {
        if (cursor[0] == kSiteOriginal[0] &&
            std::memcmp(cursor, kSiteOriginal, kSignatureSize) == 0) {
            ++counts.original;
            counts.original_site = const_cast<std::uint8_t*>(cursor);
        } else if (cursor[0] == kSitePatched[0] &&
                   std::memcmp(cursor, kSitePatched, kSignatureSize) == 0) {
            ++counts.patched;
            counts.patched_site = const_cast<std::uint8_t*>(cursor);
        }
    }
}

}  // namespace

SiteState FindPatchSite(HMODULE samp_module, std::uint8_t** site) {
    if (site != nullptr) {
        *site = nullptr;
    }
    if (samp_module == nullptr) {
        return SiteState::NotFound;
    }

    const auto* base = reinterpret_cast<const std::uint8_t*>(samp_module);
    if (!RangeIsReadable(base, sizeof(IMAGE_DOS_HEADER))) {
        return SiteState::NotFound;
    }

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return SiteState::NotFound;
    }

    const std::uint32_t pe_offset = static_cast<std::uint32_t>(dos->e_lfanew);
    if (pe_offset < sizeof(IMAGE_DOS_HEADER) || pe_offset > 0x100000) {
        return SiteState::NotFound;
    }
    if (!RangeIsReadable(base + pe_offset, sizeof(IMAGE_NT_HEADERS32))) {
        return SiteState::NotFound;
    }

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + pe_offset);
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) {
        return SiteState::NotFound;
    }

    const std::uint16_t section_count = nt->FileHeader.NumberOfSections;
    if (section_count == 0 || section_count > 96) {
        return SiteState::NotFound;
    }
    if (nt->FileHeader.SizeOfOptionalHeader < sizeof(IMAGE_OPTIONAL_HEADER32)) {
        return SiteState::NotFound;
    }

    const std::size_t section_table_offset =
        static_cast<std::size_t>(pe_offset) + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) +
        nt->FileHeader.SizeOfOptionalHeader;
    const std::size_t section_table_size =
        static_cast<std::size_t>(section_count) * sizeof(IMAGE_SECTION_HEADER);
    if (section_table_offset > nt->OptionalHeader.SizeOfHeaders ||
        section_table_size > nt->OptionalHeader.SizeOfHeaders - section_table_offset) {
        return SiteState::NotFound;
    }
    if (!RangeIsReadable(base + section_table_offset, section_table_size)) {
        return SiteState::NotFound;
    }

    const auto* sections =
        reinterpret_cast<const IMAGE_SECTION_HEADER*>(base + section_table_offset);
    const std::uint32_t image_size = nt->OptionalHeader.SizeOfImage;
    MatchCounts counts = {};

    for (std::uint16_t index = 0; index < section_count; ++index) {
        const IMAGE_SECTION_HEADER& section = sections[index];
        if ((section.Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0) {
            continue;
        }
        if (section.VirtualAddress >= image_size) {
            continue;
        }

        std::uint64_t span = section.Misc.VirtualSize;
        if (span == 0) {
            span = section.SizeOfRawData;
        }
        const std::uint64_t available =
            static_cast<std::uint64_t>(image_size) - section.VirtualAddress;
        if (span > available) {
            span = available;
        }
        if (span > std::numeric_limits<std::size_t>::max()) {
            continue;
        }

        const std::uint8_t* section_begin = base + section.VirtualAddress;
        const std::size_t section_length = static_cast<std::size_t>(span);
        if (!RangeIsReadable(section_begin, section_length)) {
            continue;
        }
        CountMatches(section_begin, section_begin + section_length, counts);
    }

    if (counts.original == 1 && counts.patched == 0) {
        if (site != nullptr) {
            *site = counts.original_site;
        }
        return SiteState::Original;
    }
    if (counts.original == 0 && counts.patched == 1) {
        if (site != nullptr) {
            *site = counts.patched_site;
        }
        return SiteState::AlreadyPatched;
    }
    if (counts.original == 0 && counts.patched == 0) {
        return SiteState::NotFound;
    }
    return SiteState::Ambiguous;
}

bool EnablePatch(std::uint8_t* site) {
    if (site == nullptr || *site != 0x74) {
        return false;
    }

    DWORD old_protection = 0;
    if (!VirtualProtect(site, 1, PAGE_EXECUTE_READWRITE, &old_protection)) {
        return false;
    }

    *site = 0xEB;
    FlushInstructionCache(GetCurrentProcess(), site, 1);

    DWORD ignored = 0;
    VirtualProtect(site, 1, old_protection, &ignored);
    return *site == 0xEB;
}

bool FindArchiveGlobalAddress(
    HMODULE samp_module,
    std::uint8_t* decision_site,
    std::uintptr_t* global_address) {
    if (global_address != nullptr) {
        *global_address = 0;
    }
    if (samp_module == nullptr || decision_site == nullptr || global_address == nullptr) {
        return false;
    }

    const std::uint8_t* prefix = decision_site - 16;
    if (!RangeIsReadable(prefix, 16)) {
        return false;
    }

    // mov ecx, [g_pArchive]; add esp, 4; push eax; call [edi+0Ch];
    // cmp eax, -1; je +0x66. The site parameter points at the final 74 66.
    constexpr std::uint8_t kBeforeBranch[] = {
        0x8B, 0x0D, 0x00, 0x00, 0x00, 0x00, 0x83, 0xC4,
        0x04, 0x50, 0xFF, 0x57, 0x0C, 0x83, 0xF8, 0xFF,
    };
    for (std::size_t index = 0; index < sizeof(kBeforeBranch); ++index) {
        if (index >= 2 && index < 6) {
            continue;
        }
        if (prefix[index] != kBeforeBranch[index]) {
            return false;
        }
    }

    std::uint32_t address = 0;
    std::memcpy(&address, prefix + 2, sizeof(address));
    if (address == 0 ||
        !RangeIsReadable(reinterpret_cast<const std::uint8_t*>(address), sizeof(void*))) {
        return false;
    }
    *global_address = static_cast<std::uintptr_t>(address);
    return true;
}

bool DisablePatch(std::uint8_t* site) {
    if (site == nullptr || *site != 0xEB) {
        return false;
    }

    DWORD old_protection = 0;
    if (!VirtualProtect(site, 1, PAGE_EXECUTE_READWRITE, &old_protection)) {
        return false;
    }

    *site = 0x74;
    FlushInstructionCache(GetCurrentProcess(), site, 1);

    DWORD ignored = 0;
    VirtualProtect(site, 1, old_protection, &ignored);
    return *site == 0x74;
}

}  // namespace saa
