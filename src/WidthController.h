#pragma once

#include "TrayLayout.h"

namespace {
struct GuestTaskbarPair {
    winrt::Windows::UI::Xaml::XamlRoot root{nullptr};
    FrameworkElement frame{nullptr};
    FrameworkElement tray{nullptr};
};

using GuestTaskbarPairs = std::array<GuestTaskbarPair, maxTaskbars>;

class GuestWidthController {
public:
    GuestWidthController(TaskbarGeometry layout, GuestTaskbarPairs pairs) :
        layout_(layout), pairs_(std::move(pairs)) {}

    LRESULT Execute(WidthCommand command, LONG width = defaultWidthDip) noexcept {
        switch (command) {
            case WidthCommand::status:
                return active_ ? 2 : 1;
            case WidthCommand::apply: return IsWidthPreset(width) ? Apply(width) : 0;
            case WidthCommand::restore: return Restore();
            case WidthCommand::keep: return 0; // Handled by ExecuteTimed.
        }
        return 0;
    }

    bool InitializeTrialEvent() noexcept {
        wchar_t name[80]{};
        if (!TrialEventName(GetCurrentProcessId(), name)) return false;
        const HANDLE event = CreateEventW(nullptr, TRUE, TRUE, name);
        const DWORD error = GetLastError();
        restoredEvent_.attach(event);
        return restoredEvent_ && error != ERROR_ALREADY_EXISTS;
    }

    LRESULT ExecuteTimed(HWND window, WidthCommand command, LONG width = defaultWidthDip) noexcept {
        const bool preview = command == WidthCommand::apply;
        const bool keep = command == WidthCommand::keep;
        if (preview || keep) {
            if (!IsWidthPreset(width) || applying_ || (preview && active_)) return 0;
            if (preview && !ResetEvent(restoredEvent_.get())) return 0;
            // Arm inside Explorer before any mutation. The CLI may then exit independently.
            if (preview) {
                restoreTimer_ = SetTimer(window, nextTimer_++, trialDurationMs, nullptr);
                if (!restoreTimer_) return 0;
            }
            applying_ = true;
            const auto result = Execute(WidthCommand::apply, width);
            applying_ = false;
            if (restoreRequested_) {
                restoreRequested_ = false;
                ExecuteTimed(window, WidthCommand::restore);
                return 0;
            }
            if (result != 1 && !active_) {
                CancelRestoreTimer(window);
                SetEvent(restoredEvent_.get());
            }
            if (keep && result == 1) {
                CancelRestoreTimer(window);
                previewRunning_ = false;
                SetEvent(restoredEvent_.get());
            } else if (preview && result == 1) {
                previewRunning_ = true;
            }
            return result;
        }
        if (command == WidthCommand::restore) {
            if (applying_) {
                restoreRequested_ = true;
                return 0;
            }
            const auto result = Execute(command);
            if (result) {
                CancelRestoreTimer(window);
                previewRunning_ = false;
                SetEvent(restoredEvent_.get());
            }
            return result;
        }
        if (command == WidthCommand::status && previewRunning_) return 3;
        return Execute(command);
    }

    void HandleTimer(HWND window, UINT_PTR timer) noexcept {
        if (!restoreTimer_ || timer != restoreTimer_) return;
        CancelRestoreTimer(window);
        ExecuteTimed(window, WidthCommand::restore);
    }

    void CancelRestoreTimer(HWND window) noexcept {
        if (restoreTimer_) KillTimer(window, restoreTimer_);
        restoreTimer_ = 0;
    }

    bool Restore() noexcept {
        bool restoredGrids = true;
        for (auto& saved : originals_) {
            if (saved.trayLayout) {
                const bool restored = saved.trayLayout->Restore();
                restoredGrids = restored && restoredGrids;
                if (restored) saved.trayLayout.reset();
            }
        }
        bool restored = nativeWidth_.Restore();
        for (size_t index = layout_.count; index > 0; --index) {
            const auto& pair = pairs_[index - 1];
            auto& saved = originals_[index - 1];
            const bool frameRestored = RestoreProperty(pair.frame, saved.frame);
            const bool trayRestored = RestoreProperty(pair.tray, saved.tray);
            restored = frameRestored && trayRestored && restored;
        }
        active_ = !(restored && restoredGrids);
        completelyApplied_ = false;
        return !active_;
    }

private:
    struct SavedProperty {
        winrt::Windows::Foundation::IInspectable value;
        bool written = false;
    };

    struct SavedPair {
        SavedProperty frame;
        SavedProperty tray;
        std::unique_ptr<TrayGridLayout> trayLayout;
    };

