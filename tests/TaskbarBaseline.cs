// One-shot, read-only snapshot of taskbar and work-area geometry.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;

namespace TaskbarResize
{
    public static class Baseline
    {
        private const int PerMonitorAware = 2;
        private static readonly IntPtr PerMonitorAwareV2 = new IntPtr(-4);

        [StructLayout(LayoutKind.Sequential)]
        private struct Rect
        {
            public int Left, Top, Right, Bottom;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct MonitorInfo
        {
            public uint Size;
            public Rect Monitor, Work;
            public uint Flags;
        }

        private sealed class Measurement
        {
            public string ClassName;
            public Rect Taskbar, Monitor, Work;
            public uint Dpi;
        }

        [DllImport("user32.dll", SetLastError = true)]
        private static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);

        [DllImport("user32.dll")]
        private static extern IntPtr GetShellWindow();

        [DllImport("user32.dll")]
        private static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);

        private delegate bool EnumWindowsProc(IntPtr window, IntPtr state);

        [DllImport("user32.dll")]
        private static extern bool EnumWindows(EnumWindowsProc callback, IntPtr state);

        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        private static extern int GetClassName(IntPtr window, StringBuilder className, int capacity);

        [DllImport("user32.dll", SetLastError = true)]
        private static extern bool GetWindowRect(IntPtr window, out Rect bounds);

        [DllImport("user32.dll")]
        private static extern IntPtr MonitorFromWindow(IntPtr window, uint flags);

        [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern bool GetMonitorInfo(IntPtr monitor, ref MonitorInfo info);

        [DllImport("user32.dll")]
        private static extern IntPtr GetWindowDpiAwarenessContext(IntPtr window);

        [DllImport("user32.dll")]
        private static extern int GetAwarenessFromDpiAwarenessContext(IntPtr context);

        [DllImport("user32.dll")]
        private static extern uint GetDpiForWindow(IntPtr window);

        private static Measurement[] Read()
        {
            IntPtr shell = GetShellWindow();
            uint shellProcess;
            if (shell == IntPtr.Zero || GetWindowThreadProcessId(shell, out shellProcess) == 0)
                throw new InvalidOperationException("The desktop shell is unavailable.");

            IntPtr previousContext = SetThreadDpiAwarenessContext(PerMonitorAwareV2);
            if (previousContext == IntPtr.Zero)
                throw new Win32Exception(Marshal.GetLastWin32Error());

            try
            {
                var windows = new List<KeyValuePair<IntPtr, string>>();
                var className = new StringBuilder(64);
                bool enumerated = EnumWindows(delegate(IntPtr window, IntPtr state)
                {
                    uint process;
                    if (GetWindowThreadProcessId(window, out process) != 0 &&
                        process == shellProcess &&
                        GetClassName(window, className, className.Capacity) != 0)
                    {
                        string name = className.ToString();
                        if (name == "Shell_TrayWnd" || name == "Shell_SecondaryTrayWnd")
                            windows.Add(new KeyValuePair<IntPtr, string>(window, name));
                    }
                    return true;
                }, IntPtr.Zero);
                if (!enumerated || !windows.Exists(window => window.Value == "Shell_TrayWnd"))
                    throw new InvalidOperationException("The primary taskbar is unavailable.");

                var measurements = new List<Measurement>();
                foreach (var window in windows)
                {
                    IntPtr monitor = MonitorFromWindow(window.Key, 0);
                    var info = new MonitorInfo { Size = (uint)Marshal.SizeOf(typeof(MonitorInfo)) };
                    Rect bounds;
                    if (monitor == IntPtr.Zero || !GetMonitorInfo(monitor, ref info) ||
                        !GetWindowRect(window.Key, out bounds))
                        throw new InvalidOperationException("Could not measure " + window.Value + ".");

                    // A system-aware window reports system DPI even on a different monitor.
                    uint dpi = GetAwarenessFromDpiAwarenessContext(GetWindowDpiAwarenessContext(window.Key))
                        == PerMonitorAware ? GetDpiForWindow(window.Key) : 0;
                    measurements.Add(new Measurement {
                        ClassName = window.Value, Taskbar = bounds,
                        Monitor = info.Monitor, Work = info.Work, Dpi = dpi
                    });
                }
                return measurements.ToArray();
            }
            finally
            {
                SetThreadDpiAwarenessContext(previousContext);
            }
        }

        public static int Main()
        {
            Measurement[] measurements;
            try
            {
                measurements = Read();
            }
            catch (Exception error)
            {
                Console.Error.WriteLine(error.Message);
                return 1;
            }

            var culture = CultureInfo.InvariantCulture;
            Console.WriteLine("Taskbar,MonitorLeft,MonitorTop,Dpi,BarWidthPx,BarWidthDip,BarLeft,BarRight,WorkAreaLeft,WorkAreaWidthPx,LeftInsetPx");
            foreach (var measurement in measurements)
            {
                int width = measurement.Taskbar.Right - measurement.Taskbar.Left;
                string dpi = measurement.Dpi == 0 ? "" : measurement.Dpi.ToString(culture);
                string widthDip = measurement.Dpi == 0 ? "" :
                    (width * 96.0 / measurement.Dpi).ToString("0.##", culture);
                Console.WriteLine(string.Format(culture,
                    "{0},{1},{2},{3},{4},{5},{6},{7},{8},{9},{10}",
                    measurement.ClassName, measurement.Monitor.Left, measurement.Monitor.Top,
                    dpi, width, widthDip, measurement.Taskbar.Left, measurement.Taskbar.Right,
                    measurement.Work.Left, measurement.Work.Right - measurement.Work.Left,
                    measurement.Work.Left - measurement.Monitor.Left));
            }

            return 0;
        }
    }
}
