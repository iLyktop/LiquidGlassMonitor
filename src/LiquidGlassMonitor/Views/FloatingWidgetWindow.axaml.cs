using System;
using System.Collections.Generic;
using System.Linq;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Data;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Threading;
using Avalonia.VisualTree;
using LiquidGlassMonitor.Controls;
using LiquidGlassMonitor.Engine;
using LiquidGlassMonitor.Models;
using LiquidGlassMonitor.Services;
using LiquidGlassMonitor.ViewModels;

namespace LiquidGlassMonitor.Views;

public partial class FloatingWidgetWindow : Window
{
    private const double PhysicsMargin = 48.0;

    private readonly SettingsService _settingsService;
    private readonly SystemMonitorService _monitorService;
    private readonly Action _openSettingsAction;
    private readonly Action _exitAction;

    private readonly FloatingDragPhysics _dragPhysics = new();
    private readonly EdgeAutoHideController _edgeController = new();
    private readonly List<MetricDisplayItem> _items = new();
    private readonly Dictionary<string, MetricDisplayItem> _itemMap = new(StringComparer.OrdinalIgnoreCase);

    private AdaptiveColorAnalyzer ColorAnalyzer { get; }

    private WidgetShape _builtShape = (WidgetShape)(-1);
    private int _builtMetricCount = -1;
    private double _builtScale = -1;
    private double _builtWidthOff = -999;
    private double _builtHeightOff = -999;

    // Cached theme brushes updated smoothly by AdaptiveColorAnalyzer
    private SolidColorBrush _primaryBrush = new(Color.FromArgb(248, 255, 255, 255));
    private SolidColorBrush _secondaryBrush = new(Color.FromArgb(204, 226, 236, 250));
    private SolidColorBrush _mutedBrush = new(Color.FromArgb(156, 200, 214, 232));
    private SolidColorBrush _tileBgBrush = new(Color.FromArgb(34, 255, 255, 255));
    private SolidColorBrush _tileBorderBrush = new(Color.FromArgb(44, 255, 255, 255));
    private SolidColorBrush _dividerBrush = new(Color.FromArgb(38, 255, 255, 255));
    private SolidColorBrush _quickBarBgBrush = new(Color.FromArgb(62, 0, 0, 0));
    private SolidColorBrush _quickBarBorderBrush = new(Color.FromArgb(56, 255, 255, 255));
    private Color _sparkBaseColor = Color.FromArgb(42, 255, 255, 255);

    // Drag & Resize state
    private bool _isDragging;
    private bool _dragMoved;
    private int _dragStartCursorX;
    private int _dragStartCursorY;
    private PixelPoint _dragStartWinPos;
    private int _lastCursorX;
    private int _lastCursorY;
    private double _lastDragSampleSec;
    private double _dragVelX;
    private double _dragVelY;

    private bool _isResizing;
    private int _resizeStartCursorX;
    private int _resizeStartCursorY;
    private double _resizeStartScale;

    private bool _isHovered;
    private bool _isMenuOpen;
    private PixelPoint _anchorVisiblePos;
    private double _lastAutoHideCheckSec;
    private double _lastPhysicsFrameSec;
    private nint _hwnd;

    // Orb hero refs
    private RadialProgressRing? _orbRing;
    private TextBlock? _orbHeroLabel;
    private TextBlock? _orbHeroValue;
    private TextBlock? _orbSubValue;
    private TextBlock? _headerBadge;
    private Border? _headerDot;

    public bool IsSettingsWindowOpen { get; set; }

    public FloatingWidgetWindow(
        SettingsService settingsService,
        SystemMonitorService monitorService,
        AdaptiveColorAnalyzer colorAnalyzer,
        Action openSettingsAction,
        Action exitAction)
    {
        InitializeComponent();
        _settingsService = settingsService;
        _monitorService = monitorService;
        ColorAnalyzer = colorAnalyzer;
        _openSettingsAction = openSettingsAction;
        _exitAction = exitAction;

        GlassSurface.BackdropStatsSampled += OnBackdropStatsSampled;
        _settingsService.SettingsChanged += OnSettingsChanged;
        _monitorService.SnapshotsUpdated += OnSnapshotsUpdated;

        GlassHost.PointerEntered += OnGlassPointerEntered;
        GlassHost.PointerExited += OnGlassPointerExited;
        GlassHost.PointerMoved += OnGlassPointerMoved;
        GlassHost.PointerPressed += OnGlassPointerPressed;
        GlassHost.PointerReleased += OnGlassPointerReleased;
        GlassHost.PointerWheelChanged += OnGlassWheelChanged;

        ResizeGrip.PointerPressed += OnResizeGripPressed;
        ResizeGrip.PointerMoved += OnResizeGripMoved;
        ResizeGrip.PointerReleased += OnResizeGripReleased;

        if (WidgetMenu != null)
        {
            WidgetMenu.Opened += (_, _) => { _isMenuOpen = true; UpdateMenuChecks(); _edgeController.ForceReveal(); };
            WidgetMenu.Closed += (_, _) => { _isMenuOpen = false; };
        }

        Opened += OnWindowOpened;
        Closed += OnWindowClosed;
    }

    private void OnWindowOpened(object? sender, EventArgs e)
    {
        _hwnd = TryGetPlatformHandle()?.Handle ?? IntPtr.Zero;
        ApplyWindowStyles();
        DesktopBackdropCaptureService.Instance.SyncCaptureExclusionForWindow(_hwnd, true);
        LiquidGlassClock.AttachTopLevel(this);

        ApplySettingsToEngine(_settingsService.Current);
        ColorAnalyzer.ApplyMode(_settingsService.Current.GlassColorMode);
        ApplyAdaptiveThemeToUI();
        RebuildLayout(force: true);

        // Position window (saved or default right side of primary screen)
        RestoreWindowPosition();

        _lastPhysicsFrameSec = LiquidGlassClock.ElapsedSeconds;
        _lastAutoHideCheckSec = _lastPhysicsFrameSec;
        LiquidGlassClock.SubscribeFast(OnFastTick);

        if (_monitorService.LatestSnapshots.Count > 0)
        {
            OnSnapshotsUpdated(_monitorService.LatestSnapshots);
        }
    }

    private void OnWindowClosed(object? sender, EventArgs e)
    {
        LiquidGlassClock.UnsubscribeFast(OnFastTick);
        GlassSurface.BackdropStatsSampled -= OnBackdropStatsSampled;
        _settingsService.SettingsChanged -= OnSettingsChanged;
        _monitorService.SnapshotsUpdated -= OnSnapshotsUpdated;
    }

    public void ApplyWindowStyles()
    {
        var s = _settingsService.Current;
        Topmost = s.Topmost;
        if (_hwnd != IntPtr.Zero)
        {
            Win32Native.ApplyToolWindowStyle(_hwnd, s.ClickThrough);
        }
    }

