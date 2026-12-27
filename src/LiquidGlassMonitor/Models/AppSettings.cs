using System;
using System.Collections.Generic;
using System.Linq;

namespace LiquidGlassMonitor.Models;

public sealed class AppSettings
{
    public double? WindowX { get; set; }
    public double? WindowY { get; set; }
    public WidgetShape Shape { get; set; } = WidgetShape.Card;
    public double Scale { get; set; } = 1.0;
    public double CustomWidthOffset { get; set; }
    public double CustomHeightOffset { get; set; }
    public double CornerRadiusScale { get; set; } = 1.0;
    public bool Topmost { get; set; } = true;
    public bool ClickThrough { get; set; }
    public bool AutoStart { get; set; }
    public bool EnableEdgeAutoHide { get; set; } = true;
    public int AutoHideDelayMs { get; set; } = 450;
    public int PeekWidth { get; set; } = 10;
    public int SnapDistance { get; set; } = 26;
    public DockEdge DockedEdge { get; set; } = DockEdge.None;
    public double GlassTransparency { get; set; } = 0.84;
    public double RefractionStrength { get; set; } = 74.0;
    public double EdgeRefractionSensitivity { get; set; } = 0.65;
    public double SideRefractionBoost { get; set; } = 1.15;
    public GlassColorMode GlassColorMode { get; set; } = GlassColorMode.AdaptiveTinted;
    public int TargetFps { get; set; } = 60;
    public int CaptureFps { get; set; } = 60;
    public bool EnableDxgiCapture { get; set; } = true;
    public double DragPhysicsIntensity { get; set; } = 1.0;
    public int OrbHeroIndex { get; set; }
    public List<MetricItemConfig> Metrics { get; set; } = new();

    public void ClampAndNormalize()
    {
        Scale = Math.Clamp(double.IsFinite(Scale) ? Scale : 1.0, 0.7, 1.8);
        CustomWidthOffset = Math.Clamp(double.IsFinite(CustomWidthOffset) ? CustomWidthOffset : 0.0, -80.0, 220.0);
        CustomHeightOffset = Math.Clamp(double.IsFinite(CustomHeightOffset) ? CustomHeightOffset : 0.0, -60.0, 220.0);
        CornerRadiusScale = Math.Clamp(double.IsFinite(CornerRadiusScale) ? CornerRadiusScale : 1.0, 0.5, 1.5);
        AutoHideDelayMs = Math.Clamp(AutoHideDelayMs, 150, 3000);
        PeekWidth = Math.Clamp(PeekWidth, 4, 28);
        SnapDistance = Math.Clamp(SnapDistance, 8, 80);
        GlassTransparency = Math.Clamp(double.IsFinite(GlassTransparency) ? GlassTransparency : 0.84, 0.1, 1.0);
        RefractionStrength = Math.Clamp(double.IsFinite(RefractionStrength) ? RefractionStrength : 74.0, 0.0, 150.0);
        EdgeRefractionSensitivity = Math.Clamp(double.IsFinite(EdgeRefractionSensitivity) ? EdgeRefractionSensitivity : 0.65, 0.0, 1.0);
        SideRefractionBoost = Math.Clamp(double.IsFinite(SideRefractionBoost) ? SideRefractionBoost : 1.15, 0.5, 2.0);
        TargetFps = Math.Clamp(TargetFps, 15, 144);
        CaptureFps = Math.Clamp(CaptureFps, 10, 120);
        DragPhysicsIntensity = Math.Clamp(double.IsFinite(DragPhysicsIntensity) ? DragPhysicsIntensity : 1.0, 0.0, 1.5);
        Metrics ??= new List<MetricItemConfig>();
        if (Metrics.Count == 0)
        {
            Metrics = CreateDefaultMetrics();
        }
        else
        {
            var seenIds = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (var m in Metrics)
            {
                if (string.IsNullOrWhiteSpace(m.Id) || !seenIds.Add(m.Id))
                {
                    m.Id = $"{m.Kind.ToString().ToLowerInvariant()}_{Guid.NewGuid():N}"[..16];
                    seenIds.Add(m.Id);
                }
                if (string.IsNullOrWhiteSpace(m.AccentHex))
                {
                    m.AccentHex = "#4FC3F7";
                }
                m.RefreshSeconds = Math.Clamp(m.RefreshSeconds, 2, 300);
                if (!double.IsFinite(m.CustomScale) || m.CustomScale == 0.0)
                {
                    m.CustomScale = 1.0;
                }
            }
        }
    }

