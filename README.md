# Simple Windows 11 TaskBar resize

Simple Windows 11 TaskBar resize is a portable utility for narrowing the native left-side Windows taskbar. Version 0.2.0 is a compatibility preview.

## Run it

1. Download `TaskbarWidth-0.2.0-x64.zip` from [Releases](https://github.com/isma373/simple-windows-11-taskbar-resize/releases) and extract it to a folder you can keep. Keep `TaskbarWidth.exe` and `TaskbarWidthExplorer.dll` together.
2. Open `TaskbarWidth.exe` and select **70**, **80**, **90**, **100**, **110**, or **120** DIP (Windows logical pixels).
3. Use **Preview** to try the size for up to 15 seconds. Click **Cancel preview** or press **Esc** to end it early. Either way, Windows returns to its default width and the saved sign-in choice is preserved.
4. Click **Keep this size** to apply it for this session. To keep it across sign-ins, check **Apply this size at sign-in** before clicking **Keep this size**.
5. To undo the change, click **Windows default (160)**. The original width is 160 DIP for the supported labeled taskbar. This button also removes the sign-in shortcut. You can then delete the extracted folder.

## Compatibility

The desktop release is qualified for Windows 11 x64 build **26300.10075**, two displays with native left-side taskbars and labels enabled, and a specific version of `Taskbar.View.dll`. The app checks the Windows build and taskbar layout. The Explorer helper verifies the DLL before changing its in-memory width. Windows updates can require a new release. For the first preview, both displays were tested at 100% scaling.

The app runs under your Windows account and works offline. Closing the window exits the app. If you enable sign-in startup, Windows launches it once from the current user's Startup folder and it exits after applying the size. It does not watch for Explorer restarts. The helper stays loaded inside the current Explorer process until Explorer exits. No Windows system files are changed.

If you move the app after enabling sign-in startup, reopen it from the new location and click **Keep this size** with **Apply this size at sign-in** checked. If the app is unavailable, you can delete **Taskbar Width Controller** from `shell:startup` and sign out and back in to restore the stock width.

## Verify the download

This preview is unsigned. Windows may show a SmartScreen warning or block it under your security settings. Check the source of the download before running it. The SHA-256 checksum lets you verify that your copy matches the published ZIP. It does not identify the publisher.

```powershell
Get-FileHash .\TaskbarWidth-0.2.0-x64.zip -Algorithm SHA256
```

Compare the result with `SHA256SUMS.txt`. A separate source ZIP contains the code, build scripts, and test tools for this version.

## Build and package

Build from source on Windows with Microsoft Visual Studio 2022 Build Tools, MSVC x64 C++ tools, and Windows SDK 10.0.26100.0. The portable ZIP already contains the compiled app and requires none of those build tools.

```powershell
.\Build.cmd
powershell -NoProfile -ExecutionPolicy RemoteSigned -File .\Package.ps1
```

`Build.cmd` creates the EXE and DLL in `build\app`. `Package.ps1` writes the binary ZIP, source ZIP, and checksum list to `dist`. `Build.cmd sandbox` builds a separate test copy in `build\sandbox`. The test copy can run only in the qualified Windows Sandbox guest, build 26100.10075.

For distribution, use the ZIP and checksum from a single build, provide the matching source for review, and describe the exact compatibility limits above.

## License

Copyright © 2026 isma373. This project is available under the [MIT License](LICENSE). Keep the copyright and license notices with copies or substantial portions of the software.