    private void ApplySettingsToEngine(AppSettings s)
    {
        LiquidGlassConfig.Transparency = s.GlassTransparency;
        LiquidGlassConfig.RefractionStrength = s.RefractionStrength;
        LiquidGlassConfig.EdgeRefractionSensitivity = s.EdgeRefractionSensitivity;
        LiquidGlassConfig.SideRefractionBoost = s.SideRefractionBoost;
        LiquidGlassConfig.TargetFps = s.TargetFps;
        LiquidGlassConfig.BackdropCaptureFps = s.CaptureFps;
        LiquidGlassConfig.EnableDxgiHardwareCapture = s.EnableDxgiCapture;
        _dragPhysics.Intensity = s.DragPhysicsIntensity;

        ColorAnalyzer.ApplyMode(s.GlassColorMode);
        bool isDark = ColorAnalyzer.GetEffectiveIsDark(s.GlassColorMode);
        LiquidGlassConfig.IsDarkTheme = isDark;
        GlassSurface.IsDarkOverride = isDark;
        GlassSurface.TintColor = ColorAnalyzer.AdaptiveTintColor;
        GlassSurface.TintOpacity = ColorAnalyzer.AdaptiveTintOpacity;

        if (!s.EnableEdgeAutoHide)
        {
            _edgeController.SetDockedEdge(DockEdge.None, true);
            PeekIndicator.IsVisible = false;
        }
        else if (_edgeController.DockedEdge != s.DockedEdge && !_isDragging)
        {
            _edgeController.SetDockedEdge(s.DockedEdge, true);
        }

        UpdateMenuChecks();
    }

    private void OnSettingsChanged(AppSettings s)
    {
        Dispatcher.UIThread.Post(() =>
        {
            ApplyWindowStyles();
            ApplySettingsToEngine(s);
            ApplyAdaptiveThemeToUI();

            bool shapeChanged = _builtShape != s.Shape;
            RebuildLayout(force: false);
            if (shapeChanged)
            {
                _dragPhysics.TriggerMorphPulse();
                GlassSurface.TriggerRipple(new Point(GlassHost.Width * 0.5, GlassHost.Height * 0.5));
            }
            UpdateOrbDisplay();
        });
    }

    private void OnBackdropStatsSampled(float luminance, byte r, byte g, byte b)
    {
        double now = LiquidGlassClock.ElapsedSeconds;
        double dt = Math.Clamp(now - _lastPhysicsFrameSec, 0.016, 0.25);
        var mode = _settingsService.Current.GlassColorMode;
        bool changed = ColorAnalyzer.Update(luminance, r, g, b, dt, mode);
        if (changed)
        {
            bool isDark = ColorAnalyzer.GetEffectiveIsDark(mode);
            LiquidGlassConfig.IsDarkTheme = isDark;
            GlassSurface.IsDarkOverride = isDark;
            GlassSurface.TintColor = ColorAnalyzer.AdaptiveTintColor;
            GlassSurface.TintOpacity = ColorAnalyzer.AdaptiveTintOpacity;
            ApplyAdaptiveThemeToUI();
        }
        else if (mode == GlassColorMode.AdaptiveTinted)
        {
            GlassSurface.TintColor = ColorAnalyzer.AdaptiveTintColor;
            GlassSurface.TintOpacity = ColorAnalyzer.AdaptiveTintOpacity;
        }
    }

    private void ApplyAdaptiveThemeToUI()
    {
        bool isDark = ColorAnalyzer.GetEffectiveIsDark(_settingsService.Current.GlassColorMode);
        _primaryBrush = new SolidColorBrush(ColorAnalyzer.PrimaryTextColor);
        _secondaryBrush = new SolidColorBrush(ColorAnalyzer.SecondaryTextColor);
        _mutedBrush = new SolidColorBrush(ColorAnalyzer.MutedTextColor);
        _tileBgBrush = new SolidColorBrush(ColorAnalyzer.TileBackgroundColor);
        _tileBorderBrush = new SolidColorBrush(ColorAnalyzer.TileBorderColor);
        _dividerBrush = new SolidColorBrush(ColorAnalyzer.DividerColor);
        _sparkBaseColor = isDark ? Color.FromArgb(44, 255, 255, 255) : Color.FromArgb(48, 15, 23, 42);

        _quickBarBgBrush = isDark
            ? new SolidColorBrush(Color.FromArgb(90, 10, 16, 30))
            : new SolidColorBrush(Color.FromArgb(140, 255, 255, 255));
        _quickBarBorderBrush = isDark
            ? new SolidColorBrush(Color.FromArgb(68, 255, 255, 255))
            : new SolidColorBrush(Color.FromArgb(68, 15, 23, 42));

        QuickBar.Background = _quickBarBgBrush;
        QuickBar.BorderBrush = _quickBarBorderBrush;
        TxtBtnShape.Foreground = _primaryBrush;
        TxtBtnPin.Foreground = _settingsService.Current.EnableEdgeAutoHide
            ? new SolidColorBrush(Color.Parse("#38BDF8"))
            : _secondaryBrush;
        TxtBtnSettings.Foreground = _primaryBrush;

        if (_headerBadge != null) _headerBadge.Foreground = _mutedBrush;
        if (_orbHeroLabel != null) _orbHeroLabel.Foreground = _mutedBrush;
        if (_orbHeroValue != null) _orbHeroValue.Foreground = _primaryBrush;
        if (_orbSubValue != null) _orbSubValue.Foreground = _secondaryBrush;
        if (_orbRing != null) _orbRing.TrackColor = isDark ? Color.FromArgb(48, 255, 255, 255) : Color.FromArgb(42, 15, 23, 42);

        foreach (var item in _items)
        {
            item.ApplyTheme(_primaryBrush, _secondaryBrush, _mutedBrush, _tileBgBrush, _tileBorderBrush, _sparkBaseColor);
        }
    }

    private void OnSnapshotsUpdated(IReadOnlyList<MetricSnapshot> snapshots)
    {
        bool orderChanged = snapshots.Count != _items.Count;
        if (!orderChanged)
        {
            for (int i = 0; i < snapshots.Count; i++)
            {
                if (!string.Equals(_items[i].Id, snapshots[i].Id, StringComparison.OrdinalIgnoreCase))
                {
                    orderChanged = true;
                    break;
                }
            }
        }

        if (orderChanged)
        {
            _items.Clear();
            _itemMap.Clear();
            foreach (var s in snapshots)
            {
                var vm = new MetricDisplayItem { Id = s.Id, Kind = s.Kind };
                vm.ApplyTheme(_primaryBrush, _secondaryBrush, _mutedBrush, _tileBgBrush, _tileBorderBrush, _sparkBaseColor);
                vm.UpdateFromSnapshot(s);
                _items.Add(vm);
                _itemMap[s.Id] = vm;
            }
            RebuildLayout(force: true);
        }
        else
        {
            foreach (var s in snapshots)
            {
                if (_itemMap.TryGetValue(s.Id, out var vm))
                {
                    vm.UpdateFromSnapshot(s);
                }
            }
        }

        UpdateOrbDisplay();
    }

