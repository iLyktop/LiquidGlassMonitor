using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net.NetworkInformation;
using System.Threading;
using System.Threading.Tasks;
using Avalonia.Threading;
using LiquidGlassMonitor.Models;

namespace LiquidGlassMonitor.Services;

public sealed class SystemMonitorService : IDisposable
{
    private const int HistoryLength = 40;

    private readonly SettingsService _settingsService;
    private readonly NvmlService _nvml = new();
    private readonly PdhCounterService _pdh = new();
    private readonly Dictionary<string, float[]> _histories = new(StringComparer.OrdinalIgnoreCase);
    private readonly ConcurrentDictionary<string, long?> _pingResults = new(StringComparer.OrdinalIgnoreCase);
    private readonly ConcurrentDictionary<string, string> _commandResults = new(StringComparer.OrdinalIgnoreCase);
    private readonly ConcurrentDictionary<string, DateTime> _lastPingAt = new(StringComparer.OrdinalIgnoreCase);
    private readonly ConcurrentDictionary<string, DateTime> _lastCmdAt = new(StringComparer.OrdinalIgnoreCase);
    private readonly ConcurrentDictionary<string, bool> _inFlight = new(StringComparer.OrdinalIgnoreCase);

    private Timer? _timer;
    private int _collecting;
    private bool _disposed;

    private ulong _prevIdle;
    private ulong _prevKernel;
    private ulong _prevUser;
    private bool _hasCpuSample;

    private long _prevNetRecv;
    private long _prevNetSent;
    private long _prevNetTicks;

    public string GpuDisplayName => !string.IsNullOrWhiteSpace(_nvml.GpuName) ? _nvml.GpuName : _pdh.DxgiGpuName;
    public IReadOnlyList<MetricSnapshot> LatestSnapshots { get; private set; } = Array.Empty<MetricSnapshot>();
    public event Action<IReadOnlyList<MetricSnapshot>>? SnapshotsUpdated;

    public SystemMonitorService(SettingsService settingsService)
    {
        _settingsService = settingsService;
        _settingsService.SettingsChanged += OnSettingsChanged;
        SyncPdhCustomCounters();
    }

    public void Start()
    {
        if (_timer != null) return;
        _prevNetTicks = Stopwatch.GetTimestamp();
        ( _prevNetRecv, _prevNetSent ) = ReadTotalNetworkBytes();
        if (Win32Native.TryGetSystemTimes(out ulong i, out ulong k, out ulong u))
        {
            _prevIdle = i;
            _prevKernel = k;
            _prevUser = u;
            _hasCpuSample = true;
        }
        _timer = new Timer(_ => CollectTick(), null, 150, 1000);
    }

    private void OnSettingsChanged(AppSettings settings)
    {
        SyncPdhCustomCounters();
        TriggerImmediateRefresh();
    }

    public void TriggerImmediateRefresh()
    {
        Task.Run(CollectTick);
    }

    private void SyncPdhCustomCounters()
    {
        var paths = _settingsService.Current.Metrics
            .Where(m => m.IsEnabled && m.Kind == MetricKind.CustomPdh && !string.IsNullOrWhiteSpace(m.CustomTarget))
            .Select(m => m.CustomTarget!)
            .ToList();
        _pdh.SyncCustomCounters(paths);
    }

