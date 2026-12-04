#pragma once

namespace {
#ifndef TASKBAR_SANDBOX_TEST
constexpr wchar_t controllerClass[] = L"TaskbarResize.Desktop.KeepSize2";
constexpr wchar_t legacyControllerClass[] = L"TaskbarResize.Desktop.KeepSize1";
#else
constexpr wchar_t controllerClass[] = L"TaskbarResize.Sandbox.KeepSize2";
constexpr wchar_t legacyControllerClass[] = L"TaskbarResize.Sandbox.KeepSize1";
#endif
constexpr UINT controllerMessage = WM_APP + 0x173;
enum class WidthCommand : WPARAM { status = 0, apply, restore, keep };
constexpr UINT_PTR restoreTimerId = 1;
constexpr DWORD trialDurationMs = 15000;

bool TrialEventName(DWORD explorer, wchar_t (&buffer)[80]) noexcept {
    return swprintf_s(buffer, L"Local\\%ls.Restored.%lu", controllerClass, explorer) > 0;
}

HWND FindWidthController(DWORD expectedProcess, const wchar_t* name = controllerClass) noexcept {
    HWND window = FindWindowExW(HWND_MESSAGE, nullptr, name, nullptr);
    DWORD owner = 0;
    GetWindowThreadProcessId(window, &owner);
    return owner == expectedProcess && owner ? window : nullptr;
}
}