    private void UpdateOrbDisplay()
    {
        if (_settingsService.Current.Shape != WidgetShape.Orb || _orbHeroValue == null || _orbHeroLabel == null || _orbSubValue == null)
        {
            return;
        }
        if (_items.Count == 0)
        {
            _orbHeroLabel.Text = "空";
            _orbHeroValue.Text = "--";
            _orbSubValue.Text = "添加指标";
            return;
        }
        int heroIdx = Math.Abs(_settingsService.Current.OrbHeroIndex) % _items.Count;
        var hero = _items[heroIdx];
        _orbHeroLabel.Text = hero.Label;
        _orbHeroValue.Text = hero.PrimaryValue;
        _orbHeroValue.Foreground = hero.ValueTextBrush;

        if (_items.Count > 1)
        {
            var next = _items[(heroIdx + 1) % _items.Count];
            _orbSubValue.Text = $"{next.Label} {next.PrimaryValue}";
        }
        else
        {
            _orbSubValue.Text = hero.SecondaryValue;
        }

        if (_orbRing != null)
        {
            var ring0 = _items[heroIdx];
            _orbRing.OuterValue = ring0.NormalizedRatio;
            _orbRing.OuterColor = ring0.AccentColor;
            if (_items.Count > 1)
            {
                var ring1 = _items[(heroIdx + 1) % _items.Count];
                _orbRing.InnerValue = ring1.NormalizedRatio;
                _orbRing.InnerColor = ring1.AccentColor;
            }
            else
            {
                _orbRing.InnerValue = 0;
            }
        }
    }

    private void RebuildLayout(bool force)
    {
        var s = _settingsService.Current;
        if (!force
            && _builtShape == s.Shape
            && _builtMetricCount == _items.Count
            && Math.Abs(_builtScale - s.Scale) < 0.005
            && Math.Abs(_builtWidthOff - s.CustomWidthOffset) < 0.5
            && Math.Abs(_builtHeightOff - s.CustomHeightOffset) < 0.5)
        {
            return;
        }

        _builtShape = s.Shape;
        _builtMetricCount = _items.Count;
        _builtScale = s.Scale;
        _builtWidthOff = s.CustomWidthOffset;
        _builtHeightOff = s.CustomHeightOffset;

        double k = s.Scale;
        double rScale = s.CornerRadiusScale;
        int count = Math.Max(1, _items.Count);

        _orbRing = null;
        _orbHeroLabel = null;
        _orbHeroValue = null;
        _orbSubValue = null;
        _headerBadge = null;
        _headerDot = null;

        double w, h, corner;
        Control content;

        switch (s.Shape)
        {
            case WidgetShape.Orb:
                w = h = Math.Round(136.0 * k);
                corner = w * 0.5;
                content = BuildOrbContent(w, k);
                QuickBar.IsVisible = false;
                ResizeGrip.IsVisible = false;
                break;

            case WidgetShape.VerticalDock:
                w = Math.Round(102.0 * k + s.CustomWidthOffset * 0.4);
                h = Math.Round((28.0 + count * 58.0) * k);
                corner = Math.Min(w * 0.48, 26.0 * k * rScale);
                content = BuildVerticalDockContent(k);
                QuickBar.IsVisible = true;
                ResizeGrip.IsVisible = true;
                break;

            case WidgetShape.Compact:
                {
                    int cols = 2;
                    int rows = (int)Math.Ceiling(count / (double)cols);
                    w = Math.Round(228.0 * k + s.CustomWidthOffset * 0.6);
                    h = Math.Round((18.0 + rows * 38.0) * k);
                    corner = Math.Min(h * 0.46, 20.0 * k * rScale);
                    content = BuildCompactContent(k);
                    QuickBar.IsVisible = true;
                    ResizeGrip.IsVisible = true;
                    break;
                }

            case WidgetShape.Dashboard:
                w = Math.Round(346.0 * k + s.CustomWidthOffset);
                h = Math.Round((42.0 + count * 52.0) * k);
                corner = Math.Min(h * 0.35, 26.0 * k * rScale);
                content = BuildDashboardContent(k);
                QuickBar.IsVisible = true;
                ResizeGrip.IsVisible = true;
                break;

            case WidgetShape.Card:
            default:
                {
                    int cols = 2;
                    int rows = (int)Math.Ceiling(count / (double)cols);
                    w = Math.Round(296.0 * k + s.CustomWidthOffset);
                    h = Math.Round((42.0 + rows * 76.0) * k);
                    corner = Math.Min(h * 0.35, 26.0 * k * rScale);
                    content = BuildCardContent(k);
                    QuickBar.IsVisible = true;
                    ResizeGrip.IsVisible = true;
                    break;
                }
        }

        GlassHost.Width = w;
        GlassHost.Height = h;
        GlassSurface.CornerRadius = new CornerRadius(corner);
        MorphContainer.CornerRadius = new CornerRadius(corner);
        MorphContainer.Child = content;
        ApplyAdaptiveThemeToUI();
        UpdateOrbDisplay();
        UpdatePeekIndicatorGeometry(w, h);
    }

    private Control BuildCardContent(double k)
    {
        var root = new StackPanel
        {
            Margin = new Thickness(12 * k, 10 * k, 12 * k, 12 * k),
            Spacing = 8 * k
        };

        // Subtle live status header
        var header = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 * k, Margin = new Thickness(4 * k, 0, 68 * k, 0) };
        _headerDot = new Border
        {
            Width = 6 * k, Height = 6 * k,
            CornerRadius = new CornerRadius(3 * k),
            Background = new SolidColorBrush(Color.Parse("#34D399")),
            VerticalAlignment = VerticalAlignment.Center
        };
        _headerBadge = new TextBlock
        {
            Text = "系统监控",
            FontSize = 11 * k,
            FontWeight = FontWeight.SemiBold,
            Foreground = _mutedBrush,
            VerticalAlignment = VerticalAlignment.Center
        };
        header.Children.Add(_headerDot);
        header.Children.Add(_headerBadge);
        root.Children.Add(header);

