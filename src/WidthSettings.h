#pragma once

#include "Resource.h"
#include <algorithm>
#include <process.h>

namespace {
constexpr UINT previewStartedMessage = WM_APP + 1;
constexpr UINT commandFinishedMessage = WM_APP + 2;
constexpr UINT_PTR countdownTimer = 1;

struct WidthChoice {
    int control;
    int sketch;
    LONG width;
};

constexpr WidthChoice widthChoices[]{
    {IDC_WIDTH_70, IDC_SKETCH_70, 70}, {IDC_WIDTH_80, IDC_SKETCH_80, 80},
    {IDC_WIDTH_90, IDC_SKETCH_90, 90}, {IDC_WIDTH_100, IDC_SKETCH_100, 100},
    {IDC_WIDTH_110, IDC_SKETCH_110, 110}, {IDC_WIDTH_120, IDC_SKETCH_120, 120}
};

void DrawWidthSketch(HWND dialog, const DRAWITEMSTRUCT& item, const WidthChoice& choice) noexcept {
    const HDC canvas = item.hDC;
    const bool selected = IsDlgButtonChecked(dialog, choice.control) == BST_CHECKED;
    const auto paint = [canvas](const RECT& bounds, int color) {
        FillRect(canvas, &bounds, GetSysColorBrush(color));
    };
    const int unit = (std::max)(1, MulDiv(2, GetDpiForWindow(dialog), 96));
    paint(item.rcItem, selected ? COLOR_HIGHLIGHT : COLOR_3DSHADOW);

    RECT screen = item.rcItem;
    InflateRect(&screen, -unit, -unit);
    paint(screen, COLOR_WINDOW);
    // All sketches share one frame and scale, so the colored strip is comparable.
    const LONG barRight = screen.left + MulDiv(screen.right - screen.left, choice.width, 400);
    paint({screen.left, screen.top, barRight, screen.bottom}, COLOR_HIGHLIGHT);
    for (int row = 0; row < 3; ++row) {
        const LONG top = screen.top + (2 + 3 * row) * unit;
        paint({screen.left + 2 * unit, top, screen.left + 4 * unit, top + 2 * unit},
              COLOR_HIGHLIGHTTEXT);
    }

    const RECT window{barRight + 3 * unit, screen.top + 2 * unit,
                      screen.right - 3 * unit, screen.bottom - 2 * unit};
    paint(window, COLOR_BTNFACE);
    paint({window.left, window.top, window.right, window.top + 2 * unit}, COLOR_3DSHADOW);
}

void RedrawWidthSketches(HWND dialog) noexcept {
    for (const auto& choice : widthChoices) InvalidateRect(GetDlgItem(dialog, choice.sketch), nullptr, FALSE);
}

struct WidthSettings {
    HWND dialog = nullptr;
    HANDLE worker = nullptr;
    HANDLE cancelPreview = nullptr;
    bool cancelling = false;
    const wchar_t* verb = nullptr;
    LONG width = defaultWidthDip;
    bool clearStartup = false;
    ULONGLONG previewDeadline = 0;
    unsigned int lastSeconds = 0;
};

void EnableActions(const WidthSettings& settings, bool compatible) noexcept {
    const bool ready = !settings.worker;
    for (const auto& choice : widthChoices) {
        EnableWindow(GetDlgItem(settings.dialog, choice.control), ready && compatible);
        EnableWindow(GetDlgItem(settings.dialog, choice.sketch), ready && compatible);
    }
    for (const int id : {IDC_SIGN_IN, IDC_PREVIEW, IDC_KEEP}) {
        EnableWindow(GetDlgItem(settings.dialog, id), ready && compatible);
    }
    for (const int id : {IDC_RESTORE, IDCANCEL}) EnableWindow(GetDlgItem(settings.dialog, id), ready);
    EnableWindow(GetDlgItem(settings.dialog, IDC_CANCEL_PREVIEW),
                 settings.worker && settings.cancelPreview && !settings.cancelling);
}

void RefreshSettings(const WidthSettings& settings, bool initial, bool reloadStartup,
                     const wchar_t* notice = nullptr) noexcept {
    const LONG saved = ReadStartupWidth();
    if (reloadStartup) CheckDlgButton(settings.dialog, IDC_SIGN_IN, saved ? BST_CHECKED : BST_UNCHECKED);

    wchar_t current[160]{};
    LONG active = 0;
    HWND bar = nullptr;
    DWORD owner = 0;
    TaskbarGeometry layout{};
    const bool supportedHost = IsSupportedHost();
    bool shellFound = supportedHost && FindShellTaskbar(bar, owner);
#ifndef TASKBAR_SANDBOX_TEST
    shellFound = shellFound && IsCurrentSessionExplorer(owner);
#endif
    const bool qualifiedTaskbar = shellFound && HasQualifiedTaskbar(owner);
    const auto endpoint = qualifiedTaskbar ? FindCurrentOrLegacyController(owner) : nullptr;
    const bool compatible = qualifiedTaskbar && ReadTaskbarGeometry(bar, owner, layout) &&
                            IsCompatibleLayout(layout, endpoint);
    if (compatible) {
        const auto& first = layout.bars[0];
        const LONG width = MulDiv(first.width, 96, first.dpi);
        if (endpoint && IsWidthPreset(width) && layout.Matches(width)) active = width;
        if (active) {
            swprintf_s(current, L"Current width: %ld DIP. ", active);
        } else {
            swprintf_s(current, L"Current width: Windows default (%ld DIP). ", labeledWidth);
        }
        wchar_t signIn[64]{};
        if (saved) swprintf_s(signIn, L"Saved for sign-in and recovery: %ld DIP.", saved);
        else wcscpy_s(signIn, L"Sign-in and recovery: Off.");
        wcscat_s(current, signIn);
    } else if (qualifiedTaskbar) {
#ifdef TASKBAR_SANDBOX_TEST
        wcscpy_s(current, L"A compatible left-side taskbar could not be found.");
#else
        wcscpy_s(current, L"Two native left-side taskbars with labels are required.");
#endif
    } else if (supportedHost) {
        wcscpy_s(current, L"The app could not verify this Windows taskbar. Resizing is disabled.");
    } else {
#ifdef TASKBAR_SANDBOX_TEST
        wcscpy_s(current, L"This test build needs an x64 Windows Sandbox guest.");
#else
        wcscpy_s(current, L"This app requires x64 Windows.");
#endif
    }
    if (initial) {
        const LONG selected = active ? active : saved ? saved : defaultWidthDip;
        for (const auto& choice : widthChoices) {
            if (choice.width == selected) {
                CheckRadioButton(settings.dialog, IDC_WIDTH_70, IDC_WIDTH_120, choice.control);
                break;
            }
        }
    }
    SetDlgItemTextW(settings.dialog, IDC_WIDTH_STATUS, notice ? notice : current);
    EnableActions(settings, compatible);
    RedrawWidthSketches(settings.dialog);
}

unsigned int __stdcall RunSettingsCommand(void* context) noexcept {
    const auto& settings = *static_cast<const WidthSettings*>(context);
    wchar_t executable[] = L"TaskbarWidth";
    wchar_t width[8]{};
    swprintf_s(width, L"%ld", settings.width);
    wchar_t* arguments[]{executable, const_cast<wchar_t*>(settings.verb), width};
    CommandFeedback feedback{};
    feedback.clearStartupOnApply = settings.clearStartup;
    feedback.cancelPreview = settings.cancelPreview;
    feedback.context = settings.dialog;
    feedback.previewStarted = [](void* window, ULONGLONG deadline) noexcept {
        PostMessageW(static_cast<HWND>(window), previewStartedMessage, 0, static_cast<LPARAM>(deadline));
    };
    const int count = std::wcscmp(settings.verb, L"restore") == 0 ? 2 : 3;
    const int result = RunWidthCommand(count, arguments, ConnectExplorerDiagnostics, &feedback);
    PostMessageW(settings.dialog, commandFinishedMessage, result, reinterpret_cast<LPARAM>(feedback.error));
    return 0;
}

void StartSettingsCommand(WidthSettings& settings, int button) noexcept {
    if (settings.worker) return;
    for (const auto& choice : widthChoices) {
        if (IsDlgButtonChecked(settings.dialog, choice.control) == BST_CHECKED) settings.width = choice.width;
    }
    const bool signIn = IsDlgButtonChecked(settings.dialog, IDC_SIGN_IN) == BST_CHECKED;
    settings.verb = button == IDC_PREVIEW ? L"trial" : button == IDC_RESTORE ? L"restore" :
                    signIn ? L"remember" : L"apply";
    settings.clearStartup = button == IDC_KEEP && !signIn;
    settings.cancelling = false;
    if (button == IDC_PREVIEW) {
        settings.cancelPreview = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!settings.cancelPreview) {
            RefreshSettings(settings, false, false, L"Could not start the preview.");
            return;
        }
    }
    SetDlgItemTextW(settings.dialog, IDC_WIDTH_STATUS,
                    button == IDC_RESTORE ? L"Restoring the original width..." : L"Applying the selected width...");
    settings.worker = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, RunSettingsCommand,
                                                              &settings, 0, nullptr));
    if (settings.worker) {
        EnableActions(settings, false);
        if (settings.cancelPreview) SetFocus(GetDlgItem(settings.dialog, IDC_CANCEL_PREVIEW));
    } else {
        if (settings.cancelPreview) CloseHandle(settings.cancelPreview);
        settings.cancelPreview = nullptr;
        RefreshSettings(settings, false, false, L"Could not start the width command.");
    }
}

