using System;
using System.Collections.Generic;
using System.Diagnostics;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Threading;

namespace LiquidGlassMonitor.Engine;

public static class LiquidGlassClock
{
    private static readonly Stopwatch Clock = Stopwatch.StartNew();
    private static readonly List<Action<double, double>> AmbientSubscribers = new();
    private static readonly List<Action<double, double>> FastSubscribers = new();
    private static Action<double, double>[] _ambientSnapshot = Array.Empty<Action<double, double>>();
    private static Action<double, double>[] _fastSnapshot = Array.Empty<Action<double, double>>();
    private static readonly List<WeakReference<TopLevel>> TrackedTopLevels = new();

    private static DispatcherTimer? _fallbackTimer;
    private static bool _rafScheduled;
    private static double _lastRafSeconds;
    private static double _lastDispatchSeconds;
    private static double _phaseAccumulator;
    private static bool _isTicking;
    private static int _fpsFrameCount;
    private static double _fpsWindowStart;

    public static double MeasuredRenderFps { get; private set; }
    public static double ElapsedSeconds => Clock.Elapsed.TotalSeconds;

    public static void AttachTopLevel(TopLevel? topLevel)
    {
        if (topLevel == null)
        {
            return;
        }

        for (int i = TrackedTopLevels.Count - 1; i >= 0; i--)
        {
            if (!TrackedTopLevels[i].TryGetTarget(out var target))
            {
                TrackedTopLevels.RemoveAt(i);
            }
            else if (ReferenceEquals(target, topLevel))
            {
                EnsureLoopRunning();
                return;
            }
        }

        TrackedTopLevels.Add(new WeakReference<TopLevel>(topLevel));
        EnsureLoopRunning();
    }

    public static void SubscribeAmbient(Action<double, double> callback)
    {
        if (!AmbientSubscribers.Contains(callback))
        {
            AmbientSubscribers.Add(callback);
            _ambientSnapshot = AmbientSubscribers.ToArray();
        }
        EnsureLoopRunning();
    }

    public static void UnsubscribeAmbient(Action<double, double> callback)
    {
        if (AmbientSubscribers.Remove(callback))
        {
            _ambientSnapshot = AmbientSubscribers.Count > 0 ? AmbientSubscribers.ToArray() : Array.Empty<Action<double, double>>();
        }
        EnsureLoopRunning();
    }

    public static void SubscribeFast(Action<double, double> callback)
    {
        if (!FastSubscribers.Contains(callback))
        {
            FastSubscribers.Add(callback);
            _fastSnapshot = FastSubscribers.ToArray();
        }
        EnsureLoopRunning();
    }

    public static void UnsubscribeFast(Action<double, double> callback)
    {
        if (FastSubscribers.Remove(callback))
        {
            _fastSnapshot = FastSubscribers.Count > 0 ? FastSubscribers.ToArray() : Array.Empty<Action<double, double>>();
        }
        EnsureLoopRunning();
    }

    public static void RefreshInterval()
    {
        if (Dispatcher.UIThread.CheckAccess())
        {
            _phaseAccumulator = 0.0;
            EnsureLoopRunning();
        }
        else
        {
            Dispatcher.UIThread.Post(() =>
            {
                _phaseAccumulator = 0.0;
                EnsureLoopRunning();
            }, DispatcherPriority.Normal);
        }
    }

    public static bool IsHostWindowActiveAndVisible(Visual visual)
    {
        if (!visual.IsVisible)
        {
            return false;
        }
        var topLevel = TopLevel.GetTopLevel(visual);
        if (topLevel == null || !topLevel.IsVisible)
        {
            return false;
        }
        return topLevel is not Window w || w.WindowState != WindowState.Minimized;
    }

    private static TopLevel? FindActiveTopLevel()
    {
        for (int i = TrackedTopLevels.Count - 1; i >= 0; i--)
        {
            if (!TrackedTopLevels[i].TryGetTarget(out var target))
            {
                TrackedTopLevels.RemoveAt(i);
                continue;
            }
            if (!target.IsVisible)
            {
                continue;
            }
            if (target is Window w && w.WindowState == WindowState.Minimized)
            {
                continue;
            }
            return target;
        }
        return null;
    }

