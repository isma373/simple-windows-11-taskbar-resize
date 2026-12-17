#pragma once

namespace {
constexpr LONG stockWidth = 0;

bool AwaitWidth(HWND bar, DWORD owner, LONG expected, const TaskbarGeometry* original,
                TaskbarGeometry& geometry) noexcept {
    for (int attempt = 0; attempt < 30; ++attempt) {
        if (ReadTaskbarGeometry(bar, owner, geometry) &&
            (!original || original->SameTargets(geometry))) {
            const bool matches = expected == stockWidth ?
                geometry.IsStock() : geometry.Matches(expected);
            if (matches) return true;
        }
        Sleep(100);
    }
    return false;
}

void PrintWidthStatus(const TaskbarGeometry& geometry, bool active) noexcept {
    for (size_t index = 0; index < geometry.count; ++index) {
        const auto& bar = geometry.bars[index];
        if (geometry.count > 1) std::printf("monitor %zu: ", index + 1);
        std::printf("width=%ld DIP; reserved=%ld px; override=%s\n",
                    static_cast<LONG>(MulDiv(bar.width, 96, bar.dpi)), bar.inset,
                    active ? "active" : "off");
    }
}

DWORD_PTR SendCommand(HWND endpoint, DWORD owner, WidthCommand command, LONG width = 0) noexcept {
    DWORD currentOwner = 0;
    DWORD_PTR result = 0;
    if (!GetWindowThreadProcessId(endpoint, &currentOwner) || owner != currentOwner ||
        !SendMessageTimeoutW(endpoint, controllerMessage, static_cast<WPARAM>(command), width,
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, 5000, &result)) return 0;
    return result;
}

struct CommandFeedback {
    const wchar_t* error = nullptr;
    void (*previewStarted)(void*, ULONGLONG) noexcept = nullptr;
    void* context = nullptr;
    bool clearStartupOnApply = false;
    HANDLE cancelPreview = nullptr;
    HANDLE recoveryOwner = nullptr;
    bool commandBusy = false;
};

bool StartWidthRecovery(DWORD owner) noexcept;

HWND FindCurrentOrLegacyController(DWORD owner) noexcept {
    if (const auto endpoint = FindWidthController(owner)) return endpoint;
    return FindWidthController(owner, legacyControllerClass);
}

bool IsCompatibleLayout(const TaskbarGeometry& geometry, HWND endpoint) noexcept {
#ifndef TASKBAR_SANDBOX_TEST
    if (geometry.count != 2) return false;
#endif
    return endpoint || geometry.Matches(labeledWidth);
}

int RunWidthCommand(int argc, wchar_t** argv, HRESULT (*connect)(DWORD),
                    CommandFeedback* feedback = nullptr) noexcept {
    const auto fail = [feedback](const wchar_t* message, int code = 1) {
        if (feedback) feedback->error = message;
        std::fprintf(stderr, "%ls\n", message);
        return code;
    };
    const auto remember = [&fail](LONG width, DWORD owner) {
        if (!SaveStartupWidth(width)) return fail(L"The width was applied, but could not be saved for sign-in.");
        if (!StartWidthRecovery(owner)) return fail(L"The width was saved, but recovery could not start.");
        std::printf("Saved %ld DIP for sign-in and Explorer restart recovery.\n", width);
        return 0;
    };
    constexpr wchar_t applyVerb[] = L"trial";
    constexpr char executable[] = "TaskbarWidth";
    const bool status = argc == 2 && std::wcscmp(argv[1], L"status") == 0;
    const bool restore = argc == 2 && std::wcscmp(argv[1], L"restore") == 0;
    if (argc == 2 && std::wcscmp(argv[1], L"sizes") == 0) {
        PrintWidthPresets();
        return 0;
    }
    const LONG width = argc == 2 ? defaultWidthDip : argc == 3 ? ParseWidthPreset(argv[2]) : 0;
    const bool preview = (argc == 2 || argc == 3) && std::wcscmp(argv[1], applyVerb) == 0 &&
                       IsWidthPreset(width);
    const bool startup = argc == 3 && IsWidthPreset(width) && std::wcscmp(argv[1], L"startup") == 0;
    const bool rememberCurrent = argc == 2 && std::wcscmp(argv[1], L"remember") == 0;
    const bool rememberPreset = argc == 3 && IsWidthPreset(width) && std::wcscmp(argv[1], L"remember") == 0;
    const bool keep = startup || rememberPreset ||
        ((argc == 2 || argc == 3) && IsWidthPreset(width) && std::wcscmp(argv[1], L"apply") == 0);
    const bool apply = preview || keep;
    if (!status && !restore && !apply && !rememberCurrent) {
        std::printf("Usage: %s %ls [70|80|90|100|110|120] | sizes | status | restore\n", executable, applyVerb);
        std::puts("Use apply [width] to keep a size until restore or Explorer restarts.");
        std::puts("Use remember [width] to save the current or specified size for sign-in.");
        std::puts("Restore also removes the sign-in shortcut.");
        return 2;
    }

    HWND bar = nullptr;
    DWORD owner = 0;
    const HANDLE recoveryOwner = feedback ? feedback->recoveryOwner : nullptr;
    if (startup && !recoveryOwner) {
        if (!IsSupportedHost()) return 2;
        // Wait at most 20 seconds for Explorer and the work areas to settle.
        // Once ready, enter the normal apply path once.
        bool ready = false;
        for (int attempt = 0; attempt < 40 && !ready; ++attempt) {
            TaskbarGeometry current{};
            ready = FindShellTaskbar(bar, owner) && ReadTaskbarGeometry(bar, owner, current) &&
                    IsCompatibleLayout(current, FindCurrentOrLegacyController(owner));
            if (!ready) Sleep(500);
        }
        if (!ready) return 1;
    }
    // Serialize commands for this user session. Each command exits when its work is complete.
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\TaskbarResize.SandboxWidthCommand");
    if (!mutex) return fail(L"Could not start the width command.");
    const DWORD wait = WaitForSingleObject(mutex, recoveryOwner ? 0 : 10000);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
        CloseHandle(mutex);
        if (recoveryOwner && wait == WAIT_TIMEOUT) {
            feedback->commandBusy = true;
            return 1;
        }
        return fail(L"Another width command is still running.");
    }
    struct ReleaseCommand {
        HANDLE mutex;
        ~ReleaseCommand() { Drop(); }
        void Drop() noexcept {
            if (!mutex) return;
            ReleaseMutex(mutex);
            CloseHandle(mutex);
            mutex = nullptr;
        }
    } release{mutex};

