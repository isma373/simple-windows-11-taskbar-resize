#pragma once

#include <bcrypt.h>
#include <wincrypt.h>
#include <wrl/wrappers/corewrappers.h>

#include <array>

namespace {
constexpr wchar_t taskbarModuleName[] = L"Taskbar.View.dll";

// Match the taskbar implementation independently of the Windows build number.
constexpr std::array<BYTE, 32> qualifiedTaskbarHash{
    0x3f, 0x10, 0x6b, 0x59, 0x25, 0x3f, 0x31, 0x44,
    0xc0, 0x7c, 0x9c, 0xbd, 0x7a, 0x17, 0xd7, 0x0a,
    0xec, 0x81, 0xcb, 0x12, 0xb1, 0x55, 0xbd, 0x2b,
    0x7b, 0x53, 0xfa, 0xd4, 0x34, 0xfa, 0x65, 0xcc
};

bool MatchesQualifiedTaskbarFile(const wchar_t* path) noexcept {
    using namespace Microsoft::WRL::Wrappers;
    FileHandle file(CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file.IsValid()) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.Get(), &size) || size.QuadPart <= 0 ||
        size.QuadPart > MAXDWORD) return false;

    HandleT<HandleTraits::HANDLENullTraits> mapping(
        CreateFileMappingW(file.Get(), nullptr, PAGE_READONLY, 0, 0, nullptr));
    if (!mapping.IsValid()) return false;
    const auto* bytes = static_cast<const BYTE*>(MapViewOfFile(mapping.Get(), FILE_MAP_READ, 0, 0, 0));
    if (!bytes) return false;
    std::array<BYTE, qualifiedTaskbarHash.size()> hash{};
    DWORD hashSize = static_cast<DWORD>(hash.size());
    const bool hashed = CryptHashCertificate2(BCRYPT_SHA256_ALGORITHM, 0, nullptr, bytes,
        static_cast<DWORD>(size.QuadPart), hash.data(), &hashSize);
    UnmapViewOfFile(bytes);
    return hashed && hashSize == hash.size() && hash == qualifiedTaskbarHash;
}
}
