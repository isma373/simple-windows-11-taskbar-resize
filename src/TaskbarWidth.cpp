// Shared entry points for the desktop app and Explorer helper.
#include <Windows.h>
#include <OCIdl.h>
#include <inspectable.h>
#include <tlhelp32.h>
#include <xamlom.h>
#include <wrl/client.h>

#include <cstdio>
#include <cwchar>
#include <new>

#include "TaskbarWidthPresets.h"
#include "TaskbarCompatibility.h"
#include "WidthProtocol.h"
#include "WidthGeometry.h"

#ifdef TASKBAR_DIAGNOSTICS_DLL
#include "ExplorerObserver.h"
#endif

namespace {
constexpr GUID probeClass = {0x978eeea5, 0x261d, 0x4524,
                             {0x87, 0x0d, 0x73, 0x33, 0x4e, 0x41, 0x14, 0x49}};

bool IsSupportedHost() noexcept {
#ifdef TASKBAR_SANDBOX_TEST
    wchar_t user[128]{};
    DWORD size = ARRAYSIZE(user);
    if (!GetUserNameW(user, &size) || _wcsicmp(user, L"WDAGUtilityAccount") != 0) {
        return false;
    }
#endif

    USHORT processMachine = 0;
    USHORT nativeMachine = 0;
    return IsWow64Process2(GetCurrentProcess(), &processMachine, &nativeMachine) &&
           nativeMachine == IMAGE_FILE_MACHINE_AMD64;
}

#ifndef TASKBAR_SANDBOX_TEST
bool IsCurrentSessionExplorer(DWORD processId) noexcept {
    DWORD currentSession = 0;
    DWORD targetSession = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &currentSession) ||
        !ProcessIdToSessionId(processId, &targetSession) ||
        currentSession == 0 || targetSession != currentSession) return false;

    wchar_t expected[MAX_PATH]{};
    const auto length = GetWindowsDirectoryW(expected, ARRAYSIZE(expected));
    if (length == 0 || length >= ARRAYSIZE(expected) ||
        wcscat_s(expected, L"\\explorer.exe") != 0) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process) return false;
    wchar_t executable[MAX_PATH]{};
    DWORD size = ARRAYSIZE(executable);
    const bool found = QueryFullProcessImageNameW(process, 0, executable, &size);
    CloseHandle(process);
    return found && _wcsicmp(executable, expected) == 0;
}
#endif

#ifdef TASKBAR_DIAGNOSTICS_DLL
class ProbeSite final : public IObjectWithSite {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (iid != IID_IUnknown && iid != IID_IObjectWithSite) return E_NOINTERFACE;
        *object = static_cast<IObjectWithSite*>(this);
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&references_); }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG remaining = InterlockedDecrement(&references_);
        if (!remaining) delete this;
        return remaining;
    }

    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* site) override {
        site_ = site;
        if (!site) return S_OK;

        Microsoft::WRL::ComPtr<IXamlDiagnostics> diagnostics;
        Microsoft::WRL::ComPtr<IVisualTreeService> tree;
        const HRESULT diagnosticsResult = site_.As(&diagnostics);
        const HRESULT treeResult = site_.As(&tree);
        if (FAILED(diagnosticsResult)) return diagnosticsResult;
        if (FAILED(treeResult)) return treeResult;
        return StartExplorerObserver(site);
    }

    HRESULT STDMETHODCALLTYPE GetSite(REFIID iid, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        return site_ ? site_->QueryInterface(iid, object) : E_FAIL;
    }

private:
    LONG references_ = 1;
    Microsoft::WRL::ComPtr<IUnknown> site_;
};

class ProbeFactory final : public IClassFactory {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (iid != IID_IUnknown && iid != IID_IClassFactory) return E_NOINTERFACE;
        *object = static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&references_); }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG remaining = InterlockedDecrement(&references_);
        if (!remaining) delete this;
        return remaining;
    }

    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* probe = new (std::nothrow) ProbeSite;
        if (!probe) return E_OUTOFMEMORY;
        const HRESULT result = probe->QueryInterface(iid, object);
        probe->Release();
        return result;
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }

private:
    LONG references_ = 1;
};
#endif
}

