using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

namespace LiquidGlassMonitor.Services;

public sealed class PdhCounterService : IDisposable
{
    private const uint PDH_FMT_DOUBLE = 0x00000200u;
    private const uint PDH_MORE_DATA = 0x800007D2u;

    [StructLayout(LayoutKind.Sequential)]
    private struct PDH_FMT_COUNTERVALUE
    {
        public uint CStatus;
        public double doubleValue;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct PDH_FMT_COUNTERVALUE_ITEM_W
    {
        public nint szName;
        public PDH_FMT_COUNTERVALUE FmtValue;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct LUID
    {
        public uint LowPart;
        public int HighPart;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private unsafe struct DXGI_ADAPTER_DESC1
    {
        public fixed char Description[128];
        public uint VendorId;
        public uint DeviceId;
        public uint SubSysId;
        public uint Revision;
        public nuint DedicatedVideoMemory;
        public nuint DedicatedSystemMemory;
        public nuint SharedSystemMemory;
        public LUID AdapterLuid;
        public uint Flags;
    }

    private static readonly Guid IID_IDXGIFactory1 = new("770aae78-f26f-4dba-a829-253c83d1b387");

    private nint _query;
    private nint _gpuEngineCounter;
    private nint _gpuMemCounter;
    private nint _diskReadCounter;
    private nint _diskWriteCounter;
    private readonly Dictionary<string, nint> _customCounters = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, double> _customValues = new(StringComparer.OrdinalIgnoreCase);
    private bool _primed;
    private int _ticksSinceGpuRefresh;

    public double GpuUsagePercent { get; private set; }
    public ulong GpuDedicatedUsedBytes { get; private set; }
    public ulong DxgiTotalDedicatedVramBytes { get; private set; }
    public string DxgiGpuName { get; private set; } = string.Empty;
    public double DiskReadBytesPerSec { get; private set; }
    public double DiskWriteBytesPerSec { get; private set; }
    public IReadOnlyDictionary<string, double> CustomValues => _customValues;

    public PdhCounterService()
    {
        if (!OperatingSystem.IsWindows()) return;
        QueryDxgiAdapterInfo();
        InitQuery();
    }

    private void InitQuery()
    {
        try
        {
            if (PdhOpenQueryW(IntPtr.Zero, IntPtr.Zero, out _query) != 0 || _query == IntPtr.Zero)
            {
                return;
            }
            AddBuiltInCounters();
            PdhCollectQueryData(_query);
            _primed = true;
        }
        catch
        {
            CloseQuery();
        }
    }

    private void AddBuiltInCounters()
    {
        if (_query == IntPtr.Zero) return;
        TryAddCounter(@"\GPU Engine(*)\Utilization Percentage", out _gpuEngineCounter);
        TryAddCounter(@"\GPU Adapter Memory(*)\Dedicated Usage", out _gpuMemCounter);
        TryAddCounter(@"\PhysicalDisk(_Total)\Disk Read Bytes/sec", out _diskReadCounter);
        TryAddCounter(@"\PhysicalDisk(_Total)\Disk Write Bytes/sec", out _diskWriteCounter);
    }

    private void RefreshWildcardGpuCounters()
    {
        if (_query == IntPtr.Zero) return;
        try
        {
            if (_gpuEngineCounter != IntPtr.Zero)
            {
                PdhRemoveCounter(_gpuEngineCounter);
                _gpuEngineCounter = IntPtr.Zero;
            }
            if (_gpuMemCounter != IntPtr.Zero)
            {
                PdhRemoveCounter(_gpuMemCounter);
                _gpuMemCounter = IntPtr.Zero;
            }
            TryAddCounter(@"\GPU Engine(*)\Utilization Percentage", out _gpuEngineCounter);
            TryAddCounter(@"\GPU Adapter Memory(*)\Dedicated Usage", out _gpuMemCounter);
            _ticksSinceGpuRefresh = 0;
        }
        catch
        {
        }
    }

    private bool TryAddCounter(string englishPath, out nint handle)
    {
        handle = IntPtr.Zero;
        if (_query == IntPtr.Zero || string.IsNullOrWhiteSpace(englishPath)) return false;
        try
        {
            return PdhAddEnglishCounterW(_query, englishPath, IntPtr.Zero, out handle) == 0 && handle != IntPtr.Zero;
        }
        catch
        {
            handle = IntPtr.Zero;
            return false;
        }
    }

    public void SyncCustomCounters(IEnumerable<string> paths)
    {
        if (!OperatingSystem.IsWindows() || _query == IntPtr.Zero) return;
        var wanted = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var p in paths)
        {
            if (!string.IsNullOrWhiteSpace(p)) wanted.Add(p.Trim());
        }

        var toRemove = new List<string>();
        foreach (var key in _customCounters.Keys)
        {
            if (!wanted.Contains(key)) toRemove.Add(key);
        }
        foreach (var key in toRemove)
        {
            if (_customCounters.TryGetValue(key, out var h) && h != IntPtr.Zero)
            {
                try { PdhRemoveCounter(h); } catch { }
            }
            _customCounters.Remove(key);
            _customValues.Remove(key);
        }

        foreach (var path in wanted)
        {
            if (!_customCounters.ContainsKey(path) && TryAddCounter(path, out var h))
            {
                _customCounters[path] = h;
            }
        }
    }

    public void Collect()
    {
        if (!OperatingSystem.IsWindows() || _query == IntPtr.Zero) return;
        try
        {
            _ticksSinceGpuRefresh++;
            if (_ticksSinceGpuRefresh >= 8)
            {
                RefreshWildcardGpuCounters();
            }

            if (PdhCollectQueryData(_query) != 0)
            {
                return;
            }
            if (!_primed)
            {
                _primed = true;
                return;
            }

            if (_gpuEngineCounter != IntPtr.Zero)
            {
                GpuUsagePercent = SampleMaxGpuEngineUsage(_gpuEngineCounter);
            }
            if (_gpuMemCounter != IntPtr.Zero)
            {
                GpuDedicatedUsedBytes = (ulong)Math.Max(0.0, SampleArraySum(_gpuMemCounter));
            }
            if (_diskReadCounter != IntPtr.Zero && TryGetDouble(_diskReadCounter, out double dr))
            {
                DiskReadBytesPerSec = Math.Max(0.0, dr);
            }
            if (_diskWriteCounter != IntPtr.Zero && TryGetDouble(_diskWriteCounter, out double dw))
            {
                DiskWriteBytesPerSec = Math.Max(0.0, dw);
            }

            foreach (var kv in _customCounters)
            {
                if (TryGetDouble(kv.Value, out double val))
                {
                    _customValues[kv.Key] = val;
                }
            }
        }
        catch
        {
        }
    }

    private static bool TryGetDouble(nint counter, out double value)
    {
        value = 0;
        if (counter == IntPtr.Zero) return false;
        uint status = PdhGetFormattedCounterValue(counter, PDH_FMT_DOUBLE, out _, out var result);
        if (status == 0 && double.IsFinite(result.doubleValue))
        {
            value = result.doubleValue;
            return true;
        }
        return false;
    }

    private static double SampleMaxGpuEngineUsage(nint counter)
    {
        var items = ReadCounterArray(counter);
        if (items.Count == 0) return 0;

        var byEngine = new Dictionary<string, double>(StringComparer.OrdinalIgnoreCase);
        foreach (var (name, val) in items)
        {
            if (!double.IsFinite(val) || val <= 0) continue;
            string key = "3D";
            int idx = name.IndexOf("engtype_", StringComparison.OrdinalIgnoreCase);
            if (idx >= 0)
            {
                key = name[(idx + 8)..];
            }
            if (byEngine.TryGetValue(key, out double cur))
                byEngine[key] = cur + val;
            else
                byEngine[key] = val;
        }

        double max = 0;
        foreach (var v in byEngine.Values)
        {
            if (v > max) max = v;
        }
        return Math.Clamp(max, 0.0, 100.0);
    }

    private static double SampleArraySum(nint counter)
    {
        var items = ReadCounterArray(counter);
        double sum = 0;
        foreach (var (_, val) in items)
        {
            if (double.IsFinite(val) && val > 0) sum += val;
        }
        return sum;
    }

    private static unsafe List<(string Name, double Value)> ReadCounterArray(nint counter)
    {
        var list = new List<(string, double)>();
        uint bufSize = 0;
        uint itemCount = 0;
        uint status = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, ref bufSize, out itemCount, IntPtr.Zero);
        if (status != PDH_MORE_DATA || bufSize == 0 || bufSize > 16 * 1024 * 1024)
        {
            return list;
        }
        nint buf = Marshal.AllocHGlobal((int)bufSize);
        try
        {
            status = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, ref bufSize, out itemCount, buf);
            if (status != 0 || itemCount == 0) return list;

            var ptr = (PDH_FMT_COUNTERVALUE_ITEM_W*)buf;
            for (uint i = 0; i < itemCount; i++)
            {
                string name = ptr[i].szName != IntPtr.Zero ? (Marshal.PtrToStringUni(ptr[i].szName) ?? string.Empty) : string.Empty;
                list.Add((name, ptr[i].FmtValue.doubleValue));
            }
        }
        finally
        {
            Marshal.FreeHGlobal(buf);
        }
        return list;
    }

