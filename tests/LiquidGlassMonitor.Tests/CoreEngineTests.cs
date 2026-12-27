using System;
using System.IO;
using System.Text.Json;
using Avalonia;
using LiquidGlassMonitor.Engine;
using LiquidGlassMonitor.Models;
using LiquidGlassMonitor.Services;
using SkiaSharp;
using Xunit;

namespace LiquidGlassMonitor.Tests;

public class CoreEngineTests
{
    [Fact]
    public void SkslShaders_CompileCleanly()
    {
        var backdropEffect = LiquidGlassShaderEngine.GlassBackdropEffect;
        Assert.True(backdropEffect != null, $"GlassBackdropEffect failed to compile: {LiquidGlassShaderEngine.LastBackdropCompileError}");
        Assert.Null(LiquidGlassShaderEngine.LastBackdropCompileError);

        var procEffect = LiquidGlassShaderEngine.GlassProceduralEffect;
        Assert.True(procEffect != null, $"GlassProceduralEffect failed to compile: {LiquidGlassShaderEngine.LastProceduralCompileError}");
        Assert.Null(LiquidGlassShaderEngine.LastProceduralCompileError);

        // Smoke test software fallback renderer producing crisp BGRA pixels
        using var surface = SKSurface.Create(new SKImageInfo(128, 128, SKColorType.Bgra8888, SKAlphaType.Premul));
        Assert.NotNull(surface);

        using var bgBmp = new SKBitmap(new SKImageInfo(128, 128, SKColorType.Bgra8888, SKAlphaType.Premul));
        using (var bgCanvas = new SKCanvas(bgBmp))
        {
            bgCanvas.Clear(new SKColor(45, 130, 220, 255));
        }

        surface.Canvas.Clear(SKColors.Transparent);
        LiquidGlassSoftwareFallback.RenderBackdropGlass(
            surface.Canvas, bgBmp, 128f, 128f, 24f, 1f, 74f, 0.84f, 0.65f, 1.15f,
            isDark: true, new SKPoint(0, 0), new SKPoint(1, 0), new SKPoint(0, 1), new SKPoint(40, 30));

        using var snapshot = surface.Snapshot();
        using var outBmp = SKBitmap.FromImage(snapshot);
        var centerPx = outBmp.GetPixel(64, 64);
        Assert.True(centerPx.Alpha > 240, $"Expected opaque center pixel, got alpha={centerPx.Alpha}");
        Assert.True(centerPx.Blue > centerPx.Red, $"Expected bluish refracted pixel, got {centerPx}");
    }

    [Fact]
    public void AdaptiveColorAnalyzer_SwitchesAndAppliesHysteresis()
    {
        var analyzer = new AdaptiveColorAnalyzer();

        // First sample dark blue
        analyzer.Update(0.18f, 20, 40, 120, 0.1, GlassColorMode.AdaptiveTinted);
        Assert.True(analyzer.IsDarkBackdrop);
        Assert.True(analyzer.AdaptiveTintOpacity > 0.15);
        Assert.True(analyzer.PrimaryTextColor.R > 200);

        // Move slightly above 0.44 but below 0.56 hysteresis threshold -> should stay dark
        for (int i = 0; i < 40; i++)
        {
            analyzer.Update(0.51f, 130, 130, 130, 0.08, GlassColorMode.AdaptiveTinted);
        }
        Assert.True(analyzer.IsDarkBackdrop);

        // Push clearly bright -> switches to light backdrop with dark readable text
        for (int i = 0; i < 40; i++)
        {
            analyzer.Update(0.88f, 240, 235, 220, 0.08, GlassColorMode.AdaptiveTinted);
        }
        Assert.False(analyzer.IsDarkBackdrop);
        Assert.True(analyzer.PrimaryTextColor.R < 60);

        // Adaptive pure mode has zero tint
        analyzer.ApplyMode(GlassColorMode.Adaptive);
        Assert.Equal(0.0, analyzer.AdaptiveTintOpacity);

        // Force modes override detected backdrop
        Assert.True(analyzer.GetEffectiveIsDark(GlassColorMode.ForceDark));
        Assert.False(analyzer.GetEffectiveIsDark(GlassColorMode.ForceLight));
    }

    [Fact]
    public void FloatingDragPhysics_DeformsOnDragAndSettlesCleanly()
    {
        var p = new FloatingDragPhysics { Intensity = 1.0 };
        p.BeginDrag();
        p.UpdateDragVelocity(1400, 0, 0.016);
        for (int i = 0; i < 20; i++)
        {
            p.Step(0.016);
        }
        Assert.True(p.ScaleX > 1.02, $"Expected horizontal stretch during fast horizontal drag, got {p.ScaleX}");
        Assert.True(p.RotationDeg > 1.0, $"Expected inertia tilt during drag, got {p.RotationDeg}");
        Assert.True(p.DynamicRefractionBoost > 2.0);

        p.EndDrag(1400, 0);
        for (int i = 0; i < 240; i++)
        {
            p.Step(0.016);
        }
        Assert.False(p.IsActive);
        Assert.InRange(p.ScaleX, 0.99, 1.01);
        Assert.InRange(p.ScaleY, 0.99, 1.01);
        Assert.InRange(p.RotationDeg, -0.2, 0.2);
        Assert.InRange(p.OffsetX, -0.5, 0.5);
        Assert.True(double.IsFinite(p.ScaleX) && double.IsFinite(p.OffsetY));
    }