        var grid = new UniformGrid { Columns = 2 };
        foreach (var item in _items)
        {
            var tile = new Border
            {
                Margin = new Thickness(3.5 * k),
                Padding = new Thickness(9 * k, 7 * k),
                CornerRadius = new CornerRadius(14 * k),
                BorderThickness = new Thickness(0.8),
                DataContext = item
            };
            tile.Bind(Border.BackgroundProperty, new Binding(nameof(MetricDisplayItem.TileBgBrush)));
            tile.Bind(Border.BorderBrushProperty, new Binding(nameof(MetricDisplayItem.TileBorderBrush)));

            var stack = new StackPanel { Spacing = 1.5 * k };

            // Top row: colored dot + label
            var topRow = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 5 * k };
            var dot = new Border { Width = 6 * k, Height = 6 * k, CornerRadius = new CornerRadius(3 * k), VerticalAlignment = VerticalAlignment.Center };
            dot.Bind(Border.BackgroundProperty, new Binding(nameof(MetricDisplayItem.AccentBrush)));
            var lbl = new TextBlock { FontSize = 10.5 * k, FontWeight = FontWeight.Medium, TextTrimming = TextTrimming.CharacterEllipsis };
            lbl.Bind(TextBlock.TextProperty, new Binding(nameof(MetricDisplayItem.Label)));
            lbl.Bind(TextBlock.ForegroundProperty, new Binding(nameof(MetricDisplayItem.MutedTextBrush)));
            topRow.Children.Add(dot);
            topRow.Children.Add(lbl);
            stack.Children.Add(topRow);

            // Value
            var val = new TextBlock
            {
                FontSize = 15.5 * k,
                FontWeight = FontWeight.Bold,
                FontFeatures = new FontFeatureCollection { FontFeature.Parse("tnum") },
                TextTrimming = TextTrimming.CharacterEllipsis
            };
            val.Bind(TextBlock.TextProperty, new Binding(nameof(MetricDisplayItem.PrimaryValue)));
            val.Bind(TextBlock.ForegroundProperty, new Binding(nameof(MetricDisplayItem.ValueTextBrush)));
            stack.Children.Add(val);

            // Sub text or sparkline
            var bottomGrid = new Grid { Height = 16 * k };
            if (item.ShowSparkline)
            {
                var spark = new MiniSparkline { LineThickness = 1.4 * k, Opacity = 0.92 };
                spark.Bind(MiniSparkline.ValuesProperty, new Binding(nameof(MetricDisplayItem.History)));
                spark.Bind(MiniSparkline.AccentColorProperty, new Binding(nameof(MetricDisplayItem.AccentColor)));
                spark.Bind(MiniSparkline.BaselineColorProperty, new Binding(nameof(MetricDisplayItem.SparklineBaseColor)));
                bottomGrid.Children.Add(spark);
            }
            var sub = new TextBlock
            {
                FontSize = 9.5 * k,
                FontFeatures = new FontFeatureCollection { FontFeature.Parse("tnum") },
                VerticalAlignment = VerticalAlignment.Center,
                TextTrimming = TextTrimming.CharacterEllipsis
            };
            sub.Bind(TextBlock.TextProperty, new Binding(nameof(MetricDisplayItem.SecondaryValue)));
            sub.Bind(TextBlock.ForegroundProperty, new Binding(nameof(MetricDisplayItem.SecondaryTextBrush)));
            bottomGrid.Children.Add(sub);
            stack.Children.Add(bottomGrid);