    private unsafe void QueryDxgiAdapterInfo()
    {
        nint factory = IntPtr.Zero;
        try
        {
            if (CreateDXGIFactory1(in IID_IDXGIFactory1, out factory) < 0 || factory == IntPtr.Zero) return;
            var vtbl = *(nint**)factory;
            var enumAdapters1 = (delegate* unmanaged[Stdcall]<nint, uint, nint*, int>)vtbl[12];
            ulong bestVram = 0;
            string bestName = string.Empty;

            for (uint i = 0; i < 8; i++)
            {
                nint adapter = IntPtr.Zero;
                if (enumAdapters1(factory, i, &adapter) < 0 || adapter == IntPtr.Zero) break;
                try
                {
                    var avtbl = *(nint**)adapter;
                    var getDesc1 = (delegate* unmanaged[Stdcall]<nint, DXGI_ADAPTER_DESC1*, int>)avtbl[10];
                    DXGI_ADAPTER_DESC1 desc = default;
                    if (getDesc1(adapter, &desc) >= 0)
                    {
                        // Skip software renderer (DXGI_ADAPTER_FLAG_SOFTWARE = 2)
                        if ((desc.Flags & 2u) != 0) continue;
                        ulong vram = desc.DedicatedVideoMemory;
                        if (vram > bestVram)
                        {
                            bestVram = vram;
                            bestName = new string(desc.Description).Trim();
                        }
                    }
                }
                finally
                {
                    ReleaseCom(adapter);
                }
            }
            DxgiTotalDedicatedVramBytes = bestVram;
            DxgiGpuName = bestName;
        }
        catch
        {
        }
        finally
        {
            if (factory != IntPtr.Zero) ReleaseCom(factory);
        }
    }