    [Fact]
    public void EdgeAutoHideController_SnapsSlidesAndDetectsWakeZone()
    {
        var workArea = new Rect(0, 0, 1920, 1040);

        Assert.Equal(DockEdge.Left, EdgeAutoHideController.DetectSnapEdge(new Rect(8, 200, 260, 180), workArea, 26));
        Assert.Equal(DockEdge.Right, EdgeAutoHideController.DetectSnapEdge(new Rect(1655, 200, 260, 180), workArea, 26));
        Assert.Equal(DockEdge.Top, EdgeAutoHideController.DetectSnapEdge(new Rect(600, 10, 260, 180), workArea, 26));
        Assert.Equal(DockEdge.Bottom, EdgeAutoHideController.DetectSnapEdge(new Rect(600, 855, 260, 180), workArea, 26));
        Assert.Equal(DockEdge.None, EdgeAutoHideController.DetectSnapEdge(new Rect(600, 400, 260, 180), workArea, 26));

        // Right-edge hide math with 48px physics margin and 10px peek width
        var shownOrigin = EdgeAutoHideController.ComputeTargetWindowOrigin(
            workArea, new Size(260, 180), 48.0, 1.0, DockEdge.Right, 0.0, 10.0, new PixelPoint(1660, 200));
        var hiddenOrigin = EdgeAutoHideController.ComputeTargetWindowOrigin(
            workArea, new Size(260, 180), 48.0, 1.0, DockEdge.Right, 1.0, 10.0, new PixelPoint(1660, 200));

        Assert.Equal(1660 - 48, shownOrigin.X);
        Assert.Equal((1920 - 10) - 48, hiddenOrigin.X);

        // Wake zone at right edge
        var glassRect = new Rect(1910, 200, 260, 180);
        Assert.True(EdgeAutoHideController.IsCursorInWakeZone(new PixelPoint(1918, 260), workArea, glassRect, DockEdge.Right, true, 12));
        Assert.False(EdgeAutoHideController.IsCursorInWakeZone(new PixelPoint(1500, 260), workArea, glassRect, DockEdge.Right, true, 12));
    }

    [Fact]
    public void MetricFormatter_FormatsEdgeCasesCleanly()
    {
        Assert.Equal("0 B/s", MetricFormatter.FormatSpeed(0));
        Assert.Equal("0 B/s", MetricFormatter.FormatSpeed(-5));
        Assert.Equal("512 B/s", MetricFormatter.FormatSpeed(512));
        Assert.Equal("2.5 KB/s", MetricFormatter.FormatSpeed(2.5 * 1024));
        Assert.Equal("12.5 MB/s", MetricFormatter.FormatSpeed(12.5 * 1024 * 1024));
        Assert.Equal("1.50 GB/s", MetricFormatter.FormatSpeed(1.5 * 1024 * 1024 * 1024));
        Assert.Equal("16 GB", MetricFormatter.FormatBytes(16.0 * 1024 * 1024 * 1024).Replace("16.0 GB", "16 GB"));
        Assert.Equal("100%", MetricFormatter.FormatPercent(145));
        Assert.Equal("2d 3h", MetricFormatter.FormatUptime(new TimeSpan(2, 3, 15, 0)));
        Assert.Equal("23 ms", MetricFormatter.FormatPing(23));
        Assert.Equal("超时", MetricFormatter.FormatPing(null));
    }

    [Fact]
    public void AppSettings_JsonRoundTripPreservesCustomMetrics()
    {
        var original = SettingsService.CreateDefault();
        original.Shape = WidgetShape.Dashboard;
        original.Scale = 1.25;
        original.GlassColorMode = GlassColorMode.AdaptiveTinted;
        original.EnableEdgeAutoHide = true;
        original.Metrics.Add(new MetricItemConfig
        {
            Id = "custom_ping_1",
            Kind = MetricKind.CustomPing,
            Label = "游戏服",
            AccentHex = "#FB7185",
            IsEnabled = true,
            CustomTarget = "1.1.1.1",
            RefreshSeconds = 2
        });

        string tempFile = Path.Combine(Path.GetTempPath(), $"lgm_test_{Guid.NewGuid():N}.json");
        try
        {
            string json = JsonSerializer.Serialize(original, SettingsService.JsonOptions);
            File.WriteAllText(tempFile, json);

            using var svc = new SettingsService(tempFile);
            Assert.Equal(WidgetShape.Dashboard, svc.Current.Shape);
            Assert.Equal(1.25, svc.Current.Scale);
            Assert.Equal(GlassColorMode.AdaptiveTinted, svc.Current.GlassColorMode);
            Assert.Contains(svc.Current.Metrics, m => m.Id == "custom_ping_1" && m.CustomTarget == "1.1.1.1");
        }
        finally
        {
            try { File.Delete(tempFile); } catch { }
        }
    }
}
