using System;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;
using Avalonia.Platform;
using Avalonia.Rendering.SceneGraph;
using Avalonia.Skia;
using LiquidGlassMonitor.Engine;
using SkiaSharp;

namespace LiquidGlassMonitor.Controls;

public class LiquidGlassSurface : Decorator
{
    private sealed class GlassDrawOp : ICustomDrawOperation, IEquatable<ICustomDrawOperation>
    {
        private readonly Rect _glassBounds;
        private readonly float _radius;
        private readonly float _strength;
        private readonly float _transparency;
        private readonly float _edgeStart;
        private readonly float _sideBoost;
        private readonly float _time;
        private readonly SKPoint _mouse;
        private readonly float _hover;
        private readonly float _press;
        private readonly SKPoint _ripplePos;
        private readonly float _rippleRadius;
        private readonly float _rippleAlpha;
        private readonly bool _isDark;
        private readonly float _tintR;
        private readonly float _tintG;
        private readonly float _tintB;
        private readonly float _tintA;
        private readonly LiquidGlassBackdropMode _mode;
        private readonly bool _enableShadow;
        private readonly SKPoint _winOrigin;
        private readonly SKSize _winSize;
        private readonly nint _hwnd;
        private readonly PixelPoint _winScreenOrigin;

        [ThreadStatic] private static SKMaskFilter? _darkShadowBlur;
        [ThreadStatic] private static SKMaskFilter? _lightShadowBlur;
        [ThreadStatic] private static SKPaint? _glassPaint;
        [ThreadStatic] private static SKPaint? _shadowPaint;
        [ThreadStatic] private static SKRoundRect? _shadowRoundRect;
        [ThreadStatic] private static SKRuntimeEffectUniforms? _backdropUniforms;
        [ThreadStatic] private static SKRuntimeEffectChildren? _backdropChildren;
        [ThreadStatic] private static SKRuntimeEffectUniforms? _procUniforms;
        [ThreadStatic] private static float[]? _f2Size;
        [ThreadStatic] private static float[]? _f2SnapTL;
        [ThreadStatic] private static float[]? _f2SnapAxisX;
        [ThreadStatic] private static float[]? _f2SnapAxisY;
        [ThreadStatic] private static float[]? _f2SnapMaxPx;
        [ThreadStatic] private static float[]? _f2Mouse;
        [ThreadStatic] private static float[]? _f2RipplePos;
        [ThreadStatic] private static float[]? _f2WinOrigin;
        [ThreadStatic] private static float[]? _f2WinSize;
        [ThreadStatic] private static float[]? _f4Tint;

        public Rect Bounds { get; }

        public GlassDrawOp(
            Rect glassBounds, float radius, float strength, float transparency,
            float edgeStart, float sideBoost, float time,
            SKPoint mouse, float hover, float press,
            SKPoint ripplePos, float rippleRadius, float rippleAlpha,
            bool isDark, float tintR, float tintG, float tintB, float tintA,
            LiquidGlassBackdropMode mode, bool enableShadow,
            SKPoint winOrigin, SKSize winSize, nint hwnd, PixelPoint winScreenOrigin)
        {
            _glassBounds = glassBounds;
            Bounds = enableShadow
                ? new Rect(glassBounds.X - 38.0, glassBounds.Y - 30.0, glassBounds.Width + 76.0, glassBounds.Height + 80.0)
                : glassBounds;
            _radius = radius;
            _strength = strength;
            _transparency = transparency;
            _edgeStart = edgeStart;
            _sideBoost = sideBoost;
            _time = time;
            _mouse = mouse;
            _hover = hover;
            _press = press;
            _ripplePos = ripplePos;
            _rippleRadius = rippleRadius;
            _rippleAlpha = rippleAlpha;
            _isDark = isDark;
            _tintR = tintR;
            _tintG = tintG;
            _tintB = tintB;
            _tintA = tintA;
            _mode = mode;
            _enableShadow = enableShadow;
            _winOrigin = winOrigin;
            _winSize = winSize;
            _hwnd = hwnd;
            _winScreenOrigin = winScreenOrigin;
        }

