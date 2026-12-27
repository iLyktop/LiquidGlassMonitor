using System;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;

namespace LiquidGlassMonitor.Controls;

public sealed class RadialProgressRing : Control
{
    public static readonly StyledProperty<double> OuterValueProperty =
        AvaloniaProperty.Register<RadialProgressRing, double>(nameof(OuterValue), 0.0);

    public static readonly StyledProperty<Color> OuterColorProperty =
        AvaloniaProperty.Register<RadialProgressRing, Color>(nameof(OuterColor), Color.Parse("#38BDF8"));

    public static readonly StyledProperty<double> InnerValueProperty =
        AvaloniaProperty.Register<RadialProgressRing, double>(nameof(InnerValue), 0.0);

    public static readonly StyledProperty<Color> InnerColorProperty =
        AvaloniaProperty.Register<RadialProgressRing, Color>(nameof(InnerColor), Color.Parse("#A78BFA"));

    public static readonly StyledProperty<Color> TrackColorProperty =
        AvaloniaProperty.Register<RadialProgressRing, Color>(nameof(TrackColor), Color.FromArgb(46, 255, 255, 255));

    public static readonly StyledProperty<double> RingThicknessProperty =
        AvaloniaProperty.Register<RadialProgressRing, double>(nameof(RingThickness), 5.5);

    public double OuterValue { get => GetValue(OuterValueProperty); set => SetValue(OuterValueProperty, value); }
    public Color OuterColor { get => GetValue(OuterColorProperty); set => SetValue(OuterColorProperty, value); }
    public double InnerValue { get => GetValue(InnerValueProperty); set => SetValue(InnerValueProperty, value); }
    public Color InnerColor { get => GetValue(InnerColorProperty); set => SetValue(InnerColorProperty, value); }
    public Color TrackColor { get => GetValue(TrackColorProperty); set => SetValue(TrackColorProperty, value); }
    public double RingThickness { get => GetValue(RingThicknessProperty); set => SetValue(RingThicknessProperty, value); }

    static RadialProgressRing()
    {
        AffectsRender<RadialProgressRing>(
            OuterValueProperty, OuterColorProperty, InnerValueProperty,
            InnerColorProperty, TrackColorProperty, RingThicknessProperty);
    }

    public override void Render(DrawingContext context)
    {
        double size = Math.Min(Bounds.Width, Bounds.Height);
        if (size < 16) return;

        var center = new Point(Bounds.Width * 0.5, Bounds.Height * 0.5);
        double thickness = Math.Clamp(RingThickness, 2.5, 10.0);
        double outerRadius = Math.Max(6.0, size * 0.5 - thickness * 0.9 - 3.0);
        double innerRadius = Math.Max(4.0, outerRadius - thickness - 4.0);

        DrawRing(context, center, outerRadius, thickness, OuterValue, OuterColor, TrackColor);
        DrawRing(context, center, innerRadius, thickness * 0.85, InnerValue, InnerColor, TrackColor);
    }

    private static void DrawRing(DrawingContext ctx, Point center, double radius, double thickness, double value, Color color, Color trackColor)
    {
        var trackPen = new Pen(new SolidColorBrush(trackColor), thickness, lineCap: PenLineCap.Round);
        ctx.DrawEllipse(null, trackPen, center, radius, radius);

        double v = Math.Clamp(double.IsFinite(value) ? value : 0.0, 0.0, 1.0);
        if (v <= 0.005) return;

        double sweep = v >= 0.999 ? 359.5 : v * 360.0;
        double startRad = -Math.PI * 0.5;
        double endRad = startRad + sweep * Math.PI / 180.0;
        var startPt = new Point(center.X + Math.Cos(startRad) * radius, center.Y + Math.Sin(startRad) * radius);
        var endPt = new Point(center.X + Math.Cos(endRad) * radius, center.Y + Math.Sin(endRad) * radius);

        var geo = new StreamGeometry();
        using (var g = geo.Open())
        {
            g.BeginFigure(startPt, false);
            g.ArcTo(endPt, new Size(radius, radius), 0.0, sweep > 180.0, SweepDirection.Clockwise);
            g.EndFigure(false);
        }

        // Subtle outer glow
        var glowPen = new Pen(new SolidColorBrush(Color.FromArgb(65, color.R, color.G, color.B)), thickness + 3.0, lineCap: PenLineCap.Round);
        ctx.DrawGeometry(null, glowPen, geo);

        var pen = new Pen(new SolidColorBrush(color), thickness, lineCap: PenLineCap.Round);
        ctx.DrawGeometry(null, pen, geo);
    }
}