    private void CollectTick()
    {
        if (_disposed || Interlocked.CompareExchange(ref _collecting, 1, 0) != 0)
        {
            return;
        }
        try
        {
            var settings = _settingsService.Current;
            var enabled = settings.Metrics.Where(m => m.IsEnabled).ToList();
            if (enabled.Count == 0)
            {
                Publish(Array.Empty<MetricSnapshot>());
                return;
            }

            // Collect raw system signals
            double cpuPct = SampleCpuPercent();
            double ramPct = 0;
            ulong ramUsed = 0, ramTotal = 0;
            if (Win32Native.TryGetMemoryStatus(out var mem))
            {
                ramTotal = mem.ullTotalPhys;
                ramUsed = mem.ullTotalPhys >= mem.ullAvailPhys ? mem.ullTotalPhys - mem.ullAvailPhys : 0;
                ramPct = mem.dwMemoryLoad;
            }

            _pdh.Collect();

            double gpuPct = _pdh.GpuUsagePercent;
            ulong vramUsed = _pdh.GpuDedicatedUsedBytes;
            ulong vramTotal = _pdh.DxgiTotalDedicatedVramBytes;
            double? gpuTemp = null;
            double? gpuPower = null;

            if (_nvml.TrySample(out double nvGpu, out ulong nvUsed, out ulong nvTotal, out double? nvTemp, out double? nvPower))
            {
                gpuPct = nvGpu;
                if (nvTotal > 0)
                {
                    vramUsed = nvUsed;
                    vramTotal = nvTotal;
                }
                gpuTemp = nvTemp;
                gpuPower = nvPower;
            }

            double vramPct = vramTotal > 0 ? Math.Clamp(vramUsed * 100.0 / vramTotal, 0.0, 100.0) : 0.0;
            var (downBps, upBps) = SampleNetworkSpeed();
            double diskRead = _pdh.DiskReadBytesPerSec;
            double diskWrite = _pdh.DiskWriteBytesPerSec;
            var now = DateTime.Now;
            var utcNow = DateTime.UtcNow;

            var snapshots = new List<MetricSnapshot>(enabled.Count);
            foreach (var cfg in enabled)
            {
                try
                {
                    snapshots.Add(BuildSnapshot(cfg, cpuPct, gpuPct, gpuTemp, gpuPower, vramUsed, vramTotal, vramPct,
                        ramUsed, ramTotal, ramPct, downBps, upBps, diskRead, diskWrite, now, utcNow));
                }
                catch
                {
                    snapshots.Add(new MetricSnapshot
                    {
                        Id = cfg.Id,
                        Kind = cfg.Kind,
                        Label = cfg.Label,
                        PrimaryValue = "--",
                        AccentHex = cfg.AccentHex,
                        ShowSparkline = cfg.ShowSparkline,
                        History = GetHistory(cfg.Id)
                    });
                }
            }

            Publish(snapshots);
        }
        catch
        {
        }
        finally
        {
            Interlocked.Exchange(ref _collecting, 0);
        }
    }