        public void Dispose() { }
        public bool HitTest(Point p) => _glassBounds.Contains(p);
        public bool Equals(ICustomDrawOperation? other) => false;

        public void Render(ImmediateDrawingContext context)
        {
            try
            {
                RenderCore(context);
            }
            catch
            {
            }
        }

        private static float[] Fill2(ref float[]? slot, float a, float b)
        {
            var arr = slot ??= new float[2];
            arr[0] = a;
            arr[1] = b;
            return arr;
        }

        private static float[] Fill4(ref float[]? slot, float a, float b, float c, float d)
        {
            var arr = slot ??= new float[4];
            arr[0] = a;
            arr[1] = b;
            arr[2] = c;
            arr[3] = d;
            return arr;
        }

        private void RenderCore(ImmediateDrawingContext context)
        {
            var leaseFeature = context.TryGetFeature<ISkiaSharpApiLeaseFeature>();
            if (leaseFeature == null) return;
            using var lease = leaseFeature.Lease();
            var canvas = lease.SkCanvas;
            bool hasGpu = lease.GrContext != null;

            float w = (float)_glassBounds.Width;
            float h = (float)_glassBounds.Height;
            float rd = Math.Clamp(_radius, 1f, Math.Min(w, h) * 0.5f);

            var m = canvas.TotalMatrix;
            var p0 = m.MapPoint(0f, 0f);
            var px = m.MapPoint(1f, 0f);
            var py = m.MapPoint(0f, 1f);
            var axisX = new SKPoint(px.X - p0.X, px.Y - p0.Y);
            var axisY = new SKPoint(py.X - p0.X, py.Y - p0.Y);
            float sx = MathF.Sqrt(axisX.X * axisX.X + axisX.Y * axisX.Y);
            float sy = MathF.Sqrt(axisY.X * axisY.X + axisY.Y * axisY.Y);
            float dpi = Math.Clamp((sx + sy) * 0.5f, 0.5f, 4f);

            if (_enableShadow)
            {
                DrawDropShadow(canvas, w, h, rd, _isDark);
            }

            SKImage? snapImg = null;
            SKShader? cachedShader = null;
            SKShader? ownedShader = null;
            SKBitmap? fallbackBmp = null;
            int imgW = 0, imgH = 0;
            SKPoint snapTL = default;
            SKPoint snapAxisX = new(dpi, 0f);
            SKPoint snapAxisY = new(0f, dpi);

            try
            {
                if (_mode == LiquidGlassBackdropMode.DesktopCapture)
                {
                    var pTR = m.MapPoint(w, 0f);
                    var pBL = m.MapPoint(0f, h);
                    var pBR = m.MapPoint(w, h);
                    float sx0 = _winScreenOrigin.X + p0.X;
                    float sy0 = _winScreenOrigin.Y + p0.Y;
                    float sx1 = _winScreenOrigin.X + pTR.X;
                    float sy1 = _winScreenOrigin.Y + pTR.Y;
                    float sx2 = _winScreenOrigin.X + pBL.X;
                    float sy2 = _winScreenOrigin.Y + pBL.Y;
                    float sx3 = _winScreenOrigin.X + pBR.X;
                    float sy3 = _winScreenOrigin.Y + pBR.Y;
                    int pad = (int)Math.Ceiling(24f * dpi);
                    int minX = (int)MathF.Floor(MathF.Min(MathF.Min(sx0, sx1), MathF.Min(sx2, sx3))) - pad;
                    int minY = (int)MathF.Floor(MathF.Min(MathF.Min(sy0, sy1), MathF.Min(sy2, sy3))) - pad;
                    int maxX = (int)MathF.Ceiling(MathF.Max(MathF.Max(sx0, sx1), MathF.Max(sx2, sx3))) + pad;
                    int maxY = (int)MathF.Ceiling(MathF.Max(MathF.Max(sy0, sy1), MathF.Max(sy2, sy3))) + pad;

                    if (hasGpu)
                    {
                        cachedShader = DesktopBackdropCaptureService.Instance.AcquireBackdropShader(
                            _hwnd, minX, minY, maxX, maxY, out int ox, out int oy, out imgW, out imgH);
                        if (cachedShader != null)
                        {
                            snapTL = new SKPoint(sx0 - ox, sy0 - oy);
                            snapAxisX = axisX;
                            snapAxisY = axisY;
                        }
                    }
                    else
                    {
                        fallbackBmp = DesktopBackdropCaptureService.Instance.AcquireBackdropBitmap(
                            _hwnd, minX, minY, maxX, maxY, out int ox, out int oy);
                        if (fallbackBmp != null)
                        {
                            snapTL = new SKPoint(sx0 - ox, sy0 - oy);
                            snapAxisX = axisX;
                            snapAxisY = axisY;
                        }
                    }
                }
                else if (_mode == LiquidGlassBackdropMode.WindowBackdrop && hasGpu && lease.SkSurface != null)
                {
                    var devRect = m.MapRect(new SKRect(0f, 0f, w, h));
                    int pad = (int)Math.Ceiling(20f * dpi);
                    var clip = lease.SkSurface.Canvas.DeviceClipBounds;
                    int maxCw = clip.Width > 4 ? clip.Right : Math.Max(4, (int)Math.Ceiling(_winSize.Width * dpi));
                    int maxCh = clip.Height > 4 ? clip.Bottom : Math.Max(4, (int)Math.Ceiling(_winSize.Height * dpi));
                    int l = Math.Clamp((int)Math.Floor(devRect.Left) - pad, 0, Math.Max(0, maxCw - 2));
                    int t = Math.Clamp((int)Math.Floor(devRect.Top) - pad, 0, Math.Max(0, maxCh - 2));
                    int r = Math.Clamp((int)Math.Ceiling(devRect.Right) + pad, Math.Min(maxCw, l + 2), maxCw);
                    int b = Math.Clamp((int)Math.Ceiling(devRect.Bottom) + pad, Math.Min(maxCh, t + 2), maxCh);
                    var snapRect = new SKRectI(l, t, r, b);
                    if (snapRect.Width > 2 && snapRect.Height > 2)
                    {
                        snapImg = lease.SkSurface.Snapshot(snapRect);
                        if (snapImg != null)
                        {
                            ownedShader = snapImg.ToShader(SKShaderTileMode.Clamp, SKShaderTileMode.Clamp);
                            imgW = snapImg.Width;
                            imgH = snapImg.Height;
                            snapTL = new SKPoint(p0.X - snapRect.Left, p0.Y - snapRect.Top);
                            snapAxisX = axisX;
                            snapAxisY = axisY;
                        }
                    }
                }

                if (!hasGpu)
                {
                    if (_mode == LiquidGlassBackdropMode.DesktopCapture && fallbackBmp != null)
                    {
                        LiquidGlassSoftwareFallback.RenderBackdropGlass(
                            canvas, fallbackBmp, w, h, rd, dpi, _strength, _transparency,
                            _edgeStart, _sideBoost, _isDark, snapTL, snapAxisX, snapAxisY, _mouse);
                    }
                    else
                    {
                        DrawSimpleFallback(canvas, w, h, rd, _isDark, _transparency);
                    }
                    return;
                }

                var backdropShader = ownedShader ?? cachedShader;
                var backdropEffect = LiquidGlassShaderEngine.GlassBackdropEffect;
                if (backdropShader != null && backdropEffect != null)
                {
                    var u = _backdropUniforms ??= new SKRuntimeEffectUniforms(backdropEffect);
                    u["uSize"] = Fill2(ref _f2Size, w, h);
                    u["uSnapTL"] = Fill2(ref _f2SnapTL, snapTL.X, snapTL.Y);
                    u["uSnapAxisX"] = Fill2(ref _f2SnapAxisX, snapAxisX.X, snapAxisX.Y);
                    u["uSnapAxisY"] = Fill2(ref _f2SnapAxisY, snapAxisY.X, snapAxisY.Y);
                    u["uSnapMaxPx"] = Fill2(ref _f2SnapMaxPx, Math.Max(1f, imgW - 0.5f), Math.Max(1f, imgH - 0.5f));
                    u["uRadius"] = rd;
                    u["uDpi"] = dpi;
                    u["uStrength"] = _strength;
                    u["uTransparency"] = _transparency;
                    u["uEdgeStart"] = _edgeStart;
                    u["uSideBoost"] = _sideBoost;
                    u["uTime"] = _time;
                    u["uMouse"] = Fill2(ref _f2Mouse, _mouse.X, _mouse.Y);
                    u["uHover"] = _hover;
                    u["uPress"] = _press;
                    u["uRipplePos"] = Fill2(ref _f2RipplePos, _ripplePos.X, _ripplePos.Y);
                    u["uRippleRadius"] = _rippleRadius;
                    u["uRippleAlpha"] = _rippleAlpha;
                    u["uIsDark"] = _isDark ? 1f : 0f;
                    u["uTint"] = Fill4(ref _f4Tint, _tintR, _tintG, _tintB, _tintA);

                    var children = _backdropChildren ??= new SKRuntimeEffectChildren(backdropEffect);
                    children["uBackdrop"] = backdropShader;
                    using var shader = backdropEffect.ToShader(false, u, children);
                    if (shader != null)
                    {
                        var paint = _glassPaint ??= new SKPaint { IsAntialias = true, FilterQuality = SKFilterQuality.Low };
                        paint.Shader = shader;
                        try
                        {
                            canvas.DrawRect(0f, 0f, w, h, paint);
                            return;
                        }
                        finally
                        {
                            paint.Shader = null;
                        }
                    }
                }

                var procEffect = LiquidGlassShaderEngine.GlassProceduralEffect;
                if (procEffect != null)
                {
                    var u = _procUniforms ??= new SKRuntimeEffectUniforms(procEffect);
                    u["uSize"] = Fill2(ref _f2Size, w, h);
                    u["uWinOrigin"] = Fill2(ref _f2WinOrigin, _winOrigin.X, _winOrigin.Y);
                    u["uWinSize"] = Fill2(ref _f2WinSize, _winSize.Width, _winSize.Height);
                    u["uRadius"] = rd;
                    u["uDpi"] = dpi;
                    u["uStrength"] = _strength;
                    u["uTransparency"] = _transparency;
                    u["uEdgeStart"] = _edgeStart;
                    u["uSideBoost"] = _sideBoost;
                    u["uTime"] = _time;
                    u["uMouse"] = Fill2(ref _f2Mouse, _mouse.X, _mouse.Y);
                    u["uHover"] = _hover;
                    u["uPress"] = _press;
                    u["uRipplePos"] = Fill2(ref _f2RipplePos, _ripplePos.X, _ripplePos.Y);
                    u["uRippleRadius"] = _rippleRadius;
                    u["uRippleAlpha"] = _rippleAlpha;
                    u["uIsDark"] = _isDark ? 1f : 0f;
                    u["uTint"] = Fill4(ref _f4Tint, _tintR, _tintG, _tintB, _tintA);
                    using var shader = procEffect.ToShader(false, u);
                    if (shader != null)
                    {
                        var paint = _glassPaint ??= new SKPaint { IsAntialias = true, FilterQuality = SKFilterQuality.Low };
                        paint.Shader = shader;
                        try
                        {
                            canvas.DrawRect(0f, 0f, w, h, paint);
                            return;
                        }
                        finally
                        {
                            paint.Shader = null;
                        }
                    }
                }

                DrawSimpleFallback(canvas, w, h, rd, _isDark, _transparency);
            }
            finally
            {
                if (ownedShader != null && _backdropChildren != null)
                {
                    _backdropChildren["uBackdrop"] = null;
                }
                ownedShader?.Dispose();
                snapImg?.Dispose();
            }
        }