    if (startup && ReadStartupWidth(true) != width) return 0;
    const bool startupCleared = !restore || RemoveStartupShortcut();
    if (!startupCleared) std::puts("Could not remove the Taskbar Width Controller shortcut from your Startup folder.");
    if (!IsSupportedHost()) {
        if (restore && startupCleared) return 0;
        return fail(L"This app requires a supported x64 Windows environment.", 2);
    }
    if (!FindShellTaskbar(bar, owner)) {
        return fail(L"The taskbar is unavailable. Try again once Explorer is ready.");
    }
    if (recoveryOwner && (GetProcessId(recoveryOwner) != owner ||
                          WaitForSingleObject(recoveryOwner, 0) != WAIT_TIMEOUT)) return 0;
    if (!restore && !HasQualifiedTaskbar(owner)) {
        return fail(L"The app could not verify this Windows taskbar. Resizing is disabled.", 2);
    }
#ifndef TASKBAR_SANDBOX_TEST
    if (!IsCurrentSessionExplorer(owner)) {
        return fail(L"Windows Explorer could not be verified.");
    }
#endif

    HWND endpoint = FindCurrentOrLegacyController(owner);
    TaskbarGeometry geometry{};
    if (status) {
        if (!ReadTaskbarGeometry(bar, owner, geometry)) {
            std::puts("The qualified taskbar geometry is unavailable.");
            return 1;
        }
        const auto state = endpoint ? SendCommand(endpoint, owner, WidthCommand::status) : 1;
        if (!state) return 1;
        PrintWidthStatus(geometry, state >= 2);
        return 0;
    }
    if (restore) {
        if (!endpoint) {
            std::puts("No active override in this Explorer instance.");
            return startupCleared ? 0 : fail(L"Could not remove the sign-in shortcut.");
        }
        if (!SendCommand(endpoint, owner, WidthCommand::restore) ||
            !AwaitWidth(bar, owner, stockWidth, nullptr, geometry)) {
            return fail(L"Could not verify the original width. Sign out to discard the current override.");
        }
        if (geometry.count == 1) {
            std::printf("Restored and verified %ld DIP.\n",
                        static_cast<LONG>(MulDiv(geometry.bars[0].width, 96, geometry.bars[0].dpi)));
        } else {
            std::puts("Restored and verified stock geometry on both monitors.");
            PrintWidthStatus(geometry, false);
        }
        return startupCleared ? 0 : fail(L"The original width was restored, but the sign-in shortcut could not be removed.");
    }
    if (rememberCurrent) {
        if (endpoint && SendCommand(endpoint, owner, WidthCommand::status) == 2 &&
            ReadTaskbarGeometry(bar, owner, geometry)) {
            const auto& first = geometry.bars[0];
            const LONG currentWidth = MulDiv(first.width, 96, first.dpi);
            if (IsWidthPreset(currentWidth) && geometry.Matches(currentWidth)) {
                return remember(currentWidth, owner);
            }
        }
        std::puts("There is no kept size to save. Choose a size first.");
        return 1;
    }
    const auto legacy = FindWidthController(owner, legacyControllerClass);
    if (legacy) {
        const auto state = SendCommand(legacy, owner, WidthCommand::status);
        if (!state) return fail(L"The previous version's Explorer helper did not respond.");
        if (startup && state >= 2) return 0;
        if (state == 3) return fail(L"A preview from the previous version is running. Wait for it to finish.");
        if (state == 2 && (!SendCommand(legacy, owner, WidthCommand::restore) ||
                           !AwaitWidth(bar, owner, stockWidth, nullptr, geometry))) {
            return fail(L"Could not restore the previous version's taskbar width.");
        }
    }

