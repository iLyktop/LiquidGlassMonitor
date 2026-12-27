namespace LiquidGlassMonitor.Models;

public enum MetricKind
{
    CpuUsage,
    GpuUsage,
    VramUsage,
    RamUsage,
    NetDown,
    NetUp,
    NetPair,
    DiskIo,
    DiskSpace,
    GpuTemp,
    Battery,
    Clock,
    Uptime,
    Ping,
    CustomPing,
    CustomDrive,
    CustomPdh,
    CustomCommand
}

public sealed class MetricItemConfig
{
    public string Id { get; set; } = string.Empty;
    public MetricKind Kind { get; set; } = MetricKind.CpuUsage;
    public string Label { get; set; } = string.Empty;
    public string AccentHex { get; set; } = "#4FC3F7";
    public bool IsEnabled { get; set; } = true;
    public bool ShowSparkline { get; set; } = true;
    public string? CustomTarget { get; set; }
    public string? CustomUnit { get; set; }
    public double CustomScale { get; set; } = 1.0;
    public double WarningThreshold { get; set; } = 85.0;
    public int RefreshSeconds { get; set; } = 3;

    public bool IsCustom => Kind is MetricKind.CustomPing
        or MetricKind.CustomDrive
        or MetricKind.CustomPdh
        or MetricKind.CustomCommand;

    public MetricItemConfig Clone() => new()
    {
        Id = Id,
        Kind = Kind,
        Label = Label,
        AccentHex = AccentHex,
        IsEnabled = IsEnabled,
        ShowSparkline = ShowSparkline,
        CustomTarget = CustomTarget,
        CustomUnit = CustomUnit,
        CustomScale = CustomScale,
        WarningThreshold = WarningThreshold,
        RefreshSeconds = RefreshSeconds
    };
}