        private static void DrawSimpleFallback(SKCanvas canvas, float w, float h, float rd, bool isDark, float transparency)
        {
            using var rr = new SKRoundRect(new SKRect(0f, 0f, w, h), rd, rd);
            byte alpha = (byte)Math.Clamp((int)((1f - transparency * 0.62f) * 195f), 60, 200);
            using var fill = new SKPaint
            {
                Color = isDark ? new SKColor(24, 34, 58, alpha) : new SKColor(250, 252, 255, alpha),
                IsAntialias = true
            };
            canvas.DrawRoundRect(rr, fill);
            using var stroke = new SKPaint
            {
                Color = isDark ? new SKColor(255, 255, 255, 118) : new SKColor(80, 100, 145, 95),
                Style = SKPaintStyle.Stroke,
                StrokeWidth = 1f,
                IsAntialias = true
            };
            canvas.DrawRoundRect(rr, stroke);
        }

        private static void DrawDropShadow(SKCanvas canvas, float w, float h, float rd, bool isDark)
        {
            var blur = isDark
                ? (_darkShadowBlur ??= SKMaskFilter.CreateBlur(SKBlurStyle.Normal, 14f))
                : (_lightShadowBlur ??= SKMaskFilter.CreateBlur(SKBlurStyle.Normal, 10f));
            var paint = _shadowPaint ??= new SKPaint { IsAntialias = true };
            paint.Color = isDark ? new SKColor(0, 0, 0, 96) : new SKColor(15, 28, 65, 38);
            paint.MaskFilter = blur;
            var rr = _shadowRoundRect ??= new SKRoundRect();
            rr.SetRect(new SKRect(1f, 8f, w - 1f, h + 8f), rd, rd);
            canvas.DrawRoundRect(rr, paint);
        }
    }

