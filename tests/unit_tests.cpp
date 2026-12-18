#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "target.h"

namespace {

int g_failures = 0;

#define CHECK(expression)                                                        \
    do {                                                                         \
        if (!(expression)) {                                                     \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, \
                         #expression);                                            \
            ++g_failures;                                                        \
        }                                                                        \
    } while (false)

constexpr std::uint8_t kSignature[] = {
    0x74, 0x66, 0x50, 0xE8, 0x6C, 0xFA, 0xFF, 0xFF,
    0x56, 0x8B, 0xF8, 0xE8, 0x04, 0xFE, 0xFF, 0xFF,
    0x83, 0xC4, 0x08, 0x8D, 0x54, 0x24, 0x1C, 0x8A,
    0x08, 0x40, 0x88, 0x0A, 0x42, 0x84, 0xC9, 0x75,
};

constexpr std::size_t kImageSize = 0x4000;
constexpr std::size_t kCodeOffset = 0x1020;

std::uint8_t* AllocateFakeImage() {
    auto* image = static_cast<std::uint8_t*>(
        VirtualAlloc(nullptr, kImageSize, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (image == nullptr) {
        return nullptr;
    }
    std::memset(image, 0, kImageSize);

    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(image);
    dos->e_magic = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x80;

    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(image + dos->e_lfanew);
    nt->Signature = IMAGE_NT_SIGNATURE;
    nt->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    nt->FileHeader.NumberOfSections = 1;
    nt->FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER32);
    nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    nt->OptionalHeader.SizeOfHeaders = 0x400;
    nt->OptionalHeader.SizeOfImage = kImageSize;

    auto* section = reinterpret_cast<IMAGE_SECTION_HEADER*>(
        image + dos->e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) +
        sizeof(IMAGE_OPTIONAL_HEADER32));
    std::memcpy(section->Name, ".text", 5);
    section->Misc.VirtualSize = 0x300;
    section->VirtualAddress = 0x1000;
    section->SizeOfRawData = 0x300;
    section->Characteristics = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ;
    return image;
}

void TestOriginalAndRoundTrip() {
    std::uint8_t* image = AllocateFakeImage();
    CHECK(image != nullptr);
    if (image == nullptr) {
        return;
    }
    std::memcpy(image + kCodeOffset, kSignature, sizeof(kSignature));

    std::uint8_t* site = nullptr;
    CHECK(saa::FindPatchSite(reinterpret_cast<HMODULE>(image), &site) == saa::SiteState::Original);
    CHECK(site == image + kCodeOffset);
    CHECK(*site == 0x74);

    CHECK(saa::EnablePatch(site));
    CHECK(*site == 0xEB);
    CHECK(saa::FindPatchSite(reinterpret_cast<HMODULE>(image), &site) ==
          saa::SiteState::AlreadyPatched);
    CHECK(site == image + kCodeOffset);

    CHECK(saa::DisablePatch(site));
    CHECK(*site == 0x74);
    CHECK(saa::FindPatchSite(reinterpret_cast<HMODULE>(image), &site) == saa::SiteState::Original);

    VirtualFree(image, 0, MEM_RELEASE);
}

void TestAmbiguousMatchIsRejected() {
    std::uint8_t* image = AllocateFakeImage();
    CHECK(image != nullptr);
    if (image == nullptr) {
        return;
    }
    std::memcpy(image + kCodeOffset, kSignature, sizeof(kSignature));
    std::memcpy(image + kCodeOffset + 0x100, kSignature, sizeof(kSignature));

    std::uint8_t* site = reinterpret_cast<std::uint8_t*>(0x1234);
    CHECK(saa::FindPatchSite(reinterpret_cast<HMODULE>(image), &site) == saa::SiteState::Ambiguous);
    CHECK(site == nullptr);
    CHECK(*reinterpret_cast<std::uint8_t*>(image + kCodeOffset) == 0x74);

    VirtualFree(image, 0, MEM_RELEASE);
}

void TestNonExecutableMatchIsIgnored() {
    std::uint8_t* image = AllocateFakeImage();
    CHECK(image != nullptr);
    if (image == nullptr) {
        return;
    }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    auto* section = reinterpret_cast<IMAGE_SECTION_HEADER*>(
        image + dos->e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) +
        sizeof(IMAGE_OPTIONAL_HEADER32));
    section->Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ;
    std::memcpy(image + kCodeOffset, kSignature, sizeof(kSignature));

    std::uint8_t* site = nullptr;
    CHECK(saa::FindPatchSite(reinterpret_cast<HMODULE>(image), &site) == saa::SiteState::NotFound);
    CHECK(site == nullptr);

    VirtualFree(image, 0, MEM_RELEASE);
}

void TestBadHeadersAreRejected() {
    std::uint8_t* image = AllocateFakeImage();
    CHECK(image != nullptr);
    if (image == nullptr) {
        return;
    }
    std::memcpy(image + kCodeOffset, kSignature, sizeof(kSignature));
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(image);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(image + dos->e_lfanew);

    nt->FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
    std::uint8_t* site = nullptr;
    CHECK(saa::FindPatchSite(reinterpret_cast<HMODULE>(image), &site) == saa::SiteState::NotFound);
    nt->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;

    nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    CHECK(saa::FindPatchSite(reinterpret_cast<HMODULE>(image), &site) == saa::SiteState::NotFound);
    nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;

    dos->e_lfanew = static_cast<LONG>(kImageSize + 0x1000);
    CHECK(saa::FindPatchSite(reinterpret_cast<HMODULE>(image), &site) == saa::SiteState::NotFound);

    VirtualFree(image, 0, MEM_RELEASE);

    CHECK(saa::FindPatchSite(nullptr, &site) == saa::SiteState::NotFound);
    CHECK(site == nullptr);
    CHECK(!saa::EnablePatch(nullptr));
    CHECK(!saa::DisablePatch(nullptr));
}

}  // namespace

int main() {
    TestOriginalAndRoundTrip();
    TestAmbiguousMatchIsRejected();
    TestNonExecutableMatchIsIgnored();
    TestBadHeadersAreRejected();

    if (g_failures != 0) {
        std::fprintf(stderr, "%d unit test check(s) failed.\n", g_failures);
        return 1;
    }
    std::puts("All SaaPatcher unit checks passed.");
    return 0;
}