#ifdef TASKBAR_DIAGNOSTICS_DLL
STDAPI DllGetClassObject(
    REFCLSID clsid, REFIID iid, void** object) {
    if (!object) return E_POINTER;
    *object = nullptr;
    DWORD shellProcess = 0;
    GetWindowThreadProcessId(GetShellWindow(), &shellProcess);
    if (clsid != probeClass || shellProcess != GetCurrentProcessId() || !IsSupportedHost()) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }
#ifndef TASKBAR_SANDBOX_TEST
    if (!IsCurrentSessionExplorer(shellProcess)) return CLASS_E_CLASSNOTAVAILABLE;
#endif
    auto* factory = new (std::nothrow) ProbeFactory;
    if (!factory) return E_OUTOFMEMORY;
    const HRESULT result = factory->QueryInterface(iid, object);
    factory->Release();
    return result;
}
#else
HRESULT ConnectExplorerDiagnostics(DWORD shellProcess) {
    wchar_t dllPath[MAX_PATH]{};
    const auto pathLength = GetModuleFileNameW(nullptr, dllPath, ARRAYSIZE(dllPath));
    if (pathLength == 0 || pathLength >= ARRAYSIZE(dllPath)) return E_FAIL;
    const auto separator = std::wcsrchr(dllPath, L'\\');
    if (!separator || wcscpy_s(separator + 1, ARRAYSIZE(dllPath) - (separator + 1 - dllPath),
                               L"TaskbarWidthExplorer.dll") != 0) return E_FAIL;

    const HMODULE xaml = LoadLibraryExW(L"Windows.UI.Xaml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!xaml) return HRESULT_FROM_WIN32(GetLastError());

    const auto initialize = reinterpret_cast<decltype(&InitializeXamlDiagnosticsEx)>(
        GetProcAddress(xaml, "InitializeXamlDiagnosticsEx"));
    HRESULT result = E_NOTIMPL;
    if (initialize) {
        for (int attempt = 1; attempt <= 4; ++attempt) {
            wchar_t connection[32]{};
            swprintf_s(connection, L"VisualDiagConnection%d", attempt);
            result = initialize(connection, shellProcess, L"", dllPath,
                                probeClass, nullptr);
            if (result != HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) break;
        }
    }
    FreeLibrary(xaml);
    return result;
}

bool FindShellTaskbar(HWND& bar, DWORD& shellProcess) noexcept {
    bar = FindWindowW(L"Shell_TrayWnd", nullptr);
    DWORD taskbarProcess = 0;
    return GetWindowThreadProcessId(GetShellWindow(), &shellProcess) &&
           GetWindowThreadProcessId(bar, &taskbarProcess) && taskbarProcess == shellProcess;
}

bool HasQualifiedTaskbar(DWORD shellProcess) noexcept {
    using namespace Microsoft::WRL::Wrappers;
    // Explorer can load or unload modules during a snapshot. Limit retries to this call.
    for (int attempt = 0; attempt < 3; ++attempt) {
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, shellProcess);
        if (snapshot == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_BAD_LENGTH) continue;
            return false;
        }
        HandleT<HandleTraits::HANDLETraits> modules(snapshot);
        MODULEENTRY32W module{};
        module.dwSize = sizeof(module);
        for (BOOL found = Module32FirstW(modules.Get(), &module); found;
             found = Module32NextW(modules.Get(), &module)) {
            if (_wcsicmp(module.szModule, taskbarModuleName) == 0) {
                return MatchesQualifiedTaskbarFile(module.szExePath);
            }
        }
        return false;
    }
    return false;
}

#include "TaskbarWidthStartup.h"
#include "WidthCommands.h"
#include "ExplorerRecovery.h"
#include "WidthSettings.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;
    int result = 0;
    if (argc == 1) {
        result = ShowWidthSettings(instance);
    } else if (argc == 3 && std::wcscmp(argv[1], L"startup") == 0 &&
               IsWidthPreset(ParseWidthPreset(argv[2]))) {
        result = RunRecovery(instance, argc, argv, 0);
    } else if (argc == 3 && std::wcscmp(argv[1], L"watch") == 0) {
        wchar_t* end = nullptr;
        const DWORD owner = std::wcstoul(argv[2], &end, 10);
        result = owner && !*end ? RunRecovery(instance, argc, argv, owner) : 2;
    } else {
        result = RunWidthCommand(argc, argv, ConnectExplorerDiagnostics);
    }
    LocalFree(argv);
    return result;
}
#endif