    private MetricSnapshot BuildSnapshot(
        MetricItemConfig cfg,
        double cpuPct,
        double gpuPct,
        double? gpuTemp,
        double? gpuPower,
        ulong vramUsed,
        ulong vramTotal,
        double vramPct,
        ulong ramUsed,
        ulong ramTotal,
        double ramPct,
        double downBps,
        double upBps,
        double diskRead,
        double diskWrite,
        DateTime now,
        DateTime utcNow)
    {
        string primary = "--";
        string secondary = string.Empty;
        float ratio = 0f;
        bool warning = false;
        string glyph = "●";

        switch (cfg.Kind)
        {
            case MetricKind.CpuUsage:
                primary = MetricFormatter.FormatPercent(cpuPct);
                secondary = $"{Environment.ProcessorCount} 线程";
                ratio = (float)Math.Clamp(cpuPct / 100.0, 0.0, 1.0);
                warning = cpuPct >= cfg.WarningThreshold;
                glyph = "C";
                break;

            case MetricKind.GpuUsage:
                primary = MetricFormatter.FormatPercent(gpuPct);
                secondary = gpuTemp.HasValue
                    ? $"{gpuTemp.Value:0}°C" + (gpuPower.HasValue ? $" · {gpuPower.Value:0}W" : string.Empty)
                    : (vramTotal > 0 ? MetricFormatter.FormatBytes(vramUsed) : "核心负载");
                ratio = (float)Math.Clamp(gpuPct / 100.0, 0.0, 1.0);
                warning = gpuPct >= cfg.WarningThreshold;
                glyph = "G";
                break;

            case MetricKind.VramUsage:
                primary = vramTotal > 0 ? MetricFormatter.FormatPercent(vramPct) : MetricFormatter.FormatBytes(vramUsed);
                secondary = vramTotal > 0
                    ? $"{MetricFormatter.FormatBytes(vramUsed)} / {MetricFormatter.FormatBytes(vramTotal)}"
                    : "显存占用";
                ratio = (float)Math.Clamp(vramPct / 100.0, 0.0, 1.0);
                warning = vramPct >= cfg.WarningThreshold;
                glyph = "V";
                break;

            case MetricKind.RamUsage:
                primary = MetricFormatter.FormatPercent(ramPct);
                secondary = ramTotal > 0
                    ? $"{MetricFormatter.FormatBytes(ramUsed)} / {MetricFormatter.FormatBytes(ramTotal)}"
                    : "内存占用";
                ratio = (float)Math.Clamp(ramPct / 100.0, 0.0, 1.0);
                warning = ramPct >= cfg.WarningThreshold;
                glyph = "M";
                break;

            case MetricKind.NetPair:
                primary = $"↓ {MetricFormatter.FormatSpeed(downBps)}";
                secondary = $"↑ {MetricFormatter.FormatSpeed(upBps)}";
                ratio = (float)Math.Clamp(Math.Log10(1.0 + (downBps + upBps) / 1024.0) / 5.0, 0.0, 1.0);
                glyph = "⇅";
                break;

            case MetricKind.NetDown:
                primary = MetricFormatter.FormatSpeed(downBps);
                secondary = "下行速率";
                ratio = (float)Math.Clamp(Math.Log10(1.0 + downBps / 1024.0) / 5.0, 0.0, 1.0);
                glyph = "↓";
                break;

            case MetricKind.NetUp:
                primary = MetricFormatter.FormatSpeed(upBps);
                secondary = "上行速率";
                ratio = (float)Math.Clamp(Math.Log10(1.0 + upBps / 1024.0) / 5.0, 0.0, 1.0);
                glyph = "↑";
                break;

            case MetricKind.DiskIo:
                primary = $"R {MetricFormatter.FormatSpeedCompact(diskRead)}/s";
                secondary = $"W {MetricFormatter.FormatSpeedCompact(diskWrite)}/s";
                ratio = (float)Math.Clamp(Math.Log10(1.0 + (diskRead + diskWrite) / (1024.0 * 1024.0)) / 3.5, 0.0, 1.0);
                glyph = "D";
                break;

            case MetricKind.DiskSpace:
            case MetricKind.CustomDrive:
                {
                    string driveRoot = NormalizeDriveRoot(cfg.CustomTarget ?? "C:");
                    var info = new DriveInfo(driveRoot);
                    if (info.IsReady && info.TotalSize > 0)
                    {
                        long used = info.TotalSize - info.AvailableFreeSpace;
                        double pct = used * 100.0 / info.TotalSize;
                        primary = MetricFormatter.FormatPercent(pct);
                        secondary = $"剩 {MetricFormatter.FormatBytes(info.AvailableFreeSpace)}";
                        ratio = (float)Math.Clamp(pct / 100.0, 0.0, 1.0);
                        warning = pct >= cfg.WarningThreshold;
                    }
                    else
                    {
                        primary = "--";
                        secondary = $"{driveRoot} 未就绪";
                    }
                    glyph = "S";
                    break;
                }

            case MetricKind.GpuTemp:
                if (gpuTemp.HasValue)
                {
                    primary = $"{gpuTemp.Value:0}°C";
                    secondary = gpuPower.HasValue ? $"{gpuPower.Value:0} W" : "显卡温度";
                    ratio = (float)Math.Clamp((gpuTemp.Value - 25.0) / 70.0, 0.0, 1.0);
                    warning = gpuTemp.Value >= cfg.WarningThreshold;
                }
                else
                {
                    primary = "N/A";
                    secondary = "需要 NVIDIA";
                }
                glyph = "°";
                break;

            case MetricKind.Battery:
                if (Win32Native.TryGetPowerStatus(out var pwr) && pwr.BatteryLifePercent <= 100 && pwr.BatteryFlag != 128)
                {
                    primary = $"{pwr.BatteryLifePercent}%";
                    secondary = pwr.ACLineStatus == 1 ? "充电/外接" : "电池供电";
                    ratio = pwr.BatteryLifePercent / 100f;
                    warning = pwr.ACLineStatus == 0 && pwr.BatteryLifePercent <= cfg.WarningThreshold;
                }
                else
                {
                    primary = "AC";
                    secondary = "台式供电";
                    ratio = 1f;
                }
                glyph = "⚡";
                break;

            case MetricKind.Clock:
                primary = now.ToString("HH:mm");
                secondary = now.ToString("MM/dd ddd");
                ratio = (now.Minute * 60 + now.Second) / 3600f;
                glyph = "◷";
                break;

            case MetricKind.Uptime:
                {
                    var up = TimeSpan.FromMilliseconds(Environment.TickCount64);
                    primary = MetricFormatter.FormatUptime(up);
                    secondary = "已运行时间";
                    ratio = (float)Math.Clamp(up.TotalHours / 24.0, 0.0, 1.0);
                    glyph = "↑";
                    break;
                }

            case MetricKind.Ping:
            case MetricKind.CustomPing:
                {
                    string host = string.IsNullOrWhiteSpace(cfg.CustomTarget) ? "223.5.5.5" : cfg.CustomTarget.Trim();
                    SchedulePingIfDue(cfg.Id, host, Math.Max(2, cfg.RefreshSeconds), utcNow);
                    _pingResults.TryGetValue(cfg.Id, out var ms);
                    primary = ms.HasValue ? MetricFormatter.FormatPing(ms) : "...";
                    secondary = host;
                    ratio = ms.HasValue && ms.Value >= 0 ? (float)Math.Clamp(ms.Value / 200.0, 0.0, 1.0) : 1f;
                    warning = ms.HasValue && (ms.Value < 0 || ms.Value >= cfg.WarningThreshold);
                    glyph = "◎";
                    break;
                }

            case MetricKind.CustomPdh:
                {
                    string path = cfg.CustomTarget?.Trim() ?? string.Empty;
                    if (_pdh.CustomValues.TryGetValue(path, out double rawVal))
                    {
                        double scaled = rawVal * (cfg.CustomScale == 0 ? 1.0 : cfg.CustomScale);
                        string unit = string.IsNullOrWhiteSpace(cfg.CustomUnit) ? string.Empty : $" {cfg.CustomUnit.Trim()}";
                        primary = Math.Abs(scaled) >= 100 ? $"{scaled:0}{unit}" : $"{scaled:0.0}{unit}";
                        secondary = "PDH 计数器";
                        ratio = (float)Math.Clamp(scaled / Math.Max(1.0, cfg.WarningThreshold), 0.0, 1.0);
                        warning = scaled >= cfg.WarningThreshold;
                    }
                    else
                    {
                        primary = "N/A";
                        secondary = "等待计数器";
                    }
                    glyph = "#";
                    break;
                }

            case MetricKind.CustomCommand:
                {
                    string cmd = cfg.CustomTarget?.Trim() ?? string.Empty;
                    ScheduleCommandIfDue(cfg.Id, cmd, Math.Max(2, cfg.RefreshSeconds), utcNow);
                    primary = _commandResults.TryGetValue(cfg.Id, out var output) && !string.IsNullOrWhiteSpace(output)
                        ? output
                        : "...";
                    secondary = "自定义命令";
                    ratio = 0.5f;
                    glyph = ">";
                    break;
                }
        }

        var hist = PushHistory(cfg.Id, ratio);
        return new MetricSnapshot
        {
            Id = cfg.Id,
            Kind = cfg.Kind,
            Label = cfg.Label,
            PrimaryValue = primary,
            SecondaryValue = secondary,
            NormalizedRatio = ratio,
            AccentHex = cfg.AccentHex,
            IsWarning = warning,
            ShowSparkline = cfg.ShowSparkline,
            History = hist,
            IconGlyph = glyph
        };
    }

