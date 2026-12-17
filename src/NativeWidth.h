#pragma once

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace {
constexpr BYTE labeledWidthLoad[]{
    0xf2, 0x0f, 0x10, 0x05, 0x0b, 0x6c, 0x5e, 0x00,
    0xf2, 0x0f, 0x11, 0x45, 0xb0, 0xe8, 0xa1, 0x2e, 0x42, 0x00
};

volatile LONG64* FindQualifiedWidth(HMODULE module) noexcept {
    const auto* base = reinterpret_cast<const BYTE*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) ||
        dos->e_lfanew > 4096 - static_cast<LONG>(sizeof(IMAGE_NT_HEADERS64))) return nullptr;
    const auto* headers = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (headers->Signature != IMAGE_NT_SIGNATURE ||
        headers->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        headers->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return nullptr;

    const auto* sections = IMAGE_FIRST_SECTION(headers);
    const IMAGE_SECTION_HEADER* code = nullptr;
    const IMAGE_SECTION_HEADER* data = nullptr;
    for (WORD index = 0; index < headers->FileHeader.NumberOfSections; ++index) {
        const auto& section = sections[index];
        if (std::memcmp(section.Name, ".text\0\0", 8) == 0) code = &section;
        if (std::memcmp(section.Name, ".rdata\0", 8) == 0) data = &section;
    }
    if (!code || !data || !(code->Characteristics & IMAGE_SCN_MEM_EXECUTE) ||
        (data->Characteristics & (IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_WRITE))) return nullptr;

    const auto* first = base + code->VirtualAddress;
    const auto* last = first + code->Misc.VirtualSize;
    const auto* load = std::search(first, last, std::begin(labeledWidthLoad), std::end(labeledWidthLoad));
    if (load == last || std::search(load + 1, last, std::begin(labeledWidthLoad),
                                  std::end(labeledWidthLoad)) != last) return nullptr;

    LONG displacement = 0;
    std::memcpy(&displacement, load + 4, sizeof(displacement));
    const auto target = static_cast<ULONG_PTR>(load - base) + 8 + displacement;
    if (target < data->VirtualAddress ||
        target + sizeof(LONG64) > data->VirtualAddress + data->Misc.VirtualSize ||
        target % alignof(LONG64) != 0) return nullptr;
    const auto* address = base + target;
    MEMORY_BASIC_INFORMATION memory{};
    if (!VirtualQuery(address, &memory, sizeof(memory)) || memory.AllocationBase != module ||
        memory.State != MEM_COMMIT || memory.Type != MEM_IMAGE || memory.Protect != PAGE_READONLY) {
        return nullptr;
    }
    return reinterpret_cast<volatile LONG64*>(const_cast<BYTE*>(address));
}

struct NativeWidthChange {
    volatile LONG64* address = nullptr;
    LONG64 before = 0;
    LONG64 after = 0;
    bool applied = false;
    DWORD originalProtection = 0;
    bool protectionChanged = false;

    NativeWidthChange() = default;
    NativeWidthChange(const NativeWidthChange&) = delete;
    NativeWidthChange& operator=(const NativeWidthChange&) = delete;
    ~NativeWidthChange() { Restore(); }

    bool Apply(double original, double desired) noexcept {
        const auto module = GetModuleHandleW(taskbarModuleName);
        if (!module) return false;
        wchar_t path[MAX_PATH]{};
        const auto length = GetModuleFileNameW(module, path, ARRAYSIZE(path));
        if (!length || length >= ARRAYSIZE(path) || !MatchesQualifiedTaskbarFile(path)) return false;
        address = FindQualifiedWidth(module);
        if (!address) return false;
        std::memcpy(&before, &original, sizeof(before));
        std::memcpy(&after, &desired, sizeof(after));

        auto* page = const_cast<LONG64*>(address);
        if (!VirtualProtect(page, sizeof(*address), PAGE_WRITECOPY, &originalProtection)) {
            return false;
        }
        protectionChanged = true;
        applied = InterlockedCompareExchange64(address, after, before) == before;
        if (!RestoreProtection(page)) {
            Restore();
            return false;
        }
        return applied;
    }

    bool Restore() noexcept {
        if (!applied && !protectionChanged) return true;
        auto* page = const_cast<LONG64*>(address);
        bool valueRestored = true;
        if (applied) {
            DWORD protection = 0;
            if (!protectionChanged &&
                !VirtualProtect(page, sizeof(*address), PAGE_WRITECOPY, &protection)) return false;
            protectionChanged = true;
            const auto observed = InterlockedCompareExchange64(address, before, after);
            valueRestored = observed == after || observed == before;
            applied = false;
        }
        return RestoreProtection(page) && valueRestored;
    }

private:
    bool RestoreProtection(LONG64* page) noexcept {
        DWORD previous = 0;
        if (!VirtualProtect(page, sizeof(*address), originalProtection, &previous)) return false;
        protectionChanged = false;
        return true;
    }
};
}
