using System;
using Avalonia;
using Avalonia.Media;
using LiquidGlassMonitor.Models;

namespace LiquidGlassMonitor.Engine;

public sealed class FloatingDragPhysics
{
    private double _velSx;
    private double _velSy;
    private double _velRot;
    private double _velSkew;
    private double _velOx;
    private double _velOy;
    private double _velRefract;

    private double _targetSx = 1.0;
    private double _targetSy = 1.0;
    private double _targetRot;
    private double _targetSkew;
    private double _targetOx;
    private double _targetOy;
    private double _targetRefract;

    private bool _isDragging;
    private bool _isHovered;

    private TransformGroup? _transformGroup;
    private ScaleTransform? _scaleTransform;
    private SkewTransform? _skewTransform;
    private RotateTransform? _rotateTransform;
    private TranslateTransform? _translateTransform;

    public double ScaleX { get; private set; } = 1.0;
    public double ScaleY { get; private set; } = 1.0;
    public double RotationDeg { get; private set; }
    public double SkewXDeg { get; private set; }
    public double OffsetX { get; private set; }
    public double OffsetY { get; private set; }
    public double DynamicRefractionBoost { get; private set; }
    public double Intensity { get; set; } = 1.0;

    public bool IsDragging => _isDragging;

    public bool IsActive =>
        _isDragging
        || Math.Abs(ScaleX - _targetSx) > 0.0008
        || Math.Abs(ScaleY - _targetSy) > 0.0008
        || Math.Abs(_velSx) > 0.004
        || Math.Abs(_velSy) > 0.004
        || Math.Abs(RotationDeg - _targetRot) > 0.03
        || Math.Abs(_velRot) > 0.15
        || Math.Abs(SkewXDeg - _targetSkew) > 0.03
        || Math.Abs(_velSkew) > 0.15
        || Math.Abs(OffsetX - _targetOx) > 0.08
        || Math.Abs(OffsetY - _targetOy) > 0.08
        || Math.Abs(_velOx) > 0.35
        || Math.Abs(_velOy) > 0.35
        || Math.Abs(DynamicRefractionBoost - _targetRefract) > 0.15
        || Math.Abs(_velRefract) > 0.5;

    public void SetHovered(bool hovered)
    {
        if (_isHovered == hovered) return;
        _isHovered = hovered;
        if (!_isDragging)
        {
            double k = Math.Clamp(Intensity, 0.0, 1.5);
            _targetSx = hovered ? 1.0 + 0.018 * k : 1.0;
            _targetSy = hovered ? 1.0 + 0.018 * k : 1.0;
        }
    }

    public void BeginDrag()
    {
        _isDragging = true;
        double k = Math.Clamp(Intensity, 0.0, 1.5);
        _targetSx = 1.0 + 0.035 * k;
        _targetSy = 1.0 - 0.028 * k;
        _velSx += 0.9 * k;
        _velSy -= 1.0 * k;
        _targetRefract = 10.0 * k;
    }

    public void UpdateDragVelocity(double vx, double vy, double dt)
    {
        if (!_isDragging) return;
        double k = Math.Clamp(Intensity, 0.0, 1.5);
        if (k <= 0.01)
        {
            _targetSx = _targetSy = 1.0;
            _targetRot = _targetSkew = _targetOx = _targetOy = _targetRefract = 0.0;
            return;
        }

        double speed = Math.Sqrt(vx * vx + vy * vy);
        double normVx = Math.Tanh(vx / 1100.0);
        double normVy = Math.Tanh(vy / 1100.0);
        double speedFactor = Math.Tanh(speed / 1200.0);

        // Area-preserving squash & stretch along drag direction
        double stretchX = (Math.Abs(normVx) - Math.Abs(normVy)) * 0.105 * k;
        _targetSx = Math.Clamp(1.0 + stretchX + 0.012 * speedFactor * k, 0.87, 1.15);
        _targetSy = Math.Clamp(1.0 / _targetSx, 0.87, 1.15);

        // Gentle inertia tilt & fluid shear
        _targetRot = Math.Clamp(normVx * 6.8 * k, -7.5, 7.5);
        _targetSkew = Math.Clamp((-normVx * 5.2 - normVy * 1.4) * k, -6.5, 6.5);

        // Subtle trailing offset inside the transparent physics margin
        _targetOx = Math.Clamp(-normVx * 11.0 * k, -18.0, 18.0);
        _targetOy = Math.Clamp(-normVy * 11.0 * k, -18.0, 18.0);

        // Optical refraction thickens dynamically while moving fast
        _targetRefract = Math.Clamp(speedFactor * 22.0 * k, 0.0, 22.0);
    }

