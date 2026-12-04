#pragma once

#include <ShlObj.h>

namespace {
bool StartupShortcutPath(wchar_t (&path)[MAX_PATH]) noexcept {
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Startup, 0, nullptr, &folder))) return false;
    const bool copied = swprintf_s(path, L"%ls\\Taskbar Width Controller.lnk", folder) > 0;
    CoTaskMemFree(folder);
    return copied;
}

bool RemoveStartupShortcut() noexcept {
    wchar_t path[MAX_PATH]{};
    if (!StartupShortcutPath(path)) return false;
    return DeleteFileW(path) || GetLastError() == ERROR_FILE_NOT_FOUND;
}

class StartupLink {
public:
    StartupLink() noexcept = default;
    ~StartupLink() {
        file.Reset();
        link.Reset();
        if (SUCCEEDED(com_)) CoUninitialize();
    }

    bool Open() noexcept {
        const auto length = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
        return SUCCEEDED(com_) && length > 0 && length < ARRAYSIZE(executable) &&
               StartupShortcutPath(path) &&
               SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                          IID_PPV_ARGS(link.GetAddressOf()))) &&
               SUCCEEDED(link.As(&file));
    }

    wchar_t path[MAX_PATH]{};
    wchar_t executable[MAX_PATH]{};
    Microsoft::WRL::ComPtr<IShellLinkW> link;
    Microsoft::WRL::ComPtr<IPersistFile> file;

private:
    HRESULT com_ = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
};

bool SaveStartupWidth(LONG width) noexcept {
    StartupLink shortcut;
    wchar_t arguments[24]{};
    if (!shortcut.Open() || swprintf_s(arguments, L"startup %ld", width) <= 0 ||
        FAILED(shortcut.link->SetPath(shortcut.executable)) ||
        FAILED(shortcut.link->SetArguments(arguments)) ||
        FAILED(shortcut.link->SetShowCmd(SW_SHOWMINNOACTIVE))) return false;

    // Replace the previous shortcut only after the new shortcut has been saved.
    wchar_t folder[MAX_PATH]{};
    wcscpy_s(folder, shortcut.path);
    auto separator = std::wcsrchr(folder, L'\\');
    if (!separator) return false;
    *separator = L'\0';
    wchar_t temporary[MAX_PATH]{};
    if (!GetTempFileNameW(folder, L"Tbw", 0, temporary)) return false;
    if (SUCCEEDED(shortcut.file->Save(temporary, FALSE)) &&
        MoveFileExW(temporary, shortcut.path, MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(temporary);
    return false;
}

bool StartupWidthStillSaved(LONG width) noexcept {
    StartupLink shortcut;
    wchar_t executable[MAX_PATH]{};
    wchar_t arguments[24]{};
    wchar_t expected[24]{};
    return shortcut.Open() && SUCCEEDED(shortcut.file->Load(shortcut.path, STGM_READ)) &&
           shortcut.link->GetPath(executable, ARRAYSIZE(executable), nullptr, SLGP_RAWPATH) == S_OK &&
           _wcsicmp(executable, shortcut.executable) == 0 &&
           SUCCEEDED(shortcut.link->GetArguments(arguments, ARRAYSIZE(arguments))) &&
           swprintf_s(expected, L"startup %ld", width) > 0 &&
           std::wcscmp(arguments, expected) == 0;
}

LONG ReadStartupWidth() noexcept {
    StartupLink shortcut;
    wchar_t arguments[24]{};
    constexpr wchar_t prefix[] = L"startup ";
    if (!shortcut.Open() || FAILED(shortcut.file->Load(shortcut.path, STGM_READ)) ||
        FAILED(shortcut.link->GetArguments(arguments, ARRAYSIZE(arguments))) ||
        std::wcsncmp(arguments, prefix, ARRAYSIZE(prefix) - 1) != 0) return 0;
    return ParseWidthPreset(arguments + ARRAYSIZE(prefix) - 1);
}

int RememberWidth(LONG width) noexcept {
    if (!SaveStartupWidth(width)) {
        std::puts("Could not save the sign-in shortcut. Your current width is still active.");
        return 1;
    }
    std::printf("Saved %ld DIP to apply automatically at sign-in.\n", width);
    return 0;
}
}
