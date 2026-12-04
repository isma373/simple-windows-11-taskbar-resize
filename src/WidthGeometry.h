#pragma once

#include <array>
#include <utility>

namespace {
constexpr size_t maxTaskbars = 2;
constexpr LONG labeledWidth = 160;
constexpr LONG compactWidth = 48;

struct WidthGeometry {
    HWND window = nullptr;
    HMONITOR monitor = nullptr;
    DWORD thread = 0;
    UINT dpi = 0;
    LONG width = 0;
    LONG inset = 0;

    LONG PixelsFor(LONG dip) const noexcept {
        return MulDiv(dip, static_cast<int>(dpi), 96);
    }

    bool Matches(LONG dip) const noexcept {
        return width == PixelsFor(dip) && width == inset;
    }
};

struct TaskbarGeometry {
    std::array<WidthGeometry, maxTaskbars> bars{};
    size_t count = 0;

    bool SameTargets(const TaskbarGeometry& other) const noexcept {
        if (count != other.count) return false;
        for (size_t index = 0; index < count; ++index) {
            const auto& left = bars[index];
            const auto& right = other.bars[index];
            if (left.window != right.window || left.monitor != right.monitor ||
                left.thread != right.thread || left.dpi != right.dpi) return false;
        }
        return true;
    }

    bool Matches(LONG dip) const noexcept {
        if (!count) return false;
        for (size_t index = 0; index < count; ++index) {
            if (!bars[index].Matches(dip)) return false;
        }
        return true;
    }

    bool IsStock() const noexcept {
        if (!count) return false;
        for (size_t index = 0; index < count; ++index) {
            if (!bars[index].Matches(labeledWidth) && !bars[index].Matches(compactWidth)) return false;
        }
        return true;
    }
};

struct TaskbarWindowSearch {
    HWND primary;
    DWORD owner;
    TaskbarGeometry collected{};
};

BOOL CALLBACK FindGuestTaskbar(HWND window, LPARAM parameter) noexcept {
    auto& search = *reinterpret_cast<TaskbarWindowSearch*>(parameter);
    DWORD owner = 0;
    const DWORD thread = GetWindowThreadProcessId(window, &owner);
    if (!thread || owner != search.owner) return TRUE;

    wchar_t className[32]{};
    const wchar_t* expectedClass = window == search.primary ? L"Shell_TrayWnd" : L"Shell_SecondaryTrayWnd";
    if (!GetClassNameW(window, className, ARRAYSIZE(className)) ||
        std::wcscmp(className, expectedClass) != 0) return TRUE;
    if (search.collected.count == maxTaskbars || !IsWindowVisible(window)) return FALSE;

    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONULL);
    const UINT dpi = GetDpiForWindow(window);
    RECT bounds{};
    MONITORINFO information{sizeof(MONITORINFO)};
    if (!monitor || !dpi || !GetMonitorInfoW(monitor, &information) ||
        !GetWindowRect(window, &bounds) ||
        GetAwarenessFromDpiAwarenessContext(GetWindowDpiAwarenessContext(window)) !=
            DPI_AWARENESS_PER_MONITOR_AWARE ||
        bounds.left != information.rcMonitor.left || bounds.top != information.rcMonitor.top ||
        bounds.bottom != information.rcMonitor.bottom || bounds.right <= bounds.left) return FALSE;

    for (size_t index = 0; index < search.collected.count; ++index) {
        if (search.collected.bars[index].monitor == monitor) return FALSE;
    }
    search.collected.bars[search.collected.count++] = {window, monitor, thread, dpi,
        bounds.right - bounds.left, information.rcWork.left - information.rcMonitor.left};
    return TRUE;
}

bool ReadTaskbarGeometry(HWND primary, DWORD owner, TaskbarGeometry& geometry) noexcept {
    if (!primary || !owner) return false;
    const auto context = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!context) return false;

    TaskbarWindowSearch search{primary, owner};
    const BOOL enumerated = EnumWindows(FindGuestTaskbar, reinterpret_cast<LPARAM>(&search));
    const int monitorCount = GetSystemMetrics(SM_CMONITORS);
    SetThreadDpiAwarenessContext(context);
    auto& collected = search.collected;
    if (!enumerated || !collected.count || static_cast<int>(collected.count) != monitorCount) return false;
    if (collected.count == 2 && collected.bars[1].window == primary) {
        std::swap(collected.bars[0], collected.bars[1]);
    }
    if (collected.bars[0].window != primary) return false;
    geometry = collected;
    return true;
}
}
