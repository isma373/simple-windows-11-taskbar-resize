#pragma once

namespace {
constexpr LONG defaultWidthDip = 100;

bool IsWidthPreset(LONG width) noexcept {
    return width >= 70 && width <= 120 && width % 10 == 0;
}

LONG ParseWidthPreset(const wchar_t* text) noexcept {
    if (std::wcscmp(text, L"70") == 0) return 70;
    if (std::wcscmp(text, L"80") == 0) return 80;
    if (std::wcscmp(text, L"90") == 0) return 90;
    if (std::wcscmp(text, L"100") == 0) return 100;
    if (std::wcscmp(text, L"110") == 0) return 110;
    if (std::wcscmp(text, L"120") == 0) return 120;
    return 0;
}

void PrintWidthPresets() noexcept {
    std::puts("70 DIP");
    std::puts("80 DIP");
    std::puts("90 DIP   Extra compact");
    std::puts("100 DIP  Compact");
    std::puts("110 DIP  Balanced");
    std::puts("120 DIP  Roomy");
}
}
