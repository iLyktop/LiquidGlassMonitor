using System;
using System.IO;
using System.Runtime.InteropServices;

namespace LiquidGlassMonitor.Services;

public sealed class NvmlService : IDisposable
{
    [StructLayout(LayoutKind.Sequential)]
    private struct NvmlUtilization
    {
        public uint gpu;
        public uint memory;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct NvmlMemory
    {
        public ulong total;
        public ulong free;
        public ulong used;
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int InitDelegate();
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int ShutdownDelegate();
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int GetHandleByIndexDelegate(uint index, out nint device);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int GetUtilizationDelegate(nint device, out NvmlUtilization util);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int GetMemoryInfoDelegate(nint device, out NvmlMemory mem);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int GetTempDelegate(nint device, int sensorType, out uint temp);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int GetPowerDelegate(nint device, out uint powerMw);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int GetNameDelegate(nint device, byte[] name, uint length);

    private nint _lib;
    private nint _device;
    private ShutdownDelegate? _shutdown;
    private GetUtilizationDelegate? _getUtil;
    private GetMemoryInfoDelegate? _getMem;
    private GetTempDelegate? _getTemp;
    private GetPowerDelegate? _getPower;

    public bool IsAvailable => _device != IntPtr.Zero;
    public string GpuName { get; private set; } = string.Empty;

    public NvmlService()
    {
        if (!OperatingSystem.IsWindows()) return;
        TryInit();
    }

    private void TryInit()
    {
        try
        {
            if (!NativeLibrary.TryLoad("nvml.dll", out _lib))
            {
                string fallback = @"C:\Program Files\NVIDIA Corporation\NVSMI\nvml.dll";
                if (!File.Exists(fallback) || !NativeLibrary.TryLoad(fallback, out _lib))
                {
                    return;
                }
            }

            if (!TryGetExport<InitDelegate>("nvmlInit_v2", out var init)
                && !TryGetExport("nvmlInit", out init))
            {
                return;
            }
            if (init == null || init() != 0) return;

            TryGetExport("nvmlShutdown", out _shutdown);
            if (!TryGetExport<GetHandleByIndexDelegate>("nvmlDeviceGetHandleByIndex_v2", out var getHandle)
                && !TryGetExport("nvmlDeviceGetHandleByIndex", out getHandle))
            {
                return;
            }
            if (getHandle == null || getHandle(0, out _device) != 0 || _device == IntPtr.Zero)
            {
                return;
            }

            TryGetExport("nvmlDeviceGetUtilizationRates", out _getUtil);
            TryGetExport("nvmlDeviceGetMemoryInfo", out _getMem);
            TryGetExport("nvmlDeviceGetTemperature", out _getTemp);
            TryGetExport("nvmlDeviceGetPowerUsage", out _getPower);

            if (TryGetExport<GetNameDelegate>("nvmlDeviceGetName", out var getName) && getName != null)
            {
                var buf = new byte[96];
                if (getName(_device, buf, (uint)buf.Length) == 0)
                {
                    int nul = Array.IndexOf(buf, (byte)0);
                    GpuName = System.Text.Encoding.ASCII.GetString(buf, 0, nul >= 0 ? nul : buf.Length).Trim();
                }
            }
        }
        catch
        {
            _device = IntPtr.Zero;
        }
    }

    private bool TryGetExport<T>(string name, out T? del) where T : Delegate
    {
        del = null;
        if (_lib != IntPtr.Zero && NativeLibrary.TryGetExport(_lib, name, out nint addr) && addr != IntPtr.Zero)
        {
            del = Marshal.GetDelegateForFunctionPointer<T>(addr);
            return true;
        }
        return false;
    }

    public bool TrySample(out double gpuUsagePercent, out ulong vramUsedBytes, out ulong vramTotalBytes, out double? tempC, out double? powerWatts)
    {
        gpuUsagePercent = 0;
        vramUsedBytes = 0;
        vramTotalBytes = 0;
        tempC = null;
        powerWatts = null;
        if (_device == IntPtr.Zero) return false;

        bool gotAny = false;
        try
        {
            if (_getUtil != null && _getUtil(_device, out var util) == 0)
            {
                gpuUsagePercent = Math.Clamp(util.gpu, 0u, 100u);
                gotAny = true;
            }
            if (_getMem != null && _getMem(_device, out var mem) == 0)
            {
                vramUsedBytes = mem.used;
                vramTotalBytes = mem.total;
                gotAny = true;
            }
            if (_getTemp != null && _getTemp(_device, 0, out uint t) == 0)
            {
                tempC = t;
            }
            if (_getPower != null && _getPower(_device, out uint mw) == 0)
            {
                powerWatts = mw / 1000.0;
            }
        }
        catch
        {
        }
        return gotAny;
    }

    public void Dispose()
    {
        try
        {
            if (_device != IntPtr.Zero)
            {
                _shutdown?.Invoke();
            }
        }
        catch
        {
        }
        _device = IntPtr.Zero;
        if (_lib != IntPtr.Zero)
        {
            try { NativeLibrary.Free(_lib); } catch { }
            _lib = IntPtr.Zero;
        }
    }
}