    private static void EnsureLoopRunning()
    {
        if (AmbientSubscribers.Count == 0 && FastSubscribers.Count == 0)
        {
            _fallbackTimer?.Stop();
            MeasuredRenderFps = 0.0;
            return;
        }

        var active = FindActiveTopLevel();
        if (active != null)
        {
            _fallbackTimer?.Stop();
            if (!_rafScheduled)
            {
                _rafScheduled = true;
                _lastRafSeconds = ElapsedSeconds;
                _lastDispatchSeconds = _lastRafSeconds;
                _fpsWindowStart = _lastRafSeconds;
                _fpsFrameCount = 0;
                active.RequestAnimationFrame(OnAnimationFrame);
            }
            return;
        }

        int targetFps = Math.Clamp(LiquidGlassConfig.TargetFps, 15, 144);
        var interval = TimeSpan.FromMilliseconds(Math.Clamp(1000.0 / targetFps, 8.0, 100.0));
        if (_fallbackTimer == null)
        {
            _fallbackTimer = new DispatcherTimer(interval, DispatcherPriority.Background, (_, _) =>
            {
                if (FindActiveTopLevel() != null)
                {
                    EnsureLoopRunning();
                    return;
                }
                DispatchSubscribers(ElapsedSeconds);
            });
            _lastDispatchSeconds = ElapsedSeconds;
            _fallbackTimer.Start();
        }
        else
        {
            _fallbackTimer.Interval = interval;
            if (!_fallbackTimer.IsEnabled)
            {
                _lastDispatchSeconds = ElapsedSeconds;
                _fallbackTimer.Start();
            }
        }
    }

    private static void OnAnimationFrame(TimeSpan timestamp)
    {
        _rafScheduled = false;
        if (AmbientSubscribers.Count == 0 && FastSubscribers.Count == 0)
        {
            MeasuredRenderFps = 0.0;
            return;
        }

        double now = ElapsedSeconds;
        double dt = Math.Clamp(now - _lastRafSeconds, 0.0005, 0.1);
        _lastRafSeconds = now;

        var active = FindActiveTopLevel();
        if (active != null)
        {
            _rafScheduled = true;
            active.RequestAnimationFrame(OnAnimationFrame);
        }
        else
        {
            EnsureLoopRunning();
            return;
        }

        int targetFps = Math.Clamp(LiquidGlassConfig.TargetFps, 15, 144);
        int effectiveFps = FastSubscribers.Count > 0 ? Math.Max(targetFps, 60) : targetFps;
        double step = 1.0 / effectiveFps;
        _phaseAccumulator += dt;
        if (_phaseAccumulator + 0.0018 < step)
        {
            return;
        }

        _phaseAccumulator = Math.Max(0.0, Math.Min(_phaseAccumulator - step, step));
        DispatchSubscribers(now);
    }

    private static void DispatchSubscribers(double now)
    {
        if (_isTicking)
        {
            return;
        }
        _isTicking = true;
        try
        {
            double dt = Math.Clamp(now - _lastDispatchSeconds, 0.001, 0.05);
            _lastDispatchSeconds = now;

            _fpsFrameCount++;
            double windowElapsed = now - _fpsWindowStart;
            if (windowElapsed >= 0.5)
            {
                MeasuredRenderFps = _fpsFrameCount / windowElapsed;
                _fpsFrameCount = 0;
                _fpsWindowStart = now;
            }

            var fast = _fastSnapshot;
            for (int i = 0; i < fast.Length; i++)
            {
                try
                {
                    fast[i](now, dt);
                }
                catch
                {
                }
            }

            var ambient = _ambientSnapshot;
            for (int i = 0; i < ambient.Length; i++)
            {
                try
                {
                    ambient[i](now, dt);
                }
                catch
                {
                }
            }
        }
        finally
        {
            _isTicking = false;
        }
    }
}