    private static string NormalizeDriveRoot(string target)
    {
        string trimmed = target.Trim().TrimEnd('\\', '/');
        if (trimmed.Length == 1 && char.IsLetter(trimmed[0])) return $"{char.ToUpperInvariant(trimmed[0])}:\\";
        if (trimmed.Length == 2 && char.IsLetter(trimmed[0]) && trimmed[1] == ':') return $"{char.ToUpperInvariant(trimmed[0])}:\\";
        return trimmed.EndsWith(':') ? trimmed + "\\" : "C:\\";
    }

    private void SchedulePingIfDue(string id, string host, int intervalSec, DateTime utcNow)
    {
        if (_lastPingAt.TryGetValue(id, out var last) && (utcNow - last).TotalSeconds < intervalSec) return;
        string key = "ping:" + id;
        if (!_inFlight.TryAdd(key, true)) return;
        _lastPingAt[id] = utcNow;
        _ = Task.Run(async () =>
        {
            try
            {
                using var ping = new Ping();
                var reply = await ping.SendPingAsync(host, 1500);
                _pingResults[id] = reply.Status == IPStatus.Success ? reply.RoundtripTime : -1L;
            }
            catch
            {
                _pingResults[id] = -1L;
            }
            finally
            {
                _inFlight.TryRemove(key, out _);
            }
        });
    }