    private static unsafe void ReleaseCom(nint comPtr)
    {
        var vtbl = *(nint**)comPtr;
        ((delegate* unmanaged[Stdcall]<nint, uint>)vtbl[2])(comPtr);
    }

    private void CloseQuery()
    {
        if (_query != IntPtr.Zero)
        {
            try { PdhCloseQuery(_query); } catch { }
            _query = IntPtr.Zero;
        }
        _gpuEngineCounter = _gpuMemCounter = _diskReadCounter = _diskWriteCounter = IntPtr.Zero;
        _customCounters.Clear();
    }

    public void Dispose() => CloseQuery();

    [DllImport("dxgi.dll")] private static extern int CreateDXGIFactory1(in Guid riid, out nint ppFactory);
    [DllImport("pdh.dll", CharSet = CharSet.Unicode)] private static extern uint PdhOpenQueryW(nint szDataSource, nint dwUserData, out nint phQuery);
    [DllImport("pdh.dll", CharSet = CharSet.Unicode)] private static extern uint PdhAddEnglishCounterW(nint hQuery, string szFullCounterPath, nint dwUserData, out nint phCounter);
    [DllImport("pdh.dll")] private static extern uint PdhRemoveCounter(nint hCounter);
    [DllImport("pdh.dll")] private static extern uint PdhCollectQueryData(nint hQuery);
    [DllImport("pdh.dll")] private static extern uint PdhGetFormattedCounterValue(nint hCounter, uint dwFormat, out uint lpdwType, out PDH_FMT_COUNTERVALUE pValue);
    [DllImport("pdh.dll")] private static extern uint PdhGetFormattedCounterArrayW(nint hCounter, uint dwFormat, ref uint lpdwBufferSize, out uint lpdwItemCount, nint itemBuffer);
    [DllImport("pdh.dll")] private static extern uint PdhCloseQuery(nint hQuery);
}