    public void EndDrag(double releaseVx, double releaseVy)
    {
        if (!_isDragging) return;
        _isDragging = false;
        double k = Math.Clamp(Intensity, 0.0, 1.5);
        double hoverScale = _isHovered ? 1.0 + 0.018 * k : 1.0;

        _targetSx = hoverScale;
        _targetSy = hoverScale;
        _targetRot = 0.0;
        _targetSkew = 0.0;
        _targetOx = 0.0;
        _targetOy = 0.0;
        _targetRefract = 0.0;

        double nx = Math.Tanh(releaseVx / 900.0);
        double ny = Math.Tanh(releaseVy / 900.0);
        _velSx += (-1.2 * Math.Abs(nx) + 1.4 * Math.Abs(ny)) * k;
        _velSy += (1.3 * Math.Abs(nx) - 1.2 * Math.Abs(ny)) * k;
        _velRot -= nx * 38.0 * k;
        _velSkew += nx * 32.0 * k;
        _velOx += nx * 130.0 * k;
        _velOy += ny * 130.0 * k;
    }

    public void TriggerMorphPulse()
    {
        double k = Math.Clamp(Intensity, 0.0, 1.5);
        if (k <= 0.01) return;
        _velSx += 2.6 * k;
        _velSy -= 2.2 * k;
        _velRefract += 160.0 * k;
        _velRot += 12.0 * k;
    }

    public void TriggerSnapBounce(DockEdge edge)
    {
        double k = Math.Clamp(Intensity, 0.0, 1.5);
        if (k <= 0.01) return;
        switch (edge)
        {
            case DockEdge.Left:
                _velSx -= 2.8 * k;
                _velSy += 2.4 * k;
                _velOx -= 150.0 * k;
                break;
            case DockEdge.Right:
                _velSx -= 2.8 * k;
                _velSy += 2.4 * k;
                _velOx += 150.0 * k;
                break;
            case DockEdge.Top:
                _velSy -= 2.8 * k;
                _velSx += 2.4 * k;
                _velOy -= 150.0 * k;
                break;
            case DockEdge.Bottom:
                _velSy -= 2.8 * k;
                _velSx += 2.4 * k;
                _velOy += 150.0 * k;
                break;
        }
        _velRefract += 120.0 * k;
    }