    private void ScheduleCommandIfDue(string id, string cmd, int intervalSec, DateTime utcNow)
    {
        if (string.IsNullOrWhiteSpace(cmd)) return;
        if (_lastCmdAt.TryGetValue(id, out var last) && (utcNow - last).TotalSeconds < intervalSec) return;
        string key = "cmd:" + id;
        if (!_inFlight.TryAdd(key, true)) return;
        _lastCmdAt[id] = utcNow;
        _ = Task.Run(async () =>
        {
            try
            {
                var psi = OperatingSystem.IsWindows()
                    ? new ProcessStartInfo("cmd.exe", $"/c {cmd}")
                    : new ProcessStartInfo("/bin/sh", $"-c \"{cmd.Replace("\"", "\\\"")}\"");
                psi.RedirectStandardOutput = true;
                psi.RedirectStandardError = true;
                psi.UseShellExecute = false;
                psi.CreateNoWindow = true;

                using var proc = Process.Start(psi);
                if (proc == null) return;
                using var cts = new CancellationTokenSource(3000);
                string stdout = await proc.StandardOutput.ReadToEndAsync(cts.Token);
                await proc.WaitForExitAsync(cts.Token);
                var firstLine = stdout.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries).FirstOrDefault()?.Trim() ?? "--";
                _commandResults[id] = firstLine.Length > 20 ? firstLine[..20] : firstLine;
            }
            catch
            {
                _commandResults[id] = "错误";
            }
            finally
            {
                _inFlight.TryRemove(key, out _);
            }
        });
    }

    private double SampleCpuPercent()
    {
        if (!Win32Native.TryGetSystemTimes(out ulong idle, out ulong kernel, out ulong user))
        {
            return 0.0;
        }
        if (!_hasCpuSample)
        {
            _prevIdle = idle;
            _prevKernel = kernel;
            _prevUser = user;
            _hasCpuSample = true;
            return 0.0;
        }
        ulong idleDiff = idle >= _prevIdle ? idle - _prevIdle : 0;
        ulong kernelDiff = kernel >= _prevKernel ? kernel - _prevKernel : 0;
        ulong userDiff = user >= _prevUser ? user - _prevUser : 0;
        _prevIdle = idle;
        _prevKernel = kernel;
        _prevUser = user;

        ulong total = kernelDiff + userDiff;
        if (total == 0) return 0.0;
        double busy = total >= idleDiff ? (double)(total - idleDiff) / total * 100.0 : 0.0;
        return Math.Clamp(busy, 0.0, 100.0);
    }

    private (double DownBps, double UpBps) SampleNetworkSpeed()
    {
        long nowTicks = Stopwatch.GetTimestamp();
        double dt = (double)(nowTicks - _prevNetTicks) / Stopwatch.Frequency;
        var (recv, sent) = ReadTotalNetworkBytes();
        if (dt < 0.1 || _prevNetTicks == 0)
        {
            _prevNetRecv = recv;
            _prevNetSent = sent;
            _prevNetTicks = nowTicks;
            return (0.0, 0.0);
        }
        double down = recv >= _prevNetRecv ? (recv - _prevNetRecv) / dt : 0.0;
        double up = sent >= _prevNetSent ? (sent - _prevNetSent) / dt : 0.0;
        _prevNetRecv = recv;
        _prevNetSent = sent;
        _prevNetTicks = nowTicks;
        return (Math.Max(0.0, down), Math.Max(0.0, up));
    }

    private static (long Recv, long Sent) ReadTotalNetworkBytes()
    {
        long recv = 0, sent = 0;
        try
        {
            foreach (var ni in NetworkInterface.GetAllNetworkInterfaces())
            {
                if (ni.OperationalStatus != OperationalStatus.Up) continue;
                if (ni.NetworkInterfaceType is NetworkInterfaceType.Loopback or NetworkInterfaceType.Tunnel) continue;
                var stats = ni.GetIPStatistics();
                recv += stats.BytesReceived;
                sent += stats.BytesSent;
            }
        }
        catch
        {
        }
        return (recv, sent);
    }

    private float[] PushHistory(string id, float value)
    {
        if (!_histories.TryGetValue(id, out var arr))
        {
            arr = new float[HistoryLength];
            Array.Fill(arr, value);
            _histories[id] = arr;
        }
        else
        {
            Array.Copy(arr, 1, arr, 0, arr.Length - 1);
            arr[^1] = value;
        }
        var copy = new float[arr.Length];
        Array.Copy(arr, copy, arr.Length);
        return copy;
    }

    private float[] GetHistory(string id)
    {
        if (_histories.TryGetValue(id, out var arr))
        {
            var copy = new float[arr.Length];
            Array.Copy(arr, copy, arr.Length);
            return copy;
        }
        return Array.Empty<float>();
    }

    private void Publish(IReadOnlyList<MetricSnapshot> snapshots)
    {
        LatestSnapshots = snapshots;
        var handler = SnapshotsUpdated;
        if (handler == null) return;
        Dispatcher.UIThread.Post(() => handler.Invoke(snapshots), DispatcherPriority.Background);
    }

    public void Dispose()
    {
        if (_disposed) return;
        _disposed = true;
        _settingsService.SettingsChanged -= OnSettingsChanged;
        _timer?.Dispose();
        _timer = null;
        _nvml.Dispose();
        _pdh.Dispose();
    }
}
