using System;
using Avalonia.Media;
using LiquidGlassMonitor.Models;

namespace LiquidGlassMonitor.Engine;

public sealed class AdaptiveColorAnalyzer
{
    private double _smoothedLum = 0.25;
    private double _smoothedR = 32.0;
    private double _smoothedG = 46.0;
    private double _smoothedB = 78.0;
    private bool _hasSample;
    private bool _isDarkBackdrop = true;

    public float SmoothedLuminance => (float)_smoothedLum;
    public byte SmoothedR => (byte)Math.Clamp((int)Math.Round(_smoothedR), 0, 255);
    public byte SmoothedG => (byte)Math.Clamp((int)Math.Round(_smoothedG), 0, 255);
    public byte SmoothedB => (byte)Math.Clamp((int)Math.Round(_smoothedB), 0, 255);
    public bool IsDarkBackdrop => _isDarkBackdrop;

    public Color AdaptiveTintColor { get; private set; } = Colors.Transparent;
    public double AdaptiveTintOpacity { get; private set; }

    public Color PrimaryTextColor { get; private set; } = Color.FromArgb(245, 255, 255, 255);
    public Color SecondaryTextColor { get; private set; } = Color.FromArgb(196, 226, 236, 250);
    public Color MutedTextColor { get; private set; } = Color.FromArgb(148, 203, 213, 225);
    public Color TileBackgroundColor { get; private set; } = Color.FromArgb(38, 255, 255, 255);
    public Color TileBorderColor { get; private set; } = Color.FromArgb(42, 255, 255, 255);
    public Color DividerColor { get; private set; } = Color.FromArgb(36, 255, 255, 255);

    public bool Update(float sampleLuminance, byte r, byte g, byte b, double dt, GlassColorMode mode)
    {
        bool prevDark = _isDarkBackdrop;
        var prevTint = AdaptiveTintColor;
        double prevTintOpacity = AdaptiveTintOpacity;

        double clampedLum = Math.Clamp(double.IsFinite(sampleLuminance) ? sampleLuminance : 0.25, 0.0, 1.0);
        if (!_hasSample)
        {
            _smoothedLum = clampedLum;
            _smoothedR = r;
            _smoothedG = g;
            _smoothedB = b;
            _hasSample = true;
            _isDarkBackdrop = clampedLum <= 0.50;
        }
        else
        {
            double alpha = 1.0 - Math.Exp(-6.0 * Math.Clamp(dt, 0.008, 0.5));
            _smoothedLum += (clampedLum - _smoothedLum) * alpha;
            _smoothedR += (r - _smoothedR) * alpha;
            _smoothedG += (g - _smoothedG) * alpha;
            _smoothedB += (b - _smoothedB) * alpha;

            if (_isDarkBackdrop && _smoothedLum > 0.56)
            {
                _isDarkBackdrop = false;
            }
            else if (!_isDarkBackdrop && _smoothedLum < 0.44)
            {
                _isDarkBackdrop = true;
            }
        }

        ApplyMode(mode);

        return prevDark != _isDarkBackdrop
            || prevTint != AdaptiveTintColor
            || Math.Abs(prevTintOpacity - AdaptiveTintOpacity) > 0.01;
    }

    public void ApplyMode(GlassColorMode mode)
    {
        bool effectiveDark = mode switch
        {
            GlassColorMode.ForceDark => true,
            GlassColorMode.ForceLight => false,
            _ => _isDarkBackdrop
        };

        if (mode == GlassColorMode.AdaptiveTinted)
        {
            double rf = _smoothedR / 255.0;
            double gf = _smoothedG / 255.0;
            double bf = _smoothedB / 255.0;
            double lum = 0.2126 * rf + 0.7152 * gf + 0.0722 * bf;
            // Slightly boost saturation so the glass harmonizes naturally with wallpaper colors
            const double sat = 1.28;
            rf = Math.Clamp(lum + (rf - lum) * sat, 0.0, 1.0);
            gf = Math.Clamp(lum + (gf - lum) * sat, 0.0, 1.0);
            bf = Math.Clamp(lum + (bf - lum) * sat, 0.0, 1.0);

            // Gently nudge toward dark or light base to keep text readability crisp
            if (effectiveDark)
            {
                rf = rf * 0.68 + 0.04;
                gf = gf * 0.68 + 0.06;
                bf = bf * 0.72 + 0.12;
                AdaptiveTintOpacity = 0.24;
            }
            else
            {
                rf = rf * 0.48 + 0.48;
                gf = gf * 0.48 + 0.50;
                bf = bf * 0.48 + 0.52;
                AdaptiveTintOpacity = 0.22;
            }

            AdaptiveTintColor = Color.FromRgb(
                (byte)Math.Clamp((int)Math.Round(rf * 255.0), 0, 255),
                (byte)Math.Clamp((int)Math.Round(gf * 255.0), 0, 255),
                (byte)Math.Clamp((int)Math.Round(bf * 255.0), 0, 255));
        }
        else if (mode == GlassColorMode.ForceDark)
        {
            AdaptiveTintColor = Color.FromRgb(14, 22, 42);
            AdaptiveTintOpacity = 0.26;
        }
        else if (mode == GlassColorMode.ForceLight)
        {
            AdaptiveTintColor = Color.FromRgb(245, 249, 255);
            AdaptiveTintOpacity = 0.24;
        }
        else
        {
            AdaptiveTintColor = Colors.Transparent;
            AdaptiveTintOpacity = 0.0;
        }

        if (effectiveDark)
        {
            PrimaryTextColor = Color.FromArgb(248, 255, 255, 255);
            SecondaryTextColor = Color.FromArgb(204, 226, 236, 250);
            MutedTextColor = Color.FromArgb(156, 200, 214, 232);
            TileBackgroundColor = Color.FromArgb(34, 255, 255, 255);
            TileBorderColor = Color.FromArgb(44, 255, 255, 255);
            DividerColor = Color.FromArgb(38, 255, 255, 255);
        }
        else
        {
            PrimaryTextColor = Color.FromArgb(240, 15, 23, 42);
            SecondaryTextColor = Color.FromArgb(200, 30, 41, 59);
            MutedTextColor = Color.FromArgb(160, 51, 65, 85);
            TileBackgroundColor = Color.FromArgb(56, 255, 255, 255);
            TileBorderColor = Color.FromArgb(62, 15, 23, 42);
            DividerColor = Color.FromArgb(38, 15, 23, 42);
        }
    }

    public bool GetEffectiveIsDark(GlassColorMode mode) => mode switch
    {
        GlassColorMode.ForceDark => true,
        GlassColorMode.ForceLight => false,
        _ => _isDarkBackdrop
    };
}