            tile.Child = stack;
            grid.Children.Add(tile);
        }
        root.Children.Add(grid);
        return root;
    }

    private Control BuildOrbContent(double size, double k)
    {
        var grid = new Grid { Width = size, Height = size };

        _orbRing = new RadialProgressRing
        {
            RingThickness = 5.5 * k,
            Margin = new Thickness(6 * k),
            IsHitTestVisible = false
        };
        grid.Children.Add(_orbRing);

        var stack = new StackPanel
        {
            HorizontalAlignment = HorizontalAlignment.Center,
            VerticalAlignment = VerticalAlignment.Center,
            Spacing = 1 * k
        };
        _orbHeroLabel = new TextBlock
        {
            FontSize = 10.5 * k,
            FontWeight = FontWeight.SemiBold,
            HorizontalAlignment = HorizontalAlignment.Center,
            Foreground = _mutedBrush
        };
        _orbHeroValue = new TextBlock
        {
            FontSize = 23 * k,
            FontWeight = FontWeight.Bold,
            FontFeatures = new FontFeatureCollection { FontFeature.Parse("tnum") },
            HorizontalAlignment = HorizontalAlignment.Center,
            Foreground = _primaryBrush
        };
        _orbSubValue = new TextBlock
        {
            FontSize = 9.5 * k,
            FontFeatures = new FontFeatureCollection { FontFeature.Parse("tnum") },
            HorizontalAlignment = HorizontalAlignment.Center,
            Foreground = _secondaryBrush,
            MaxWidth = size * 0.64,
            TextTrimming = TextTrimming.CharacterEllipsis
        };
        stack.Children.Add(_orbHeroLabel);
        stack.Children.Add(_orbHeroValue);
        stack.Children.Add(_orbSubValue);
        grid.Children.Add(stack);

        ToolTip.SetTip(grid, "单击切换中心指标 · 拖动体验果冻物理 · 右键打开菜单");
        return grid;
    }

    private Control BuildVerticalDockContent(double k)
    {
        var stack = new StackPanel
        {
            Margin = new Thickness(10 * k, 18 * k, 10 * k, 12 * k),
            Spacing = 7 * k
        };
        foreach (var item in _items)
        {
            var row = new StackPanel { Spacing = 2 * k, DataContext = item };
            var head = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 4 * k };
            var dot = new Border { Width = 5.5 * k, Height = 5.5 * k, CornerRadius = new CornerRadius(3 * k), VerticalAlignment = VerticalAlignment.Center };
            dot.Bind(Border.BackgroundProperty, new Binding(nameof(MetricDisplayItem.AccentBrush)));
            var lbl = new TextBlock { FontSize = 10 * k, FontWeight = FontWeight.Medium, TextTrimming = TextTrimming.CharacterEllipsis };
            lbl.Bind(TextBlock.TextProperty, new Binding(nameof(MetricDisplayItem.Label)));
            lbl.Bind(TextBlock.ForegroundProperty, new Binding(nameof(MetricDisplayItem.MutedTextBrush)));
            head.Children.Add(dot);
            head.Children.Add(lbl);
            row.Children.Add(head);

            var val = new TextBlock
            {
                FontSize = 13.5 * k,
                FontWeight = FontWeight.Bold,
                FontFeatures = new FontFeatureCollection { FontFeature.Parse("tnum") },
                TextTrimming = TextTrimming.CharacterEllipsis
            };
            val.Bind(TextBlock.TextProperty, new Binding(nameof(MetricDisplayItem.PrimaryValue)));
            val.Bind(TextBlock.ForegroundProperty, new Binding(nameof(MetricDisplayItem.ValueTextBrush)));
            row.Children.Add(val);

            var bar = new ProgressBar
            {
                Minimum = 0, Maximum = 1, Height = 3.2 * k, CornerRadius = new CornerRadius(2 * k),
                Background = _tileBgBrush
            };
            bar.Bind(RangeBase.ValueProperty, new Binding(nameof(MetricDisplayItem.NormalizedRatio)));
            bar.Bind(RangeBase.ForegroundProperty, new Binding(nameof(MetricDisplayItem.AccentBrush)));
            row.Children.Add(bar);

            stack.Children.Add(row);
        }
        return stack;
    }

    private Control BuildCompactContent(double k)
    {
        var grid = new UniformGrid
        {
            Columns = 2,
            Margin = new Thickness(9 * k, 10 * k, 9 * k, 8 * k)
        };
        foreach (var item in _items)
        {
            var pill = new StackPanel
            {
                Orientation = Orientation.Horizontal,
                Spacing = 5 * k,
                Margin = new Thickness(4 * k, 3 * k),
                VerticalAlignment = VerticalAlignment.Center,
                DataContext = item
            };
            var dot = new Border { Width = 6 * k, Height = 6 * k, CornerRadius = new CornerRadius(3 * k), VerticalAlignment = VerticalAlignment.Center };
            dot.Bind(Border.BackgroundProperty, new Binding(nameof(MetricDisplayItem.AccentBrush)));
            var lbl = new TextBlock { FontSize = 10 * k, FontWeight = FontWeight.Medium, VerticalAlignment = VerticalAlignment.Center, MaxWidth = 42 * k, TextTrimming = TextTrimming.CharacterEllipsis };
            lbl.Bind(TextBlock.TextProperty, new Binding(nameof(MetricDisplayItem.Label)));
            lbl.Bind(TextBlock.ForegroundProperty, new Binding(nameof(MetricDisplayItem.MutedTextBrush)));
            var val = new TextBlock
            {
                FontSize = 12 * k,
                FontWeight = FontWeight.Bold,
                FontFeatures = new FontFeatureCollection { FontFeature.Parse("tnum") },
                VerticalAlignment = VerticalAlignment.Center,
                TextTrimming = TextTrimming.CharacterEllipsis
            };
            val.Bind(TextBlock.TextProperty, new Binding(nameof(MetricDisplayItem.PrimaryValue)));
            val.Bind(TextBlock.ForegroundProperty, new Binding(nameof(MetricDisplayItem.ValueTextBrush)));

            pill.Children.Add(dot);
            pill.Children.Add(lbl);
            pill.Children.Add(val);
            grid.Children.Add(pill);
        }
        return grid;
    }

    private Control BuildDashboardContent(double k)
    {
        var root = new StackPanel
        {
            Margin = new Thickness(14 * k, 10 * k, 14 * k, 12 * k),
            Spacing = 6 * k
        };
        var header = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 * k, Margin = new Thickness(0, 0, 72 * k, 2 * k) };
        _headerDot = new Border { Width = 7 * k, Height = 7 * k, CornerRadius = new CornerRadius(3.5 * k), Background = new SolidColorBrush(Color.Parse("#38BDF8")), VerticalAlignment = VerticalAlignment.Center };
        _headerBadge = new TextBlock
        {
            Text = string.IsNullOrWhiteSpace(_monitorService.GpuDisplayName) ? "实时波形监控" : _monitorService.GpuDisplayName,
            FontSize = 11 * k,
            FontWeight = FontWeight.SemiBold,
            Foreground = _mutedBrush,
            TextTrimming = TextTrimming.CharacterEllipsis,
            VerticalAlignment = VerticalAlignment.Center
        };
        header.Children.Add(_headerDot);
        header.Children.Add(_headerBadge);
        root.Children.Add(header);

        foreach (var item in _items)
        {
            var rowBorder = new Border
            {
                Padding = new Thickness(10 * k, 6 * k),
                CornerRadius = new CornerRadius(12 * k),
                BorderThickness = new Thickness(0.8),
                DataContext = item
            };
            rowBorder.Bind(Border.BackgroundProperty, new Binding(nameof(MetricDisplayItem.TileBgBrush)));
            rowBorder.Bind(Border.BorderBrushProperty, new Binding(nameof(MetricDisplayItem.TileBorderBrush)));

            var g = new Grid
            {
                ColumnDefinitions = new ColumnDefinitions($"{72 * k},*,{86 * k}")
            };

            var left = new StackPanel { VerticalAlignment = VerticalAlignment.Center, Spacing = 1 * k };
            var lHead = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 5 * k };
            var dot = new Border { Width = 6 * k, Height = 6 * k, CornerRadius = new CornerRadius(3 * k), VerticalAlignment = VerticalAlignment.Center };
            dot.Bind(Border.BackgroundProperty, new Binding(nameof(MetricDisplayItem.AccentBrush)));
            var lbl = new TextBlock { FontSize = 11 * k, FontWeight = FontWeight.SemiBold, TextTrimming = TextTrimming.CharacterEllipsis };
            lbl.Bind(TextBlock.TextProperty, new Binding(nameof(MetricDisplayItem.Label)));
            lbl.Bind(TextBlock.ForegroundProperty, new Binding(nameof(MetricDisplayItem.PrimaryTextBrush)));
            lHead.Children.Add(dot);
            lHead.Children.Add(lbl);
            left.Children.Add(lHead);
            var sub = new TextBlock { FontSize = 9.2 * k, TextTrimming = TextTrimming.CharacterEllipsis };
            sub.Bind(TextBlock.TextProperty, new Binding(nameof(MetricDisplayItem.SecondaryValue)));
            sub.Bind(TextBlock.ForegroundProperty, new Binding(nameof(MetricDisplayItem.MutedTextBrush)));
            left.Children.Add(sub);
            Grid.SetColumn(left, 0);
            g.Children.Add(left);

            var spark = new MiniSparkline { Height = 26 * k, Margin = new Thickness(8 * k, 0), LineThickness = 1.6 * k, VerticalAlignment = VerticalAlignment.Center };
            spark.Bind(MiniSparkline.ValuesProperty, new Binding(nameof(MetricDisplayItem.History)));
            spark.Bind(MiniSparkline.AccentColorProperty, new Binding(nameof(MetricDisplayItem.AccentColor)));
            spark.Bind(MiniSparkline.BaselineColorProperty, new Binding(nameof(MetricDisplayItem.SparklineBaseColor)));
            Grid.SetColumn(spark, 1);
            g.Children.Add(spark);

            var val = new TextBlock
            {
                FontSize = 14.5 * k,
                FontWeight = FontWeight.Bold,
                FontFeatures = new FontFeatureCollection { FontFeature.Parse("tnum") },
                HorizontalAlignment = HorizontalAlignment.Right,
                VerticalAlignment = VerticalAlignment.Center,
                TextTrimming = TextTrimming.CharacterEllipsis
            };
            val.Bind(TextBlock.TextProperty, new Binding(nameof(MetricDisplayItem.PrimaryValue)));
            val.Bind(TextBlock.ForegroundProperty, new Binding(nameof(MetricDisplayItem.ValueTextBrush)));
            Grid.SetColumn(val, 2);
            g.Children.Add(val);

            rowBorder.Child = g;
            root.Children.Add(rowBorder);
        }
        return root;
    }

    private void UpdatePeekIndicatorGeometry(double w, double h)
    {
        var edge = _edgeController.DockedEdge;
        bool show = _edgeController.HideProgress > 0.35 && edge != DockEdge.None;
        PeekIndicator.IsVisible = show;
        if (!show) return;

        switch (edge)
        {
            case DockEdge.Left:
                PeekIndicator.Width = 4;
                PeekIndicator.Height = Math.Min(48, h * 0.4);
                PeekIndicator.HorizontalAlignment = HorizontalAlignment.Right;
                PeekIndicator.VerticalAlignment = VerticalAlignment.Center;
                PeekIndicator.Margin = new Thickness(0, 0, 3, 0);
                break;
            case DockEdge.Right:
                PeekIndicator.Width = 4;
                PeekIndicator.Height = Math.Min(48, h * 0.4);
                PeekIndicator.HorizontalAlignment = HorizontalAlignment.Left;
                PeekIndicator.VerticalAlignment = VerticalAlignment.Center;
                PeekIndicator.Margin = new Thickness(3, 0, 0, 0);
                break;
            case DockEdge.Top:
                PeekIndicator.Width = Math.Min(48, w * 0.4);
                PeekIndicator.Height = 4;
                PeekIndicator.HorizontalAlignment = HorizontalAlignment.Center;
                PeekIndicator.VerticalAlignment = VerticalAlignment.Bottom;
                PeekIndicator.Margin = new Thickness(0, 0, 0, 3);
                break;
            case DockEdge.Bottom:
                PeekIndicator.Width = Math.Min(48, w * 0.4);
                PeekIndicator.Height = 4;
                PeekIndicator.HorizontalAlignment = HorizontalAlignment.Center;
                PeekIndicator.VerticalAlignment = VerticalAlignment.Top;
                PeekIndicator.Margin = new Thickness(0, 3, 0, 0);
                break;
        }
    }

    private void OnGlassPointerEntered(object? sender, PointerEventArgs e)
    {
        _isHovered = true;
        _dragPhysics.SetHovered(true);
        GlassSurface.FeedPointer(e.GetPosition(GlassSurface), true, _isDragging);
        if (_settingsService.Current.Shape != WidgetShape.Orb)
        {
            QuickBar.Opacity = 1.0;
            ResizeGrip.Opacity = 0.85;
        }
    }

    private void OnGlassPointerExited(object? sender, PointerEventArgs e)
    {
        _isHovered = false;
        if (!_isDragging)
        {
            _dragPhysics.SetHovered(false);
            GlassSurface.FeedPointer(e.GetPosition(GlassSurface), false, false);
        }
        QuickBar.Opacity = 0.0;
        ResizeGrip.Opacity = 0.0;
    }

    private void OnGlassPointerMoved(object? sender, PointerEventArgs e)
    {
        GlassSurface.FeedPointer(e.GetPosition(GlassSurface), _isHovered, _isDragging);
    }

    private void OnGlassPointerPressed(object? sender, PointerPressedEventArgs e)
    {
        var props = e.GetCurrentPoint(GlassHost).Properties;
        if (!props.IsLeftButtonPressed || _isResizing) return;

        // Do not start window drag when clicking buttons inside QuickBar
        if (e.Source is Control src && IsDescendantOf(src, QuickBar)) return;

        var pos = e.GetPosition(GlassSurface);
        GlassSurface.TriggerRipple(pos);
        GlassSurface.FeedPointer(pos, true, true);

        if (Win32Native.TryGetCursorPos(out int cx, out int cy))
        {
            _dragStartCursorX = _lastCursorX = cx;
            _dragStartCursorY = _lastCursorY = cy;
        }
        else
        {
            var sp = this.PointToScreen(e.GetPosition(this));
            _dragStartCursorX = _lastCursorX = sp.X;
            _dragStartCursorY = _lastCursorY = sp.Y;
        }

        _dragStartWinPos = Position;
        _lastDragSampleSec = LiquidGlassClock.ElapsedSeconds;
        _dragVelX = _dragVelY = 0;
        _isDragging = true;
        _dragMoved = false;
        _edgeController.ForceReveal();
        _dragPhysics.BeginDrag();
        e.Pointer.Capture(GlassHost);
        e.Handled = true;
    }

    private void OnGlassPointerReleased(object? sender, PointerReleasedEventArgs e)
    {
        if (!_isDragging) return;
        _isDragging = false;
        e.Pointer.Capture(null);
        GlassSurface.FeedPointer(e.GetPosition(GlassSurface), _isHovered, false);

        // Single click on Orb cycles the centered hero metric!
        if (!_dragMoved && _settingsService.Current.Shape == WidgetShape.Orb && _items.Count > 1)
        {
            _dragPhysics.EndDrag(0, 0);
            _dragPhysics.TriggerMorphPulse();
            _settingsService.Mutate(s => s.OrbHeroIndex = (s.OrbHeroIndex + 1) % _items.Count);
            UpdateOrbDisplay();
            return;
        }

        _dragPhysics.EndDrag(_dragVelX, _dragVelY);
        HandlePostDragSnap();
    }

    private void OnGlassWheelChanged(object? sender, PointerWheelEventArgs e)
    {
        if (!e.KeyModifiers.HasFlag(KeyModifiers.Control)) return;
        double delta = e.Delta.Y > 0 ? 0.05 : -0.05;
        _settingsService.Mutate(s => s.Scale = Math.Clamp(Math.Round(s.Scale + delta, 2), 0.7, 1.8));
        _dragPhysics.TriggerMorphPulse();
        e.Handled = true;
    }

    private void OnResizeGripPressed(object? sender, PointerPressedEventArgs e)
    {
        if (!e.GetCurrentPoint(ResizeGrip).Properties.IsLeftButtonPressed) return;
        _isResizing = true;
        _resizeStartScale = _settingsService.Current.Scale;
        if (Win32Native.TryGetCursorPos(out int cx, out int cy))
        {
            _resizeStartCursorX = cx;
            _resizeStartCursorY = cy;
        }
        e.Pointer.Capture(ResizeGrip);
        e.Handled = true;
    }

    private void OnResizeGripMoved(object? sender, PointerEventArgs e)
    {
        if (!_isResizing) return;
        if (!Win32Native.TryGetCursorPos(out int cx, out int cy)) return;
        double dx = (cx - _resizeStartCursorX) + (cy - _resizeStartCursorY);
        double newScale = Math.Clamp(_resizeStartScale + dx / 260.0, 0.7, 1.8);
        _settingsService.Current.Scale = Math.Round(newScale, 2);
        RebuildLayout(force: false);
    }

    private void OnResizeGripReleased(object? sender, PointerReleasedEventArgs e)
    {
        if (!_isResizing) return;
        _isResizing = false;
        e.Pointer.Capture(null);
        _settingsService.SaveDebounced();
        e.Handled = true;
    }

    private void HandlePostDragSnap()
    {
        var visRect = GetVisibleGlassScreenRect();
        var workArea = GetCurrentWorkArea(visRect);
        var s = _settingsService.Current;

        if (s.EnableEdgeAutoHide)
        {
            var edge = EdgeAutoHideController.DetectSnapEdge(visRect, workArea, s.SnapDistance);
            _edgeController.SetDockedEdge(edge, startVisible: true);
            if (edge != DockEdge.None)
            {
                _anchorVisiblePos = new PixelPoint((int)Math.Round(visRect.X), (int)Math.Round(visRect.Y));
                var snappedWin = EdgeAutoHideController.ComputeTargetWindowOrigin(
                    workArea, new Size(GlassHost.Width, GlassHost.Height), PhysicsMargin,
                    RenderScaling, edge, 0.0, s.PeekWidth * RenderScaling, _anchorVisiblePos);
                Position = snappedWin;
                _anchorVisiblePos = GetVisibleGlassTopLeftPx();
                _dragPhysics.TriggerSnapBounce(edge);
            }
            s.DockedEdge = edge;
        }
        else
        {
            _edgeController.SetDockedEdge(DockEdge.None, true);
            s.DockedEdge = DockEdge.None;
        }

        s.WindowX = Position.X;
        s.WindowY = Position.Y;
        _settingsService.SaveDebounced();
    }

    private void OnFastTick(double now, double dt)
    {
        double clampedDt = Math.Clamp(now - _lastPhysicsFrameSec, 0.001, 0.05);
        _lastPhysicsFrameSec = now;

        // Smooth frame-rate cursor drag tracking
        if (_isDragging && Win32Native.TryGetCursorPos(out int cx, out int cy))
        {
            int dxTotal = cx - _dragStartCursorX;
            int dyTotal = cy - _dragStartCursorY;
            if (!_dragMoved && (Math.Abs(dxTotal) > 3 || Math.Abs(dyTotal) > 3))
            {
                _dragMoved = true;
            }
            double velDt = Math.Max(0.008, now - _lastDragSampleSec);
            double instVx = (cx - _lastCursorX) / velDt;
            double instVy = (cy - _lastCursorY) / velDt;
            _dragVelX = _dragVelX * 0.65 + instVx * 0.35;
            _dragVelY = _dragVelY * 0.65 + instVy * 0.35;
            _lastCursorX = cx;
            _lastCursorY = cy;
            _lastDragSampleSec = now;

            Position = new PixelPoint(_dragStartWinPos.X + dxTotal, _dragStartWinPos.Y + dyTotal);
            _anchorVisiblePos = GetVisibleGlassTopLeftPx();
            _dragPhysics.UpdateDragVelocity(_dragVelX, _dragVelY, velDt);
        }

        // Step jelly spring physics
        if (_dragPhysics.Step(clampedDt) || _isDragging)
        {
            _dragPhysics.ApplyTo(GlassHost);
            GlassSurface.ExtraRefractionStrength = _dragPhysics.DynamicRefractionBoost;
        }
        else if (GlassSurface.ExtraRefractionStrength > 0.05)
        {
            GlassSurface.ExtraRefractionStrength = 0.0;
        }

        // Edge auto-hide polling & spring slide
        if (now - _lastAutoHideCheckSec >= 0.03)
        {
            double checkDtMs = (now - _lastAutoHideCheckSec) * 1000.0;
            _lastAutoHideCheckSec = now;

            var s = _settingsService.Current;
            if (s.EnableEdgeAutoHide && _edgeController.DockedEdge != DockEdge.None && !_isDragging && !_isResizing)
            {
                bool cursorInZone = false;
                if (Win32Native.TryGetCursorPos(out int px, out int py))
                {
                    var visRect = GetVisibleGlassScreenRect();
                    var workArea = GetCurrentWorkArea(visRect);
                    cursorInZone = EdgeAutoHideController.IsCursorInWakeZone(
                        new PixelPoint(px, py), workArea, visRect,
                        _edgeController.DockedEdge, _edgeController.IsHidden, 14.0);
                }
                _edgeController.UpdateAutoHideState(
                    s.EnableEdgeAutoHide, _isDragging, _isMenuOpen || IsSettingsWindowOpen,
                    cursorInZone, checkDtMs, s.AutoHideDelayMs);
            }
        }

        if (_edgeController.DockedEdge != DockEdge.None && !_isDragging && !_isResizing)
        {
            if (_edgeController.Step(clampedDt))
            {
                var workArea = GetCurrentWorkArea(GetVisibleGlassScreenRect());
                var targetOrigin = EdgeAutoHideController.ComputeTargetWindowOrigin(
                    workArea, new Size(GlassHost.Width, GlassHost.Height), PhysicsMargin,
                    RenderScaling, _edgeController.DockedEdge, _edgeController.HideProgress,
                    _settingsService.Current.PeekWidth * RenderScaling, _anchorVisiblePos);
                if (Position != targetOrigin)
                {
                    Position = targetOrigin;
                }
                UpdatePeekIndicatorGeometry(GlassHost.Width, GlassHost.Height);
            }
        }
    }

    private PixelPoint GetVisibleGlassTopLeftPx()
    {
        double m = PhysicsMargin * RenderScaling;
        return new PixelPoint((int)Math.Round(Position.X + m), (int)Math.Round(Position.Y + m));
    }

    private Rect GetVisibleGlassScreenRect()
    {
        double s = Math.Max(0.5, RenderScaling);
        double m = PhysicsMargin * s;
        double gw = Math.Max(40, GlassHost.Width * s);
        double gh = Math.Max(40, GlassHost.Height * s);
        return new Rect(Position.X + m, Position.Y + m, gw, gh);
    }

    private Rect GetCurrentWorkArea(Rect referenceRect)
    {
        int cx = (int)Math.Round(referenceRect.Center.X);
        int cy = (int)Math.Round(referenceRect.Center.Y);
        if (Win32Native.TryGetWorkAreaForPoint(cx, cy, out var r))
        {
            return new Rect(r.Left, r.Top, r.Right - r.Left, r.Bottom - r.Top);
        }
        var screen = Screens.ScreenFromPoint(new PixelPoint(cx, cy)) ?? Screens.Primary;
        if (screen != null)
        {
            var wa = screen.WorkingArea;
            return new Rect(wa.X, wa.Y, wa.Width, wa.Height);
        }
        return new Rect(0, 0, 1920, 1040);
    }

    private void RestoreWindowPosition()
    {
        var s = _settingsService.Current;
        if (s.WindowX.HasValue && s.WindowY.HasValue)
        {
            var saved = new PixelPoint((int)Math.Round(s.WindowX.Value), (int)Math.Round(s.WindowY.Value));
            // Verify saved position intersects a live screen
            bool visible = Screens.All.Any(sc =>
            {
                var b = sc.WorkingArea;
                return saved.X + 80 > b.X && saved.X < b.Right - 40 && saved.Y + 80 > b.Y && saved.Y < b.Bottom - 40;
            });
            if (visible)
            {
                Position = saved;
                _anchorVisiblePos = GetVisibleGlassTopLeftPx();
                return;
            }
        }
        ResetToDefaultPosition();
    }

    public void ResetToDefaultPosition()
    {
        var screen = Screens.Primary;
        double scale = Math.Max(0.5, RenderScaling);
        double marginPx = PhysicsMargin * scale;
        double glassW = Math.Max(120, GlassHost.Width * scale);
        if (screen != null)
        {
            var wa = screen.WorkingArea;
            int x = (int)Math.Round(wa.Right - glassW - 28 * scale - marginPx);
            int y = (int)Math.Round(wa.Y + wa.Height * 0.22 - marginPx);
            Position = new PixelPoint(x, y);
        }
        else
        {
            Position = new PixelPoint(1400, 180);
        }
        _edgeController.SetDockedEdge(DockEdge.None, true);
        _anchorVisiblePos = GetVisibleGlassTopLeftPx();
        _settingsService.Mutate(s =>
        {
            s.WindowX = Position.X;
            s.WindowY = Position.Y;
            s.DockedEdge = DockEdge.None;
        });
    }

    private static bool IsDescendantOf(Visual node, Visual ancestor)
    {
        Visual? cur = node;
        while (cur != null)
        {
            if (ReferenceEquals(cur, ancestor)) return true;
            cur = cur.GetVisualParent() as Visual;
        }
        return false;
    }

    private void UpdateMenuChecks()
    {
        var s = _settingsService.Current;
        MenuAutoHide.IsChecked = s.EnableEdgeAutoHide;
        MenuTopmost.IsChecked = s.Topmost;
        MenuClickThrough.IsChecked = s.ClickThrough;

        MenuShapeCard.Header = (s.Shape == WidgetShape.Card ? "✓ " : "    ") + "灵动卡片 (Card)";
        MenuShapeOrb.Header = (s.Shape == WidgetShape.Orb ? "✓ " : "    ") + "悬浮水滴球 (Orb)";
        MenuShapeVertical.Header = (s.Shape == WidgetShape.VerticalDock ? "✓ " : "    ") + "侧边胶囊 (Vertical)";
        MenuShapeCompact.Header = (s.Shape == WidgetShape.Compact ? "✓ " : "    ") + "精致迷你块 (Compact)";
        MenuShapeDashboard.Header = (s.Shape == WidgetShape.Dashboard ? "✓ " : "    ") + "波形监控板 (Dashboard)";

        MenuColorTinted.Header = (s.GlassColorMode == GlassColorMode.AdaptiveTinted ? "✓ " : "    ") + "色彩融合自适应";
        MenuColorAdaptive.Header = (s.GlassColorMode == GlassColorMode.Adaptive ? "✓ " : "    ") + "纯净自适应";
        MenuColorDark.Header = (s.GlassColorMode == GlassColorMode.ForceDark ? "✓ " : "    ") + "深色液态玻璃";
        MenuColorLight.Header = (s.GlassColorMode == GlassColorMode.ForceLight ? "✓ " : "    ") + "浅色液态玻璃";
    }

    public void SetShape(WidgetShape shape)
    {
        _settingsService.Mutate(s => s.Shape = shape, true);
    }

    private void OnCycleShapeClick(object? sender, RoutedEventArgs e)
    {
        var shapes = Enum.GetValues<WidgetShape>();
        int idx = Array.IndexOf(shapes, _settingsService.Current.Shape);
        SetShape(shapes[(idx + 1) % shapes.Length]);
    }

    private void OnQuickAutoHideClick(object? sender, RoutedEventArgs e)
    {
        _settingsService.Mutate(s => s.EnableEdgeAutoHide = !s.EnableEdgeAutoHide, true);
    }

    private void OnSelectShapeCard(object? sender, RoutedEventArgs e) => SetShape(WidgetShape.Card);
    private void OnSelectShapeOrb(object? sender, RoutedEventArgs e) => SetShape(WidgetShape.Orb);
    private void OnSelectShapeVertical(object? sender, RoutedEventArgs e) => SetShape(WidgetShape.VerticalDock);
    private void OnSelectShapeCompact(object? sender, RoutedEventArgs e) => SetShape(WidgetShape.Compact);
    private void OnSelectShapeDashboard(object? sender, RoutedEventArgs e) => SetShape(WidgetShape.Dashboard);

    private void OnSelectColorTinted(object? sender, RoutedEventArgs e) => _settingsService.Mutate(s => s.GlassColorMode = GlassColorMode.AdaptiveTinted, true);
    private void OnSelectColorAdaptive(object? sender, RoutedEventArgs e) => _settingsService.Mutate(s => s.GlassColorMode = GlassColorMode.Adaptive, true);
    private void OnSelectColorDark(object? sender, RoutedEventArgs e) => _settingsService.Mutate(s => s.GlassColorMode = GlassColorMode.ForceDark, true);
    private void OnSelectColorLight(object? sender, RoutedEventArgs e) => _settingsService.Mutate(s => s.GlassColorMode = GlassColorMode.ForceLight, true);

    private void OnToggleAutoHide(object? sender, RoutedEventArgs e) => _settingsService.Mutate(s => s.EnableEdgeAutoHide = !s.EnableEdgeAutoHide, true);
    private void OnToggleTopmost(object? sender, RoutedEventArgs e) => _settingsService.Mutate(s => s.Topmost = !s.Topmost, true);
    private void OnToggleClickThrough(object? sender, RoutedEventArgs e) => _settingsService.Mutate(s => s.ClickThrough = !s.ClickThrough, true);

    private void OnOpenSettings(object? sender, RoutedEventArgs e) => _openSettingsAction();
    private void OnResetPosition(object? sender, RoutedEventArgs e) => ResetToDefaultPosition();
    private void OnExitApp(object? sender, RoutedEventArgs e) => _exitAction();
}
