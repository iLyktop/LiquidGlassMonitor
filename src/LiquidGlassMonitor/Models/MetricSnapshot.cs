using System;

namespace LiquidGlassMonitor.Models;

public sealed class MetricSnapshot
{
    public string Id { get; init; } = string.Empty;
    public MetricKind Kind { get; init; }
    public string Label { get; init; } = string.Empty;
    public string PrimaryValue { get; init; } = "--";
    public string SecondaryValue { get; init; } = string.Empty;
    public float NormalizedRatio { get; init; }
    public string AccentHex { get; init; } = "#4FC3F7";
    public bool IsWarning { get; init; }
    public bool ShowSparkline { get; init; }
    public float[] History { get; init; } = Array.Empty<float>();
    public string IconGlyph { get; init; } = "●";
}