void CancelPreview(WidthSettings& settings) noexcept {
    if (!settings.cancelPreview || settings.cancelling || !SetEvent(settings.cancelPreview)) return;
    settings.cancelling = true;
    KillTimer(settings.dialog, countdownTimer);
    EnableWindow(GetDlgItem(settings.dialog, IDC_CANCEL_PREVIEW), FALSE);
    SetDlgItemTextW(settings.dialog, IDC_WIDTH_STATUS, L"Cancelling preview...");
}

void UpdateCountdown(WidthSettings& settings) noexcept {
    if (!settings.cancelPreview || settings.cancelling) return;
    const auto now = GetTickCount64();
    const auto deadline = settings.previewDeadline;
    const auto seconds = deadline > now ? static_cast<unsigned int>((deadline - now + 999) / 1000) : 0;
    if (seconds == settings.lastSeconds) return;
    settings.lastSeconds = seconds;
    wchar_t text[100]{};
    if (seconds) swprintf_s(text, L"Previewing %ld DIP. Restoring in %u s.", settings.width, seconds);
    else wcscpy_s(text, L"Restoring the original width...");
    SetDlgItemTextW(settings.dialog, IDC_WIDTH_STATUS, text);
    if (!seconds) KillTimer(settings.dialog, countdownTimer);
}

