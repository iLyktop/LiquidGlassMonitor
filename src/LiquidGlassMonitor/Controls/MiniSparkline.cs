using System;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;

namespace LiquidGlassMonitor.Controls;

public sealed class MiniSparkline : Control
{
    public static readonly StyledProperty<float[]?> ValuesProperty =
        AvaloniaProperty.Register<MiniSparkline, float[]?>(nameof(Values));

    public static readonly StyledProperty<Color> AccentColorProperty =
        AvaloniaProperty.Register<MiniSparkline, Color>(nameof(AccentColor), Color.Parse("#38BDF8"));

    public static readonly StyledProperty<double> LineThicknessProperty =
        AvaloniaProperty.Register<MiniSparkline, double>(nameof(LineThickness), 1.6);

    public static readonly StyledProperty<Color> BaselineColorProperty =
        AvaloniaProperty.Register<MiniSparkline, Color>(nameof(BaselineColor), Color.FromArgb(40, 255, 255, 255));

    public float[]? Values { get => GetValue(ValuesProperty); set => SetValue(ValuesProperty, value); }
    public Color AccentColor { get => GetValue(AccentColorProperty); set => SetValue(AccentColorProperty, value); }
    public double LineThickness { get => GetValue(LineThicknessProperty); set => SetValue(LineThicknessProperty, value); }
    public Color BaselineColor { get => GetValue(BaselineColorProperty); set => SetValue(BaselineColorProperty, value); }

    static MiniSparkline()
    {
        AffectsRender<MiniSparkline>(ValuesProperty, AccentColorProperty, LineThicknessProperty, BaselineColorProperty);
    }

    public override void Render(DrawingContext context)
    {
        double w = Bounds.Width;
        double h = Bounds.Height;
        if (w < 6 || h < 6) return;

        var basePen = new Pen(new SolidColorBrush(BaselineColor), 1.0);
        context.DrawLine(basePen, new Point(0, h - 1), new Point(w, h - 1));

        var vals = Values;
        if (vals == null || vals.Length < 2) return;

        double padTop = 3.0;
        double padBot = 2.0;
        double usableH = Math.Max(2.0, h - padTop - padBot);
        int count = vals.Length;
        double stepX = (w - 4.0) / Math.Max(1, count - 1);

        var lineGeo = new StreamGeometry();
        var fillGeo = new StreamGeometry();
        Point lastPt = default;

        using (var lc = lineGeo.Open())
        using (var fc = fillGeo.Open())
        {
            for (int i = 0; i < count; i++)
            {
                double v = Math.Clamp(float.IsFinite(vals[i]) ? vals[i] : 0f, 0f, 1f);
                var pt = new Point(2.0 + i * stepX, padTop + usableH * (1.0 - v));
                if (i == 0)
                {
                    lc.BeginFigure(pt, false);
                    fc.BeginFigure(new Point(pt.X, h - 1), true);
                    fc.LineTo(pt);
                }
                else
                {
                    lc.LineTo(pt);
                    fc.LineTo(pt);
                }
                lastPt = pt;
            }
            lc.EndFigure(false);
            fc.LineTo(new Point(lastPt.X, h - 1));
            fc.EndFigure(true);
        }

        var accent = AccentColor;
        var fillBrush = new LinearGradientBrush
        {
            StartPoint = new RelativePoint(0, 0, RelativeUnit.Relative),
            EndPoint = new RelativePoint(0, 1, RelativeUnit.Relative),
            GradientStops = new GradientStops
            {
                new GradientStop(Color.FromArgb(110, accent.R, accent.G, accent.B), 0.0),
                new GradientStop(Color.FromArgb(6, accent.R, accent.G, accent.B), 1.0)
            }
        };
        context.DrawGeometry(fillBrush, null, fillGeo);

        var pen = new Pen(new SolidColorBrush(accent), LineThickness, lineCap: PenLineCap.Round, lineJoin: PenLineJoin.Round);
        context.DrawGeometry(null, pen, lineGeo);

        // Glowing endpoint dot
        context.DrawEllipse(new SolidColorBrush(Color.FromArgb(85, accent.R, accent.G, accent.B)), null, lastPt, 4.2, 4.2);
        context.DrawEllipse(new SolidColorBrush(Color.FromArgb(255, 255, 255, 255)), null, lastPt, 2.0, 2.0);
    }
}
