# Testing

`TaskbarBaseline.cs` is a read-only Win32 geometry probe. It reports the width and work-area inset of each native taskbar. Compile it with the installed Windows .NET Framework C# compiler if you need machine-readable measurements.

`TaskbarSandbox.wsb` starts an offline Windows Sandbox session. It does not map host folders by default. To test a packaged build there, work with a copy of the configuration and map only the folder containing the two test binaries as read-only. Build those binaries with `Build.cmd sandbox`. In the guest, enable a native left taskbar with labels before launching the app.

For a release smoke test, open the dialog from the extracted ZIP on a supported PC. Preview 70 DIP and cancel early. Preview 80 DIP and let the timer finish. Check that both previews release the work area back to Windows default and preserve any saved width. Keep a width, confirm the tray and window maximization on both displays, then click **Windows default (160)**. On an unsupported build, the width controls should be unavailable.

In the Sandbox guest, save a width with **Apply at sign-in and after Explorer restarts** selected. Close the settings window and restart the guest Explorer. Verify the width and work-area inset on the new taskbar. Repeated notifications from the same Explorer should preserve the current width. After three recoveries within one minute, the next restart should keep the default width until you save again. Verify that **Windows default (160)** removes the Startup shortcut and stops recovery. Also test deleting the shortcut during a restart and confirm that the new Explorer remains at its default width.