    public static readonly StyledProperty<CornerRadius> CornerRadiusProperty =
        AvaloniaProperty.Register<LiquidGlassSurface, CornerRadius>(nameof(CornerRadius), new CornerRadius(24.0));

    public static readonly StyledProperty<Color> TintColorProperty =
        AvaloniaProperty.Register<LiquidGlassSurface, Color>(nameof(TintColor), Colors.Transparent);

    public static readonly StyledProperty<double> TintOpacityProperty =
        AvaloniaProperty.Register<LiquidGlassSurface, double>(nameof(TintOpacity), 0.0);

    public static readonly StyledProperty<bool?> IsDarkOverrideProperty =
        AvaloniaProperty.Register<LiquidGlassSurface, bool?>(nameof(IsDarkOverride), null);

    public static readonly StyledProperty<double> ExtraRefractionStrengthProperty =
        AvaloniaProperty.Register<LiquidGlassSurface, double>(nameof(ExtraRefractionStrength), 0.0);

    public static readonly StyledProperty<bool> EnableShadowProperty =
        AvaloniaProperty.Register<LiquidGlassSurface, bool>(nameof(EnableShadow), true);

    public static readonly StyledProperty<LiquidGlassBackdropMode> BackdropModeProperty =
        AvaloniaProperty.Register<LiquidGlassSurface, LiquidGlassBackdropMode>(nameof(BackdropMode), LiquidGlassBackdropMode.DesktopCapture);