    public bool Step(double dt)
    {
        double clampedDt = Math.Clamp(double.IsFinite(dt) ? dt : 0.016, 0.001, 0.05);
        int substeps = Math.Max(1, (int)Math.Ceiling(clampedDt / 0.008));
        double h = clampedDt / substeps;

        double kScale = _isDragging ? 380.0 : 320.0;
        double cScale = _isDragging ? 24.0 : 10.2;
        double kRot = _isDragging ? 290.0 : 240.0;
        double cRot = _isDragging ? 21.0 : 9.2;
        double kPos = _isDragging ? 340.0 : 270.0;
        double cPos = _isDragging ? 24.0 : 11.4;
        double kRef = 220.0;
        double cRef = 16.0;

        for (int i = 0; i < substeps; i++)
        {
            _velSx += ((_targetSx - ScaleX) * kScale - _velSx * cScale) * h;
            _velSy += ((_targetSy - ScaleY) * kScale - _velSy * cScale) * h;
            ScaleX = Math.Clamp(ScaleX + _velSx * h, 0.84, 1.18);
            ScaleY = Math.Clamp(ScaleY + _velSy * h, 0.84, 1.18);

            _velRot += ((_targetRot - RotationDeg) * kRot - _velRot * cRot) * h;
            RotationDeg = Math.Clamp(RotationDeg + _velRot * h, -10.0, 10.0);

            _velSkew += ((_targetSkew - SkewXDeg) * kRot - _velSkew * cRot) * h;
            SkewXDeg = Math.Clamp(SkewXDeg + _velSkew * h, -9.0, 9.0);

            _velOx += ((_targetOx - OffsetX) * kPos - _velOx * cPos) * h;
            _velOy += ((_targetOy - OffsetY) * kPos - _velOy * cPos) * h;
            OffsetX = Math.Clamp(OffsetX + _velOx * h, -28.0, 28.0);
            OffsetY = Math.Clamp(OffsetY + _velOy * h, -28.0, 28.0);

            _velRefract += ((_targetRefract - DynamicRefractionBoost) * kRef - _velRefract * cRef) * h;
            DynamicRefractionBoost = Math.Clamp(DynamicRefractionBoost + _velRefract * h, 0.0, 26.0);
        }

        if (!IsActive)
        {
            ScaleX = _targetSx;
            ScaleY = _targetSy;
            RotationDeg = _targetRot;
            SkewXDeg = _targetSkew;
            OffsetX = _targetOx;
            OffsetY = _targetOy;
            DynamicRefractionBoost = _targetRefract;
            _velSx = _velSy = _velRot = _velSkew = _velOx = _velOy = _velRefract = 0.0;
            return false;
        }

        return true;
    }

    public void ApplyTo(Visual target)
    {
        if (_transformGroup == null)
        {
            _scaleTransform = new ScaleTransform(1.0, 1.0);
            _skewTransform = new SkewTransform(0.0, 0.0);
            _rotateTransform = new RotateTransform(0.0);
            _translateTransform = new TranslateTransform(0.0, 0.0);
            _transformGroup = new TransformGroup();
            _transformGroup.Children.Add(_scaleTransform);
            _transformGroup.Children.Add(_skewTransform);
            _transformGroup.Children.Add(_rotateTransform);
            _transformGroup.Children.Add(_translateTransform);
        }

        _scaleTransform!.ScaleX = ScaleX;
        _scaleTransform.ScaleY = ScaleY;
        _skewTransform!.AngleX = SkewXDeg;
        _rotateTransform!.Angle = RotationDeg;
        _translateTransform!.X = OffsetX;
        _translateTransform.Y = OffsetY;
        target.RenderTransformOrigin = RelativePoint.Center;
        if (!ReferenceEquals(target.RenderTransform, _transformGroup))
        {
            target.RenderTransform = _transformGroup;
        }
    }

    public void Reset(Visual? target = null)
    {
        _isDragging = false;
        _isHovered = false;
        ScaleX = ScaleY = _targetSx = _targetSy = 1.0;
        RotationDeg = _targetRot = 0.0;
        SkewXDeg = _targetSkew = 0.0;
        OffsetX = OffsetY = _targetOx = _targetOy = 0.0;
        DynamicRefractionBoost = _targetRefract = 0.0;
        _velSx = _velSy = _velRot = _velSkew = _velOx = _velOy = _velRefract = 0.0;
        if (target != null && ReferenceEquals(target.RenderTransform, _transformGroup))
        {
            _scaleTransform!.ScaleX = 1.0;
            _scaleTransform.ScaleY = 1.0;
            _skewTransform!.AngleX = 0.0;
            _rotateTransform!.Angle = 0.0;
            _translateTransform!.X = 0.0;
            _translateTransform.Y = 0.0;
        }
    }
}
