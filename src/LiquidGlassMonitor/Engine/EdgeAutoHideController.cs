using System;
using Avalonia;
using LiquidGlassMonitor.Models;

namespace LiquidGlassMonitor.Engine;

public sealed class EdgeAutoHideController
{
    private double _hideVel;
    private double _targetHide;
    private double _timeSinceCursorLeftMs;
    private bool _cursorWasInside;

    public DockEdge DockedEdge { get; set; } = DockEdge.None;
    public bool IsHidden { get; private set; }
    public double HideProgress { get; private set; }

    public void SetDockedEdge(DockEdge edge, bool startVisible = true)
    {
        DockedEdge = edge;
        _timeSinceCursorLeftMs = 0.0;
        if (edge == DockEdge.None || startVisible)
        {
            IsHidden = false;
            _targetHide = 0.0;
            if (edge == DockEdge.None)
            {
                HideProgress = 0.0;
                _hideVel = 0.0;
            }
        }
    }

    public void ForceReveal()
    {
        IsHidden = false;
        _targetHide = 0.0;
        _timeSinceCursorLeftMs = 0.0;
    }

    public bool UpdateAutoHideState(bool enabled, bool isDragging, bool isMenuOrSettingsOpen,
        bool cursorInWakeZone, double dtMs, double hideDelayMs)
    {
        if (!enabled || DockedEdge == DockEdge.None || isDragging || isMenuOrSettingsOpen)
        {
            _timeSinceCursorLeftMs = 0.0;
            bool wasHidden = IsHidden;
            IsHidden = false;
            _targetHide = 0.0;
            return wasHidden;
        }

        if (cursorInWakeZone)
        {
            _cursorWasInside = true;
            _timeSinceCursorLeftMs = 0.0;
            if (IsHidden)
            {
                IsHidden = false;
                _targetHide = 0.0;
                return true;
            }
        }
        else
        {
            _timeSinceCursorLeftMs += Math.Clamp(dtMs, 0.0, 200.0);
            if (!IsHidden && _timeSinceCursorLeftMs >= Math.Max(150.0, hideDelayMs))
            {
                _cursorWasInside = false;
                IsHidden = true;
                _targetHide = 1.0;
                return true;
            }
            if (_cursorWasInside && _timeSinceCursorLeftMs < hideDelayMs)
            {
                return false;
            }
        }
        return false;
    }

    public bool Step(double dt)
    {
        double clamped = Math.Clamp(dt, 0.001, 0.05);
        int substeps = Math.Max(1, (int)Math.Ceiling(clamped / 0.008));
        double h = clamped / substeps;
        // Slightly snappier reveal than hide for great responsiveness
        double stiffness = _targetHide < HideProgress ? 260.0 : 190.0;
        double damping = _targetHide < HideProgress ? 24.0 : 21.0;

        for (int i = 0; i < substeps; i++)
        {
            _hideVel += ((_targetHide - HideProgress) * stiffness - _hideVel * damping) * h;
            HideProgress = Math.Clamp(HideProgress + _hideVel * h, 0.0, 1.0);
        }

        if (Math.Abs(HideProgress - _targetHide) < 0.0015 && Math.Abs(_hideVel) < 0.01)
        {
            HideProgress = _targetHide;
            _hideVel = 0.0;
            return false;
        }
        return true;
    }

    public static DockEdge DetectSnapEdge(Rect visibleGlassScreenRect, Rect workArea, double snapDistance)
    {
        double dLeft = Math.Abs(visibleGlassScreenRect.Left - workArea.Left);
        double dRight = Math.Abs(workArea.Right - visibleGlassScreenRect.Right);
        double dTop = Math.Abs(visibleGlassScreenRect.Top - workArea.Top);
        double dBottom = Math.Abs(workArea.Bottom - visibleGlassScreenRect.Bottom);

        double best = snapDistance;
        DockEdge bestEdge = DockEdge.None;

        if (dLeft <= best) { best = dLeft; bestEdge = DockEdge.Left; }
        if (dRight < best) { best = dRight; bestEdge = DockEdge.Right; }
        if (dTop < best) { best = dTop; bestEdge = DockEdge.Top; }
        if (dBottom < best) { best = dBottom; bestEdge = DockEdge.Bottom; }

        return bestEdge;
    }