    private double _hoverLevel;
    private double _targetHover;
    private double _pressLevel;
    private double _targetPress;
    private Point _mousePos = new(60, 20);
    private Point _targetMousePos = new(60, 20);
    private bool _hasMousePos;
    private Point _ripplePos;
    private double _rippleRadius;
    private double _rippleAlpha;
    private bool _ambientSubscribed;
    private bool _fastSubscribed;
    private double _lastStatsSampleTime = -1.0;

    public CornerRadius CornerRadius { get => GetValue(CornerRadiusProperty); set => SetValue(CornerRadiusProperty, value); }
    public Color TintColor { get => GetValue(TintColorProperty); set => SetValue(TintColorProperty, value); }
    public double TintOpacity { get => GetValue(TintOpacityProperty); set => SetValue(TintOpacityProperty, value); }
    public bool? IsDarkOverride { get => GetValue(IsDarkOverrideProperty); set => SetValue(IsDarkOverrideProperty, value); }
    public double ExtraRefractionStrength { get => GetValue(ExtraRefractionStrengthProperty); set => SetValue(ExtraRefractionStrengthProperty, value); }
    public bool EnableShadow { get => GetValue(EnableShadowProperty); set => SetValue(EnableShadowProperty, value); }
    public LiquidGlassBackdropMode BackdropMode { get => GetValue(BackdropModeProperty); set => SetValue(BackdropModeProperty, value); }