    LRESULT Apply(LONG width) noexcept {
        if (active_) return completelyApplied_ && activeWidth_ == width;
        try {
            TaskbarGeometry current{};
            if (!ReadTaskbarGeometry(layout_.bars[0].window, GetCurrentProcessId(), current) ||
                !layout_.SameTargets(current) || !current.Matches(labeledWidth)) return false;

            const auto property = FrameworkElement::WidthProperty();
            // Width is in DIPs on every root, so only verify that the root and monitor DPI sets agree.
            std::array<bool, maxTaskbars> usedMonitors{};
            for (size_t index = 0; index < layout_.count; ++index) {
                const auto& pair = pairs_[index];
                auto& saved = originals_[index];
                if (!std::isnan(pair.frame.Height()) || pair.frame.XamlRoot() != pair.root ||
                    pair.tray.XamlRoot() != pair.root) return false;

                const auto scale = pair.root.RasterizationScale();
                if (!MatchMonitorScale(current, scale, usedMonitors)) return false;

                saved.frame.value = pair.frame.ReadLocalValue(property);
                saved.tray.value = pair.tray.ReadLocalValue(property);
                if (!IsOriginalWidth(pair.frame, property, saved.frame.value) ||
                    !IsOriginalWidth(pair.tray, property, saved.tray.value)) return false;
            }

            if (!nativeWidth_.Apply(labeledWidth, width)) {
                Restore();
                return false;
            }
            activeWidth_ = width;
            active_ = true;
            for (size_t index = 0; index < layout_.count; ++index) {
                const auto& pair = pairs_[index];
                auto& saved = originals_[index];
                saved.tray.written = true;
                pair.tray.Width(width);
                saved.frame.written = true;
                pair.frame.Width(width);
                saved.trayLayout = std::make_unique<TrayGridLayout>(pair.tray, width);
                saved.trayLayout->Start();
            }
            completelyApplied_ = true;
            return true;
        } catch (...) {
            Restore();
            return false;
        }
    }

    static bool MatchMonitorScale(const TaskbarGeometry& geometry, double scale,
                                  std::array<bool, maxTaskbars>& used) noexcept {
        for (size_t index = 0; index < geometry.count; ++index) {
            if (!used[index] && std::abs(scale - geometry.bars[index].dpi / 96.0) < 0.001) {
                used[index] = true;
                return true;
            }
        }
        return false;
    }

    static bool IsOriginalWidth(const FrameworkElement& element,
                                const winrt::Windows::UI::Xaml::DependencyProperty& property,
                                const winrt::Windows::Foundation::IInspectable& value) {
        return element.Width() == labeledWidth &&
               winrt::unbox_value_or<double>(value, std::numeric_limits<double>::quiet_NaN()) ==
                   labeledWidth && !element.GetBindingExpression(property);
    }

    bool RestoreProperty(const FrameworkElement& element, SavedProperty& saved) noexcept {
        if (!saved.written) return true;
        try {
            // Preserve any value Explorer has already changed on its own.
            if (element.Width() == activeWidth_) {
                element.SetValue(FrameworkElement::WidthProperty(), saved.value);
            }
            saved = {};
            return true;
        } catch (...) {
            return false;
        }
    }

    TaskbarGeometry layout_;
    GuestTaskbarPairs pairs_;
    std::array<SavedPair, maxTaskbars> originals_{};
    NativeWidthChange nativeWidth_;
    bool active_ = false;
    bool completelyApplied_ = false;
    LONG activeWidth_ = defaultWidthDip;
    winrt::handle restoredEvent_;
    bool applying_ = false;
    bool restoreRequested_ = false;
    bool previewRunning_ = false;
    UINT_PTR nextTimer_ = restoreTimerId;
    UINT_PTR restoreTimer_ = 0;
};

thread_local HWND controllerWindow = nullptr;
thread_local std::unique_ptr<GuestWidthController> controllerState;

LRESULT CALLBACK WidthControllerProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) noexcept {
    if (message == controllerMessage && window == controllerWindow && controllerState) {
        return controllerState->ExecuteTimed(window, static_cast<WidthCommand>(wParam),
                                              static_cast<LONG>(lParam));
    }
    if (message == WM_TIMER && window == controllerWindow && controllerState) {
        controllerState->HandleTimer(window, static_cast<UINT_PTR>(wParam));
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void StartWidthController(TaskbarGeometry layout, GuestTaskbarPairs pairs) noexcept {
    try {
        HWND bar = layout.bars[0].window;
        DWORD owner = 0;
        if (GetWindowThreadProcessId(bar, &owner) != GetCurrentThreadId() ||
            owner != GetCurrentProcessId() || FindWidthController(owner)) return;

        static int moduleAnchor;
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<PCWSTR>(&moduleAnchor), &module)) return;
        WNDCLASSW type{};
        type.hInstance = module;
        type.lpfnWndProc = WidthControllerProc;
        type.lpszClassName = controllerClass;
        if (!RegisterClassW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;

        // The helper and its message window belong to the current Explorer lifetime.
        // Restore releases the mutation while leaving the command endpoint idle.
        auto candidate = std::make_unique<GuestWidthController>(layout, std::move(pairs));
        if (!candidate->InitializeTrialEvent()) return;
        HWND endpoint = CreateWindowExW(0, controllerClass, nullptr, 0, 0, 0, 0, 0,
                                        HWND_MESSAGE, nullptr, module, nullptr);
        if (endpoint) {
            controllerState = std::move(candidate);
            controllerWindow = endpoint;
        }
    } catch (...) {
        // The command-line tool reports that no compatible endpoint was created.
    }
}
}