    public static PixelPoint ComputeTargetWindowOrigin(
        Rect workArea,
        Size visibleGlassLogicalSize,
        double physicsMarginLogical,
        double renderScaling,
        DockEdge edge,
        double hideProgress,
        double peekWidthPx,
        PixelPoint currentVisibleTopLeft)
    {
        double s = Math.Max(0.5, renderScaling);
        double glassW = visibleGlassLogicalSize.Width * s;
        double glassH = visibleGlassLogicalSize.Height * s;
        double marginPx = physicsMarginLogical * s;
        double hp = Math.Clamp(hideProgress, 0.0, 1.0);

        double visX = currentVisibleTopLeft.X;
        double visY = currentVisibleTopLeft.Y;

        switch (edge)
        {
            case DockEdge.Left:
                visX = workArea.Left - hp * Math.Max(0.0, glassW - peekWidthPx);
                visY = Math.Clamp(visY, workArea.Top, Math.Max(workArea.Top, workArea.Bottom - glassH));
                break;
            case DockEdge.Right:
                visX = (workArea.Right - glassW) + hp * Math.Max(0.0, glassW - peekWidthPx);
                visY = Math.Clamp(visY, workArea.Top, Math.Max(workArea.Top, workArea.Bottom - glassH));
                break;
            case DockEdge.Top:
                visY = workArea.Top - hp * Math.Max(0.0, glassH - peekWidthPx);
                visX = Math.Clamp(visX, workArea.Left, Math.Max(workArea.Left, workArea.Right - glassW));
                break;
            case DockEdge.Bottom:
                visY = (workArea.Bottom - glassH) + hp * Math.Max(0.0, glassH - peekWidthPx);
                visX = Math.Clamp(visX, workArea.Left, Math.Max(workArea.Left, workArea.Right - glassW));
                break;
        }

        return new PixelPoint((int)Math.Round(visX - marginPx), (int)Math.Round(visY - marginPx));
    }

    public static bool IsCursorInWakeZone(
        PixelPoint cursor,
        Rect workArea,
        Rect visibleGlassScreenRect,
        DockEdge edge,
        bool isHidden,
        double wakeMarginPx = 12.0)
    {
        if (edge == DockEdge.None)
        {
            return visibleGlassScreenRect.Inflate(wakeMarginPx).Contains(new Point(cursor.X, cursor.Y));
        }

        if (!isHidden)
        {
            return visibleGlassScreenRect.Inflate(wakeMarginPx).Contains(new Point(cursor.X, cursor.Y));
        }

        double triggerStrip = Math.Max(14.0, wakeMarginPx + 4.0);
        return edge switch
        {
            DockEdge.Left => cursor.X >= workArea.Left - 4 && cursor.X <= workArea.Left + triggerStrip
                && cursor.Y >= visibleGlassScreenRect.Top - 16 && cursor.Y <= visibleGlassScreenRect.Bottom + 16,
            DockEdge.Right => cursor.X >= workArea.Right - triggerStrip && cursor.X <= workArea.Right + 4
                && cursor.Y >= visibleGlassScreenRect.Top - 16 && cursor.Y <= visibleGlassScreenRect.Bottom + 16,
            DockEdge.Top => cursor.Y >= workArea.Top - 4 && cursor.Y <= workArea.Top + triggerStrip
                && cursor.X >= visibleGlassScreenRect.Left - 16 && cursor.X <= visibleGlassScreenRect.Right + 16,
            DockEdge.Bottom => cursor.Y >= workArea.Bottom - triggerStrip && cursor.Y <= workArea.Bottom + 4
                && cursor.X >= visibleGlassScreenRect.Left - 16 && cursor.X <= visibleGlassScreenRect.Right + 16,
            _ => false
        };
    }
}