    public event Action<float, byte, byte, byte>? BackdropStatsSampled;

    static LiquidGlassSurface()
    {
        AffectsRender<LiquidGlassSurface>(
            CornerRadiusProperty, TintColorProperty, TintOpacityProperty,
            IsDarkOverrideProperty, ExtraRefractionStrengthProperty,
            EnableShadowProperty, BackdropModeProperty);
    }

    public LiquidGlassSurface()
    {
        ClipToBounds = false;
    }

    protected override void OnAttachedToVisualTree(VisualTreeAttachmentEventArgs e)
    {
        base.OnAttachedToVisualTree(e);
        LiquidGlassClock.AttachTopLevel(TopLevel.GetTopLevel(this));
        LiquidGlassConfig.ConfigChanged += OnConfigChanged;
        if (!_ambientSubscribed)
        {
            _ambientSubscribed = true;
            LiquidGlassClock.SubscribeAmbient(OnAmbientTick);
        }
        InvalidateVisual();
    }

    protected override void OnDetachedFromVisualTree(VisualTreeAttachmentEventArgs e)
    {
        base.OnDetachedFromVisualTree(e);
        LiquidGlassConfig.ConfigChanged -= OnConfigChanged;
        if (_ambientSubscribed)
        {
            _ambientSubscribed = false;
            LiquidGlassClock.UnsubscribeAmbient(OnAmbientTick);
        }
        StopFastLoop();
    }

    private void OnConfigChanged() => InvalidateVisual();

    private void OnAmbientTick(double now, double dt)
    {
        if (!LiquidGlassClock.IsHostWindowActiveAndVisible(this) || Bounds.Width < 2 || Bounds.Height < 2)
        {
            return;
        }
        if (!_fastSubscribed)
        {
            InvalidateVisual();
        }
    }

    public void FeedPointer(Point localPos, bool hovered, bool pressed)
    {
        _targetMousePos = localPos;
        if (!_hasMousePos)
        {
            _mousePos = localPos;
            _hasMousePos = true;
        }
        _targetHover = hovered ? 1.0 : 0.0;
        _targetPress = pressed ? 1.0 : 0.0;
        StartFastLoop();
    }

    public void TriggerRipple(Point localPos)
    {
        _ripplePos = localPos;
        _rippleRadius = 6.0;
        _rippleAlpha = 0.95;
        StartFastLoop();
    }

    private void StartFastLoop()
    {
        if (!_fastSubscribed)
        {
            _fastSubscribed = true;
            LiquidGlassClock.SubscribeFast(OnFastTick);
        }
    }

    private void StopFastLoop()
    {
        if (_fastSubscribed)
        {
            _fastSubscribed = false;
            LiquidGlassClock.UnsubscribeFast(OnFastTick);
        }
    }

    private void OnFastTick(double now, double dt)
    {
        if (!LiquidGlassClock.IsHostWindowActiveAndVisible(this))
        {
            StopFastLoop();
            return;
        }
        bool keepRunning = false;
        double blend = 1.0 - Math.Exp(-14.0 * dt);
        _hoverLevel += (_targetHover - _hoverLevel) * blend;
        _pressLevel += (_targetPress - _pressLevel) * blend;
        _mousePos = new Point(
            _mousePos.X + (_targetMousePos.X - _mousePos.X) * blend,
            _mousePos.Y + (_targetMousePos.Y - _mousePos.Y) * blend);

        if (Math.Abs(_targetHover - _hoverLevel) > 0.004
            || Math.Abs(_targetPress - _pressLevel) > 0.004
            || Math.Abs(_targetMousePos.X - _mousePos.X) > 0.5
            || Math.Abs(_targetMousePos.Y - _mousePos.Y) > 0.5)
        {
            keepRunning = true;
        }

        if (_rippleAlpha > 0.004)
        {
            double maxDim = Math.Max(140.0, Math.Max(Bounds.Width, Bounds.Height));
            _rippleRadius += maxDim * 2.15 * dt;
            _rippleAlpha *= Math.Exp(-4.6 * dt);
            keepRunning = true;
        }
        else
        {
            _rippleAlpha = 0.0;
        }

        InvalidateVisual();
        if (!keepRunning)
        {
            StopFastLoop();
        }
    }

