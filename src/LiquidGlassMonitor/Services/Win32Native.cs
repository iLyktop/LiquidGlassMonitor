using System;
using System.Runtime.InteropServices;
using System.Text;

namespace LiquidGlassMonitor.Services;

public static class Win32Native
{
    public const int GWL_EXSTYLE = -20;
    public const long WS_EX_TRANSPARENT = 0x00000020L;
    public const long WS_EX_TOOLWINDOW = 0x00000080L;
    public const long WS_EX_LAYERED = 0x00080000L;
    public const long WS_EX_NOACTIVATE = 0x08000000L;
    public const uint MONITOR_DEFAULTTONEAREST = 2u;

    [StructLayout(LayoutKind.Sequential)]
    public struct POINT
    {
        public int X;
        public int Y;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct RECT
    {
        public int Left;
        public int Top;
        public int Right;
        public int Bottom;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct MONITORINFO
    {
        public uint cbSize;
        public RECT rcMonitor;
        public RECT rcWork;
        public uint dwFlags;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct FILETIME
    {
        public uint dwLowDateTime;
        public uint dwHighDateTime;

        public ulong ToUInt64() => ((ulong)dwHighDateTime << 32) | dwLowDateTime;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct MEMORYSTATUSEX
    {
        public uint dwLength;
        public uint dwMemoryLoad;
        public ulong ullTotalPhys;
        public ulong ullAvailPhys;
        public ulong ullTotalPageFile;
        public ulong ullAvailPageFile;
        public ulong ullTotalVirtual;
        public ulong ullAvailVirtual;
        public ulong ullAvailExtendedVirtual;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct SYSTEM_POWER_STATUS
    {
        public byte ACLineStatus;
        public byte BatteryFlag;
        public byte BatteryLifePercent;
        public byte SystemStatusFlag;
        public int BatteryLifeTime;
        public int BatteryFullLifeTime;
    }

    public static void ApplyToolWindowStyle(nint hwnd, bool clickThrough)
    {
        if (!OperatingSystem.IsWindows() || hwnd == IntPtr.Zero) return;
        try
        {
            long exStyle = GetWindowLongPtrCompat(hwnd, GWL_EXSTYLE).ToInt64();
            exStyle |= WS_EX_TOOLWINDOW;
            if (clickThrough)
            {
                exStyle |= WS_EX_TRANSPARENT;
            }
            else
            {
                exStyle &= ~WS_EX_TRANSPARENT;
            }
            SetWindowLongPtrCompat(hwnd, GWL_EXSTYLE, new IntPtr(exStyle));
        }
        catch
        {
        }
    }

    public static bool TryGetCursorPos(out int x, out int y)
    {
        x = 0;
        y = 0;
        if (!OperatingSystem.IsWindows()) return false;
        try
        {
            if (GetCursorPos(out var pt))
            {
                x = pt.X;
                y = pt.Y;
                return true;
            }
        }
        catch
        {
        }
        return false;
    }

    public static bool TryGetWorkAreaForPoint(int x, int y, out RECT workArea)
    {
        workArea = default;
        if (!OperatingSystem.IsWindows()) return false;
        try
        {
            var hMon = MonitorFromPoint(new POINT { X = x, Y = y }, MONITOR_DEFAULTTONEAREST);
            if (hMon == IntPtr.Zero) return false;
            var mi = new MONITORINFO { cbSize = (uint)Marshal.SizeOf<MONITORINFO>() };
            if (GetMonitorInfoW(hMon, ref mi))
            {
                workArea = mi.rcWork;
                return true;
            }
        }
        catch
        {
        }
        return false;
    }

    public static bool TryGetSystemTimes(out ulong idle, out ulong kernel, out ulong user)
    {
        idle = kernel = user = 0;
        if (!OperatingSystem.IsWindows()) return false;
        try
        {
            if (GetSystemTimes(out var i, out var k, out var u))
            {
                idle = i.ToUInt64();
                kernel = k.ToUInt64();
                user = u.ToUInt64();
                return true;
            }
        }
        catch
        {
        }
        return false;
    }

    public static bool TryGetMemoryStatus(out MEMORYSTATUSEX status)
    {
        status = new MEMORYSTATUSEX { dwLength = (uint)Marshal.SizeOf<MEMORYSTATUSEX>() };
        if (!OperatingSystem.IsWindows()) return false;
        try
        {
            return GlobalMemoryStatusEx(ref status);
        }
        catch
        {
            return false;
        }
    }

    public static bool TryGetPowerStatus(out SYSTEM_POWER_STATUS status)
    {
        status = default;
        if (!OperatingSystem.IsWindows()) return false;
        try
        {
            return GetSystemPowerStatus(out status);
        }
        catch
        {
            return false;
        }
    }

    private static IntPtr GetWindowLongPtrCompat(nint hWnd, int nIndex)
        => IntPtr.Size == 8 ? GetWindowLongPtrW(hWnd, nIndex) : new IntPtr(GetWindowLongW(hWnd, nIndex));

    private static IntPtr SetWindowLongPtrCompat(nint hWnd, int nIndex, IntPtr dwNewLong)
        => IntPtr.Size == 8 ? SetWindowLongPtrW(hWnd, nIndex, dwNewLong) : new IntPtr(SetWindowLongW(hWnd, nIndex, dwNewLong.ToInt32()));

    [DllImport("user32.dll", EntryPoint = "GetWindowLongPtrW")] private static extern IntPtr GetWindowLongPtrW(nint hWnd, int nIndex);
    [DllImport("user32.dll", EntryPoint = "GetWindowLongW")] private static extern int GetWindowLongW(nint hWnd, int nIndex);
    [DllImport("user32.dll", EntryPoint = "SetWindowLongPtrW")] private static extern IntPtr SetWindowLongPtrW(nint hWnd, int nIndex, IntPtr dwNewLong);
    [DllImport("user32.dll", EntryPoint = "SetWindowLongW")] private static extern int SetWindowLongW(nint hWnd, int nIndex, int dwNewLong);
    [DllImport("user32.dll")] private static extern bool GetCursorPos(out POINT lpPoint);
    [DllImport("user32.dll")] private static extern nint MonitorFromPoint(POINT pt, uint dwFlags);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern bool GetMonitorInfoW(nint hMonitor, ref MONITORINFO lpmi);
    [DllImport("kernel32.dll")] private static extern bool GetSystemTimes(out FILETIME lpIdleTime, out FILETIME lpKernelTime, out FILETIME lpUserTime);
    [DllImport("kernel32.dll")] private static extern bool GlobalMemoryStatusEx(ref MEMORYSTATUSEX lpBuffer);
    [DllImport("kernel32.dll")] private static extern bool GetSystemPowerStatus(out SYSTEM_POWER_STATUS lpSystemPowerStatus);

    // Registry-based auto-start without extra NuGet dependencies
    private static readonly nint HKEY_CURRENT_USER = new(unchecked((int)0x80000001));
    private const uint KEY_READ = 0x20019;
    private const uint KEY_SET_VALUE = 0x0002;
    private const uint REG_SZ = 1;
    private const string RunSubKey = @"Software\Microsoft\Windows\CurrentVersion\Run";
    private const string ValueName = "LiquidGlassMonitor";

    public static bool GetAutoStartEnabled()
    {
        if (!OperatingSystem.IsWindows()) return false;
        nint hKey = IntPtr.Zero;
        try
        {
            if (RegOpenKeyExW(HKEY_CURRENT_USER, RunSubKey, 0, KEY_READ, out hKey) != 0) return false;
            uint type = 0;
            uint size = 1024;
            var buf = new byte[size];
            return RegQueryValueExW(hKey, ValueName, IntPtr.Zero, ref type, buf, ref size) == 0 && size > 2;
        }
        catch
        {
            return false;
        }
        finally
        {
            if (hKey != IntPtr.Zero) RegCloseKey(hKey);
        }
    }

    public static void SetAutoStartEnabled(bool enabled)
    {
        if (!OperatingSystem.IsWindows()) return;
        nint hKey = IntPtr.Zero;
        try
        {
            if (RegOpenKeyExW(HKEY_CURRENT_USER, RunSubKey, 0, KEY_SET_VALUE, out hKey) != 0) return;
            if (!enabled)
            {
                RegDeleteValueW(hKey, ValueName);
                return;
            }
            string? exePath = Environment.ProcessPath;
            if (string.IsNullOrWhiteSpace(exePath)) return;
            string cmd = $"\"{exePath}\"";
            byte[] bytes = Encoding.Unicode.GetBytes(cmd + "\0");
            RegSetValueExW(hKey, ValueName, 0, REG_SZ, bytes, (uint)bytes.Length);
        }
        catch
        {
        }
        finally
        {
            if (hKey != IntPtr.Zero) RegCloseKey(hKey);
        }
    }

    [DllImport("advapi32.dll", CharSet = CharSet.Unicode)] private static extern int RegOpenKeyExW(nint hKey, string lpSubKey, uint ulOptions, uint samDesired, out nint phkResult);
    [DllImport("advapi32.dll", CharSet = CharSet.Unicode)] private static extern int RegSetValueExW(nint hKey, string lpValueName, uint reserved, uint dwType, byte[] lpData, uint cbData);
    [DllImport("advapi32.dll", CharSet = CharSet.Unicode)] private static extern int RegDeleteValueW(nint hKey, string lpValueName);
    [DllImport("advapi32.dll", CharSet = CharSet.Unicode)] private static extern int RegQueryValueExW(nint hKey, string lpValueName, nint lpReserved, ref uint lpType, byte[] lpData, ref uint lpcbData);
    [DllImport("advapi32.dll")] private static extern int RegCloseKey(nint hKey);
}