    public AppSettings Clone()
    {
        return new AppSettings
        {
            WindowX = WindowX,
            WindowY = WindowY,
            Shape = Shape,
            Scale = Scale,
            CustomWidthOffset = CustomWidthOffset,
            CustomHeightOffset = CustomHeightOffset,
            CornerRadiusScale = CornerRadiusScale,
            Topmost = Topmost,
            ClickThrough = ClickThrough,
            AutoStart = AutoStart,
            EnableEdgeAutoHide = EnableEdgeAutoHide,
            AutoHideDelayMs = AutoHideDelayMs,
            PeekWidth = PeekWidth,
            SnapDistance = SnapDistance,
            DockedEdge = DockedEdge,
            GlassTransparency = GlassTransparency,
            RefractionStrength = RefractionStrength,
            EdgeRefractionSensitivity = EdgeRefractionSensitivity,
            SideRefractionBoost = SideRefractionBoost,
            GlassColorMode = GlassColorMode,
            TargetFps = TargetFps,
            CaptureFps = CaptureFps,
            EnableDxgiCapture = EnableDxgiCapture,
            DragPhysicsIntensity = DragPhysicsIntensity,
            OrbHeroIndex = OrbHeroIndex,
            Metrics = Metrics.Select(m => m.Clone()).ToList()
        };
    }

    public static List<MetricItemConfig> CreateDefaultMetrics() => new()
    {
        new() { Id = "cpu", Kind = MetricKind.CpuUsage, Label = "CPU", AccentHex = "#38BDF8", IsEnabled = true, ShowSparkline = true, WarningThreshold = 88 },
        new() { Id = "gpu", Kind = MetricKind.GpuUsage, Label = "GPU", AccentHex = "#A78BFA", IsEnabled = true, ShowSparkline = true, WarningThreshold = 92 },
        new() { Id = "ram", Kind = MetricKind.RamUsage, Label = "内存", AccentHex = "#34D399", IsEnabled = true, ShowSparkline = true, WarningThreshold = 88 },
        new() { Id = "net_pair", Kind = MetricKind.NetPair, Label = "网速", AccentHex = "#60A5FA", IsEnabled = true, ShowSparkline = true, WarningThreshold = 999 },
        new() { Id = "vram", Kind = MetricKind.VramUsage, Label = "显存", AccentHex = "#C084FC", IsEnabled = false, ShowSparkline = true, WarningThreshold = 92 },
        new() { Id = "gpu_temp", Kind = MetricKind.GpuTemp, Label = "GPU 温度", AccentHex = "#FB923C", IsEnabled = false, ShowSparkline = true, WarningThreshold = 82 },
        new() { Id = "disk_io", Kind = MetricKind.DiskIo, Label = "磁盘读写", AccentHex = "#FBBF24", IsEnabled = false, ShowSparkline = true, WarningThreshold = 999 },
        new() { Id = "disk_c", Kind = MetricKind.DiskSpace, Label = "C: 空间", AccentHex = "#2DD4BF", IsEnabled = false, ShowSparkline = false, CustomTarget = "C:", WarningThreshold = 90 },
        new() { Id = "net_down", Kind = MetricKind.NetDown, Label = "下行", AccentHex = "#38BDF8", IsEnabled = false, ShowSparkline = true, WarningThreshold = 999 },
        new() { Id = "net_up", Kind = MetricKind.NetUp, Label = "上行", AccentHex = "#F472B6", IsEnabled = false, ShowSparkline = true, WarningThreshold = 999 },
        new() { Id = "ping", Kind = MetricKind.Ping, Label = "延迟", AccentHex = "#4ADE80", IsEnabled = false, ShowSparkline = true, CustomTarget = "223.5.5.5", WarningThreshold = 150, RefreshSeconds = 2 },
        new() { Id = "battery", Kind = MetricKind.Battery, Label = "电池", AccentHex = "#A3E635", IsEnabled = false, ShowSparkline = false, WarningThreshold = 20 },
        new() { Id = "clock", Kind = MetricKind.Clock, Label = "时间", AccentHex = "#E2E8F0", IsEnabled = false, ShowSparkline = false, WarningThreshold = 999 },
        new() { Id = "uptime", Kind = MetricKind.Uptime, Label = "运行", AccentHex = "#94A3B8", IsEnabled = false, ShowSparkline = false, WarningThreshold = 999 }
    };
}
