using System;

namespace LiquidGlassMonitor.Engine;

public static class LiquidGlassConfig
{
    private static double _transparency = 0.84;
    private static double _refractionStrength = 74.0;
    private static double _edgeRefractionSensitivity = 0.65;
    private static double _sideRefractionBoost = 1.15;
    private static int _targetFps = 60;
    private static int _backdropCaptureFps = 60;
    private static bool _isDarkTheme = true;
    private static bool _enableDxgiHardwareCapture = true;

    public static double Transparency
    {
        get => _transparency;
        set
        {
            double clamped = Math.Clamp(value, 0.1, 1.0);
            if (Math.Abs(_transparency - clamped) >= 0.0005)
            {
                _transparency = clamped;
                RaiseChanged();
            }
        }
    }

    public static double RefractionStrength
    {
        get => _refractionStrength;
        set
        {
            double clamped = Math.Clamp(value, 0.0, 160.0);
            if (Math.Abs(_refractionStrength - clamped) >= 0.05)
            {
                _refractionStrength = clamped;
                RaiseChanged();
            }
        }
    }

    public static double EdgeRefractionSensitivity
    {
        get => _edgeRefractionSensitivity;
        set
        {
            double clamped = Math.Clamp(value, 0.0, 1.0);
            if (Math.Abs(_edgeRefractionSensitivity - clamped) >= 0.002)
            {
                _edgeRefractionSensitivity = clamped;
                RaiseChanged();
            }
        }
    }

    public static double SideRefractionBoost
    {
        get => _sideRefractionBoost;
        set
        {
            double clamped = Math.Clamp(value, 0.5, 2.0);
            if (Math.Abs(_sideRefractionBoost - clamped) >= 0.005)
            {
                _sideRefractionBoost = clamped;
                RaiseChanged();
            }
        }
    }

    public static int TargetFps
    {
        get => _targetFps;
        set
        {
            int clamped = Math.Clamp(value, 15, 144);
            if (_targetFps != clamped)
            {
                _targetFps = clamped;
                LiquidGlassClock.RefreshInterval();
                RaiseChanged();
            }
        }
    }

    public static int BackdropCaptureFps
    {
        get => _backdropCaptureFps;
        set
        {
            int clamped = Math.Clamp(value, 10, 120);
            if (_backdropCaptureFps != clamped)
            {
                _backdropCaptureFps = clamped;
                RaiseChanged();
            }
        }
    }

    public static bool IsDarkTheme
    {
        get => _isDarkTheme;
        set
        {
            if (_isDarkTheme != value)
            {
                _isDarkTheme = value;
                RaiseChanged();
            }
        }
    }

    public static bool EnableDxgiHardwareCapture
    {
        get => _enableDxgiHardwareCapture;
        set
        {
            if (_enableDxgiHardwareCapture != value)
            {
                _enableDxgiHardwareCapture = value;
                RaiseChanged();
            }
        }
    }

    public static event Action? ConfigChanged;

    private static void RaiseChanged()
    {
        var handler = ConfigChanged;
        if (handler == null)
        {
            return;
        }
        foreach (var d in handler.GetInvocationList())
        {
            try
            {
                ((Action)d)();
            }
            catch
            {
            }
        }
    }
}
