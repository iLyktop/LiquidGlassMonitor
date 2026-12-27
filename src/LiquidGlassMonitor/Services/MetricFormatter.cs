using System;

namespace LiquidGlassMonitor.Services;

public static class MetricFormatter
{
    public static string FormatSpeed(double bytesPerSec)
    {
        if (!double.IsFinite(bytesPerSec) || bytesPerSec <= 0.0) return "0 B/s";
        if (bytesPerSec < 1024.0) return $"{bytesPerSec:0} B/s";
        double kb = bytesPerSec / 1024.0;
        if (kb < 1024.0) return kb < 100.0 ? $"{kb:0.0} KB/s" : $"{kb:0} KB/s";
        double mb = kb / 1024.0;
        if (mb < 1024.0) return mb < 100.0 ? $"{mb:0.0} MB/s" : $"{mb:0} MB/s";
        double gb = mb / 1024.0;
        return $"{gb:0.00} GB/s";
    }

    public static string FormatSpeedCompact(double bytesPerSec)
    {
        if (!double.IsFinite(bytesPerSec) || bytesPerSec <= 0.0) return "0K";
        double kb = bytesPerSec / 1024.0;
        if (kb < 1000.0) return $"{kb:0}K";
        double mb = kb / 1024.0;
        if (mb < 100.0) return $"{mb:0.0}M";
        if (mb < 1000.0) return $"{mb:0}M";
        return $"{mb / 1024.0:0.0}G";
    }

    public static string FormatBytes(double bytes)
    {
        if (!double.IsFinite(bytes) || bytes <= 0.0) return "0 B";
        if (bytes < 1024.0) return $"{bytes:0} B";
        double kb = bytes / 1024.0;
        if (kb < 1024.0) return $"{kb:0} KB";
        double mb = kb / 1024.0;
        if (mb < 1024.0) return $"{mb:0} MB";
        double gb = mb / 1024.0;
        if (gb < 100.0) return $"{gb:0.0} GB";
        return $"{gb:0} GB";
    }

    public static string FormatPercent(double pct)
    {
        if (!double.IsFinite(pct)) return "0%";
        return $"{Math.Clamp(pct, 0.0, 100.0):0}%";
    }

    public static string FormatUptime(TimeSpan ts)
    {
        if (ts.TotalSeconds < 0) ts = TimeSpan.Zero;
        if (ts.TotalDays >= 1.0) return $"{(int)ts.TotalDays}d {ts.Hours}h";
        if (ts.TotalHours >= 1.0) return $"{ts.Hours}h {ts.Minutes:00}m";
        return $"{ts.Minutes}m {ts.Seconds:00}s";
    }

    public static string FormatPing(long? ms) => ms.HasValue && ms.Value >= 0 ? $"{ms.Value} ms" : "超时";
}