    public override void Render(DrawingContext context)
    {
        var rect = new Rect(Bounds.Size);
        if (rect.Width < 2.0 || rect.Height < 2.0) return;

        var topLevel = TopLevel.GetTopLevel(this);
        var cr = CornerRadius;
        float radius = (float)Math.Max(Math.Max(cr.TopLeft, cr.TopRight), Math.Max(cr.BottomLeft, cr.BottomRight));
        float transparency = (float)LiquidGlassConfig.Transparency;
        float strength = (float)Math.Clamp(LiquidGlassConfig.RefractionStrength + ExtraRefractionStrength, 0.0, 180.0);
        float edgeStart = (float)LiquidGlassConfig.EdgeRefractionSensitivity;
        float sideBoost = (float)LiquidGlassConfig.SideRefractionBoost;
        bool isDark = IsDarkOverride ?? LiquidGlassConfig.IsDarkTheme;
        float elapsed = (float)LiquidGlassClock.ElapsedSeconds;
        var mouse = _hasMousePos ? _mousePos : new Point(rect.Width * 0.3, rect.Height * 0.15);

        Point winOrigin = default;
        Size winSize = new(1200, 800);
        nint hwnd = IntPtr.Zero;
        PixelPoint winScreenOrigin = default;

        if (topLevel != null)
        {
            winSize = topLevel.Bounds.Size;
            var translated = this.TranslatePoint(new Point(0, 0), topLevel);
            if (translated.HasValue) winOrigin = translated.Value;

            if (BackdropMode == LiquidGlassBackdropMode.DesktopCapture)
            {
                var handle = topLevel.TryGetPlatformHandle();
                hwnd = handle?.Handle ?? IntPtr.Zero;
                winScreenOrigin = topLevel.PointToScreen(new Point(0, 0));

                if (_lastStatsSampleTime < 0.0 || elapsed - _lastStatsSampleTime >= 0.08)
                {
                    _lastStatsSampleTime = elapsed;
                    var p0 = this.PointToScreen(new Point(0, 0));
                    var p1 = this.PointToScreen(new Point(rect.Width, rect.Height));
                    if (DesktopBackdropCaptureService.Instance.TrySampleRegionStats(
                        p0.X, p0.Y, p1.X, p1.Y, out float lum, out byte r, out byte g, out byte b))
                    {
                        BackdropStatsSampled?.Invoke(lum, r, g, b);
                    }
                }
            }
        }

        var tint = TintColor;
        float tintA = (float)Math.Clamp(TintOpacity * (tint.A / 255.0), 0.0, 1.0);
        context.Custom(new GlassDrawOp(
            rect, radius, strength, transparency, edgeStart, sideBoost, elapsed,
            new SKPoint((float)mouse.X, (float)mouse.Y), (float)_hoverLevel, (float)_pressLevel,
            new SKPoint((float)_ripplePos.X, (float)_ripplePos.Y), (float)_rippleRadius, (float)_rippleAlpha,
            isDark, tint.R / 255f, tint.G / 255f, tint.B / 255f, tintA,
            BackdropMode, EnableShadow,
            new SKPoint((float)winOrigin.X, (float)winOrigin.Y),
            new SKSize((float)Math.Max(1.0, winSize.Width), (float)Math.Max(1.0, winSize.Height)),
            hwnd, winScreenOrigin));
    }
}
