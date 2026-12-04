#pragma once

#include <wrl/wrappers/corewrappers.h>

namespace {
using RecoveryHandle = Microsoft::WRL::Wrappers::HandleT<Microsoft::WRL::Wrappers::HandleTraits::HANDLENullTraits>;

constexpr wchar_t recoveryClass[] = L"TaskbarResize.ExplorerRecovery";
constexpr wchar_t recoveryMutex[] = L"Local\\TaskbarResize.ExplorerRecovery";
constexpr UINT recoveryRearm = WM_APP + 1;
constexpr DWORD readinessMs = 20000;
constexpr DWORD readinessIntervalMs = 500;

bool StartWidthRecovery(DWORD owner) noexcept {
    wchar_t executable[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
    if (!length || length >= ARRAYSIZE(executable)) return false;

    // A resave renews the retry budget of the existing monitor. A different
    // portable copy starts its own monitor after the old shortcut owner exits.
    if (const HWND window = FindWindowW(recoveryClass, nullptr)) {
        DWORD_PTR rearmed = 0;
        if (SendMessageTimeoutW(window, recoveryRearm, owner, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK,
                                1000, &rearmed) && rearmed) return true;
    }

    wchar_t command[MAX_PATH + 32]{};
    if (swprintf_s(command, L"\"%ls\" watch %lu", executable, owner) <= 0) return false;
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(executable, command, nullptr, nullptr, FALSE, 0,
                        nullptr, nullptr, &startup, &process)) return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

class ExplorerRecovery {
public:
    explicit ExplorerRecovery(DWORD appliedOwner) noexcept
        : appliedOwner_(appliedOwner), initialSignIn_(appliedOwner == 0) {}

    ~ExplorerRecovery() {
        if (window_) DestroyWindow(window_);
        if (directory_) FindCloseChangeNotification(directory_);
    }

    bool Initialize(HINSTANCE instance) noexcept {
        wchar_t folder[MAX_PATH]{};
        if (!StartupShortcutPath(folder)) return false;
        auto* slash = std::wcsrchr(folder, L'\\');
        if (!slash) return false;
        *slash = 0;
        directory_ = FindFirstChangeNotificationW(folder, FALSE,
                                                   FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
        if (directory_ == INVALID_HANDLE_VALUE) {
            directory_ = nullptr;
            return false;
        }
        taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
        WNDCLASSW type{};
        type.hInstance = instance;
        type.lpfnWndProc = WindowProc;
        type.lpszClassName = recoveryClass;
        if (!RegisterClassW(&type) || !taskbarCreated_) return false;

        // The shell broadcasts TaskbarCreated to top-level windows.
        window_ = CreateWindowExW(0, recoveryClass, nullptr, 0, 0, 0, 0, 0,
                                  nullptr, nullptr, instance, this);
        return window_ != nullptr;
    }

    void Run() noexcept {
        if (!ReadStartupWidth(true)) return;
        Schedule();
        while (!stopping_) {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) return;
                DispatchMessageW(&message);
            }
            if (stopping_) return;
            const auto now = GetTickCount64();
            if (deadline_ && now >= nextCheck_) {
                if (now >= deadline_) {
                    if (process_.IsValid()) handled_ = true;
                    deadline_ = 0;
                } else if (CheckExplorer()) {
                    deadline_ = 0;
                } else {
                    nextCheck_ = now + readinessIntervalMs;
                    if (nextCheck_ > deadline_) nextCheck_ = deadline_;
                }
            }
            const HANDLE handles[]{directory_, process_.Get()};
            const auto waitNow = GetTickCount64();
            const DWORD timeout = !deadline_ ? INFINITE : nextCheck_ <= waitNow ? 0 :
                                  static_cast<DWORD>(nextCheck_ - waitNow);
            const DWORD count = process_.IsValid() ? 2 : 1;
            const DWORD result = MsgWaitForMultipleObjectsEx(count, handles, timeout,
                                                             QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (result == WAIT_OBJECT_0) {
                if (!FindNextChangeNotification(directory_) || !ReadStartupWidth(true)) return;
            } else if (count == 2 && result == WAIT_OBJECT_0 + 1) {
                process_.Close();
                initialSignIn_ = false;
                Schedule();
            } else if (result != WAIT_TIMEOUT && result != WAIT_OBJECT_0 + count) {
                return;
            }
        }
    }

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) noexcept {
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* recovery = reinterpret_cast<ExplorerRecovery*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (recovery) {
            if (message == recovery->taskbarCreated_) {
                recovery->Schedule();
                return 0;
            }
            if (message == recoveryRearm) {
                recovery->stopping_ = !ReadStartupWidth(true);
                if (recovery->stopping_) return 0;
                recovery->attemptCount_ = 0;
                recovery->paused_ = false;
                if (recovery->process_.IsValid() && GetProcessId(recovery->process_.Get()) == wParam) {
                    recovery->handled_ = true;
                } else {
                    recovery->appliedOwner_ = static_cast<DWORD>(wParam);
                    recovery->Schedule();
                }
                return 1;
            }
            if (message == WM_CLOSE || (message == WM_ENDSESSION && wParam)) {
                recovery->stopping_ = true;
                return 0;
            }
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    void Schedule() noexcept {
        if (deadline_) return;
        nextCheck_ = GetTickCount64();
        deadline_ = nextCheck_ + readinessMs;
    }

    // True means there is no further work for this readiness window.
    bool CheckExplorer() noexcept {
        HWND bar = nullptr;
        DWORD owner = 0;
        if (!FindShellTaskbar(bar, owner)) {
            // A broadcast can also accompany a layout change. Keep waiting on
            // the known Explorer if it is still running and was handled.
            return handled_ && process_.IsValid() &&
                   WaitForSingleObject(process_.Get(), 0) == WAIT_TIMEOUT;
        }
        if (!process_.IsValid() || GetProcessId(process_.Get()) != owner ||
            WaitForSingleObject(process_.Get(), 0) != WAIT_TIMEOUT) {
#ifndef TASKBAR_SANDBOX_TEST
            if (!IsCurrentSessionExplorer(owner)) return false;
#endif
            RecoveryHandle candidate(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, owner));
            if (!candidate.IsValid() || WaitForSingleObject(candidate.Get(), 0) != WAIT_TIMEOUT) return false;
            process_ = std::move(candidate);
            handled_ = owner == appliedOwner_;
            appliedOwner_ = 0;
        }
        if (handled_ || paused_) return true;

        TaskbarGeometry current{};
        if (!ReadTaskbarGeometry(bar, owner, current) ||
            !IsCompatibleLayout(current, FindCurrentOrLegacyController(owner))) return false;
        const LONG width = ReadStartupWidth(true);
        if (!width) {
            stopping_ = true;
            return true;
        }

        wchar_t executable[] = L"TaskbarWidth";
        wchar_t startup[] = L"startup";
        wchar_t size[8]{};
        swprintf_s(size, L"%ld", width);
        wchar_t* arguments[]{executable, startup, size};
        CommandFeedback feedback{};
        feedback.recoveryOwner = process_.Get();
        const auto attempted = GetTickCount64();
        RunWidthCommand(ARRAYSIZE(arguments), arguments, ConnectExplorerDiagnostics, &feedback);
        if (feedback.commandBusy) return false;
        handled_ = true;
        if (!initialSignIn_) RecordAttempt(attempted);
        initialSignIn_ = false;
        return true;
    }

    void RecordAttempt(ULONGLONG attempted) noexcept {
        if (attemptCount_ == ARRAYSIZE(attempts_)) {
            attempts_[0] = attempts_[1];
            attempts_[1] = attempts_[2];
            --attemptCount_;
        }
        attempts_[attemptCount_++] = attempted;
        paused_ = attemptCount_ == ARRAYSIZE(attempts_) && attempted - attempts_[0] < 60000;
    }

    RecoveryHandle process_;
    HANDLE directory_ = nullptr;
    HWND window_ = nullptr;
    UINT taskbarCreated_ = 0;
    DWORD appliedOwner_;
    bool initialSignIn_;
    bool handled_ = false;
    bool stopping_ = false;
    bool paused_ = false;
    ULONGLONG deadline_ = 0;
    ULONGLONG nextCheck_ = 0;
    ULONGLONG attempts_[3]{};
    size_t attemptCount_ = 0;
};

int RunRecovery(HINSTANCE instance, int argc, wchar_t** argv, DWORD appliedOwner) noexcept {
    if (!CheckWidthEnvironment() || !ReadStartupWidth(true)) return 0;
    RecoveryHandle mutex(CreateMutexW(nullptr, FALSE, recoveryMutex));
    if (!mutex.IsValid()) return 1;
    const DWORD wait = WaitForSingleObject(mutex.Get(), appliedOwner ? 5000 : 0);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) return wait == WAIT_TIMEOUT ? 0 : 1;
    int result = 0;
    {
        ExplorerRecovery recovery(appliedOwner);
        if (recovery.Initialize(instance)) recovery.Run();
        else result = appliedOwner ? 1 : RunWidthCommand(argc, argv, ConnectExplorerDiagnostics);
    }
    ReleaseMutex(mutex.Get());
    return result;
}
}