INT_PTR CALLBACK WidthSettingsProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) noexcept {
    if (message == WM_INITDIALOG) {
        auto& settings = *reinterpret_cast<WidthSettings*>(lParam);
        settings.dialog = window;
        SetWindowLongPtrW(window, DWLP_USER, lParam);
        const auto icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_TASKBAR_WIDTH));
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
        RefreshSettings(settings, true, true);
        return TRUE;
    }
    auto* settings = reinterpret_cast<WidthSettings*>(GetWindowLongPtrW(window, DWLP_USER));
    if (!settings) return FALSE;
    switch (message) {
        case WM_DRAWITEM:
            for (const auto& choice : widthChoices) {
                if (wParam == static_cast<WPARAM>(choice.sketch)) {
                    DrawWidthSketch(window, *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam), choice);
                    return TRUE;
                }
            }
            return FALSE;
        case WM_COMMAND:
            if (HIWORD(wParam) == BN_CLICKED) {
                for (const auto& choice : widthChoices) {
                    if (LOWORD(wParam) == choice.control) {
                        RedrawWidthSketches(window);
                        return TRUE;
                    }
                    if (LOWORD(wParam) == choice.sketch) {
                        const HWND radio = GetDlgItem(window, choice.control);
                        if (IsWindowEnabled(radio)) {
                            SetFocus(radio);
                            SendMessageW(radio, BM_CLICK, 0, 0);
                        }
                        return TRUE;
                    }
                }
            }
            if (LOWORD(wParam) == IDC_CANCEL_PREVIEW ||
                (LOWORD(wParam) == IDCANCEL && settings->cancelPreview)) {
                CancelPreview(*settings);
                return TRUE;
            }
            if (LOWORD(wParam) == IDC_PREVIEW || LOWORD(wParam) == IDC_KEEP || LOWORD(wParam) == IDC_RESTORE) {
                StartSettingsCommand(*settings, LOWORD(wParam));
                return TRUE;
            }
            if (LOWORD(wParam) != IDCANCEL) return FALSE;
            [[fallthrough]];
        case WM_CLOSE:
            if (!settings->worker) EndDialog(window, 0);
            return TRUE;
        case previewStartedMessage:
            if (!settings->cancelPreview || settings->cancelling) return TRUE;
            settings->previewDeadline = static_cast<ULONGLONG>(lParam);
            settings->lastSeconds = trialDurationMs / 1000 + 1;
            SetTimer(window, countdownTimer, 250, nullptr);
            UpdateCountdown(*settings);
            return TRUE;
        case WM_TIMER:
            if (wParam != countdownTimer) return FALSE;
            UpdateCountdown(*settings);
            return TRUE;
        case commandFinishedMessage: {
            KillTimer(window, countdownTimer);
            const bool preview = settings->cancelPreview != nullptr;
            if (preview) CloseHandle(settings->cancelPreview);
            settings->cancelPreview = nullptr;
            CloseHandle(settings->worker);
            settings->worker = nullptr;
            RefreshSettings(*settings, false, !preview, wParam ? reinterpret_cast<const wchar_t*>(lParam) : nullptr);
            if (preview) SetFocus(GetDlgItem(window, IDC_PREVIEW));
            return TRUE;
        }
    }
    return FALSE;
}

int ShowWidthSettings(HINSTANCE instance) noexcept {
    WidthSettings settings{};
    return DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_WIDTH_SETTINGS), nullptr,
                           WidthSettingsProc, reinterpret_cast<LPARAM>(&settings)) == -1 ? 1 : 0;
}
}