    endpoint = FindWidthController(owner);
    TaskbarGeometry original{};
    if (!ReadTaskbarGeometry(bar, owner, original) || !IsCompatibleLayout(original, endpoint)) {
        return fail(L"A compatible left-side taskbar layout was not found.");
    }
    if (!endpoint) {
        const auto result = connect(owner);
        if (FAILED(result)) {
            std::printf("Explorer XAML diagnostics could not connect: 0x%08lX\n",
                        static_cast<unsigned long>(result));
            return fail(L"Could not connect to Explorer. Check that the helper DLL is next to the app.");
        }
        for (int attempt = 0; attempt < 30 && !endpoint; ++attempt) {
            Sleep(100);
            endpoint = FindWidthController(owner);
        }
    }
    if (!endpoint) {
        return fail(L"Could not find a compatible taskbar and notification area.");
    }
    const auto state = SendCommand(endpoint, owner, WidthCommand::status);
    // A Startup shortcut may launch late, after the user has chosen a size.
    if (startup && state >= 2) return 0;
    if (!state) return fail(L"Explorer did not respond.");
    if (state == 3 && (!keep || !original.Matches(width))) {
        return fail(L"A preview is already running. Wait for it to finish.");
    }
    if (state == 2 && (!keep || !original.Matches(width))) {
        if (!SendCommand(endpoint, owner, WidthCommand::restore) ||
            !AwaitWidth(bar, owner, stockWidth, &original, geometry)) {
            return fail(L"Could not restore the previous size before switching.");
        }
    }
    wchar_t eventName[80]{};
    if (!TrialEventName(owner, eventName)) return fail(L"Could not find the preview timer.");
    struct RestoreSignal {
        HANDLE handle;
        ~RestoreSignal() { if (handle) CloseHandle(handle); }
    } restoreSignal{OpenEventW(SYNCHRONIZE, FALSE, eventName)};
    if (!restoreSignal.handle) {
        return fail(L"The preview timer is unavailable.");
    }
    if (recoveryOwner && ReadStartupWidth(true) != width) return 0;
    const auto previewDeadline = GetTickCount64() + trialDurationMs;
    const auto applyResult = SendCommand(endpoint, owner,
                                        keep ? WidthCommand::keep : WidthCommand::apply, width);
    if (applyResult != 1 ||
        !AwaitWidth(bar, owner, width, &original, geometry)) {
        const bool restored = SendCommand(endpoint, owner, WidthCommand::restore) &&
                              AwaitWidth(bar, owner, stockWidth, nullptr, geometry);
        return fail(restored ? L"This taskbar did not accept the requested size. The original width was restored."
                             : L"Could not verify the requested width. Choose Windows default or sign out.");
    }
    std::printf("Applied and verified %ld DIP.\n", width);
    if (geometry.count > 1) PrintWidthStatus(geometry, true);
    if (keep) {
        if (rememberPreset) return remember(width, owner);
        if (feedback && feedback->clearStartupOnApply && !RemoveStartupShortcut()) {
            return fail(L"The width was applied, but the sign-in shortcut could not be removed.");
        }
        std::puts("Size kept until restore or Explorer restarts.");
        return 0;
    }
    std::printf("The trial restores automatically after %lu seconds.\n", trialDurationMs / 1000);
    std::fflush(stdout);
    if (feedback && feedback->previewStarted) {
        feedback->previewStarted(feedback->context, previewDeadline);
    }
    const HANDLE cancel = feedback ? feedback->cancelPreview : nullptr;
    bool signaled = false;
    if (cancel) {
        // Keep the command lock until this preview finishes so a cancel cannot
        // accidentally restore a width applied by a different client.
        const HANDLE signals[]{restoreSignal.handle, cancel};
        const DWORD signal = WaitForMultipleObjects(ARRAYSIZE(signals), signals, FALSE, trialDurationMs + 4000);
        if (signal == WAIT_OBJECT_0 + 1) {
            if (SendCommand(endpoint, owner, WidthCommand::restore) &&
                AwaitWidth(bar, owner, stockWidth, &original, geometry)) return 0;
            return fail(L"Could not verify cancellation. Choose Windows default to restore the width.");
        }
        signaled = signal == WAIT_OBJECT_0;
    } else {
        // Let a separate restore command end a command-line trial early.
        release.Drop();
        signaled = WaitForSingleObject(restoreSignal.handle, trialDurationMs + 4000) == WAIT_OBJECT_0;
    }
    if (signaled && SendCommand(endpoint, owner, WidthCommand::status) == 2 &&
        AwaitWidth(bar, owner, width, &original, geometry)) {
        std::puts("Preview finished; the selected size was kept.");
        return 0;
    }
    if (signaled && AwaitWidth(bar, owner, stockWidth, &original, geometry)) {
        std::puts("Timed trial finished; original taskbar geometry verified.");
        PrintWidthStatus(geometry, false);
        return 0;
    }
    // Explorer owns the timer. A late preview waiter must not undo a newer width command.
    return fail(L"Could not verify the end of the preview. Choose Windows default if the width is still active.");
}
}
