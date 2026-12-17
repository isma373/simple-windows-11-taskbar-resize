# Simple Windows 11 TaskBar resize

Simple Windows 11 TaskBar resize is a portable utility for narrowing the native left-side Windows taskbar. Version 0.4.1 is a compatibility preview.

![Three equal screens show a left taskbar narrowing from the Windows default of 160 DIP to 120 and 90 DIP. The available work area grows as the taskbar narrows.](assets/taskbar-widths.png)

![The app window showing six selectable taskbar-width diagrams, with 90 DIP selected.](assets/taskbar-front-end.png)

## Run it

1. Download `TaskbarWidth-0.4.1-x64.zip` from [Releases](https://github.com/isma373/simple-windows-11-taskbar-resize/releases) and extract it to a folder you can keep. Keep `TaskbarWidth.exe` and `TaskbarWidthExplorer.dll` together.
2. Open `TaskbarWidth.exe` and select **70**, **80**, **90**, **100**, **110**, or **120** DIP (Windows logical pixels). The diagrams show how much space each width leaves for your windows. Click a diagram or its number to select it.
3. Use **Preview** to try the size for up to 15 seconds. Click **Cancel preview** or press **Esc** to end it early. Either way, Windows returns to its default width and the saved sign-in choice is preserved.
4. Click **Keep this size** to apply it for this session. To have it reapplied automatically, check **Apply at sign-in and after Explorer restarts** before clicking **Keep this size**.
5. To undo the change, click **Windows default (160)**. The original width is 160 DIP for the supported labeled taskbar. This button also removes the sign-in shortcut and stops recovery. If Windows is still using the helper DLL, sign out before deleting the extracted folder.

## Compatibility

The desktop release supports native x64 Windows 11 with two left-side taskbars and labels enabled. It checks the layout and the fingerprint of Explorer's `Taskbar.View.dll`. The Explorer helper checks the fingerprint and the width data before changing it in memory. An update that keeps the same taskbar component and layout needs no new app release. If the app cannot verify the component or layout, it disables resizing and explains why. Both displays were tested at 100% scaling.

The app runs under your Windows account and works offline. When automatic startup is enabled, your Startup folder contains a shortcut to the portable executable. One background instance waits for Explorer and reapplies the saved width when a compatible taskbar returns after a restart. Closing the settings window leaves recovery running. After three recovery attempts within one minute, recovery pauses until you save the width again or sign in again. The helper DLL stays loaded inside the current Explorer process until Explorer exits. No Windows system files are changed.

If you move the app, reopen it from the new location and save the width with **Apply at sign-in and after Explorer restarts** checked. To stop automatic startup and recovery without opening the app, delete **Taskbar Width Controller** from `shell:startup`. If a width is already applied, sign out and back in to restore the stock width.

## Verify the download

This preview is unsigned. Windows may show a SmartScreen warning or block it under your security settings. Check the source of the download before running it. The SHA-256 checksum lets you verify that your copy matches the published ZIP. It does not identify the publisher.

```powershell
Get-FileHash .\TaskbarWidth-0.4.1-x64.zip -Algorithm SHA256
```

Compare the result with `SHA256SUMS.txt`. A separate source ZIP contains the code, build scripts, and test tools for this version.

## Build and package

Build from source on Windows with Microsoft Visual Studio 2022 Build Tools, MSVC x64 C++ tools, and Windows SDK 10.0.26100.0. The portable ZIP already contains the compiled app and requires none of those build tools.

```powershell
.\Build.cmd
powershell -NoProfile -ExecutionPolicy RemoteSigned -File .\Package.ps1
```

`Build.cmd` creates the EXE and DLL in `build\app`. `Package.ps1` writes the binary ZIP, source ZIP, and checksum list to `dist`. `Build.cmd sandbox` builds a separate test copy in `build\sandbox` for the x64 Windows Sandbox guest. It uses the same taskbar component check as the desktop app and can test a single display.

For distribution, use the ZIP and checksum from a single build, provide the matching source for review, and describe the exact compatibility limits above.

## License

Copyright © 2026 isma373. This project is available under the [MIT License](LICENSE). Keep the copyright and license notices with copies or substantial portions of the software.
