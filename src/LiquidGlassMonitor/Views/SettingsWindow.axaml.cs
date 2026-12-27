using System;
using System.Collections.Generic;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Interactivity;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Threading;
using LiquidGlassMonitor.Engine;
using LiquidGlassMonitor.Models;
using LiquidGlassMonitor.Services;

namespace LiquidGlassMonitor.Views;

public partial class SettingsWindow : Window
{
    private static readonly string[] PresetColors =
    {
        "#38BDF8", "#A78BFA", "#34D399", "#60A5FA",
        "#C084FC", "#FB923C", "#FBBF24", "#F472B6",
        "#2DD4BF", "#4ADE80", "#FB7185", "#E2E8F0"
    };

    private readonly SettingsService _settingsService;
    private readonly AdaptiveColorAnalyzer _colorAnalyzer;
    private readonly Action _resetPositionAction;
    private readonly DispatcherTimer _diagTimer;
    private bool _loading;

    public SettingsWindow(
        SettingsService settingsService,
        AdaptiveColorAnalyzer colorAnalyzer,
        Action resetPositionAction)
    {
        InitializeComponent();
        _settingsService = settingsService;
        _colorAnalyzer = colorAnalyzer;
        _resetPositionAction = resetPositionAction;

        LoadControlsFromSettings();
        RebuildMetricsList();

        _diagTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(400) };
        _diagTimer.Tick += (_, _) => UpdateDiagnostics();
        _diagTimer.Start();

        Closed += (_, _) => _diagTimer.Stop();
    }

    private void LoadControlsFromSettings()
    {
        _loading = true;
        try
        {
            var s = _settingsService.Current;
            UpdateShapeButtons(s.Shape);

            SldScale.Value = s.Scale;
            TxtScaleVal.Text = $"{s.Scale:0.00}x";
            SldRadiusScale.Value = s.CornerRadiusScale;
            TxtRadiusVal.Text = $"{s.CornerRadiusScale:0.00}x";

            TglAutoHide.IsChecked = s.EnableEdgeAutoHide;
            TglTopmost.IsChecked = s.Topmost;
            TglClickThrough.IsChecked = s.ClickThrough;
            TglAutoStart.IsChecked = Win32Native.GetAutoStartEnabled() || s.AutoStart;

            SldSnapDist.Value = s.SnapDistance;
            TxtSnapVal.Text = $"{s.SnapDistance} px";
            SldHideDelay.Value = s.AutoHideDelayMs;
            TxtHideDelayVal.Text = $"{s.AutoHideDelayMs} ms";
            SldPeekWidth.Value = s.PeekWidth;
            TxtPeekVal.Text = $"{s.PeekWidth} px";

            CmbColorMode.SelectedIndex = s.GlassColorMode switch
            {
                GlassColorMode.AdaptiveTinted => 0,
                GlassColorMode.Adaptive => 1,
                GlassColorMode.ForceDark => 2,
                GlassColorMode.ForceLight => 3,
                _ => 0
            };

            SldTransparency.Value = s.GlassTransparency;
            TxtTransparencyVal.Text = $"{s.GlassTransparency:0.00}";
            SldRefraction.Value = s.RefractionStrength;
            TxtRefractionVal.Text = $"{s.RefractionStrength:0}";
            SldEdgeSens.Value = s.EdgeRefractionSensitivity;
            TxtEdgeSensVal.Text = $"{s.EdgeRefractionSensitivity:0.00}";
            SldSideBoost.Value = s.SideRefractionBoost;
            TxtSideBoostVal.Text = $"{s.SideRefractionBoost:0.00}";
            SldPhysics.Value = s.DragPhysicsIntensity;
            TxtPhysicsVal.Text = $"{s.DragPhysicsIntensity:0.00}";

            CmbTargetFps.SelectedIndex = s.TargetFps <= 35 ? 0 : s.TargetFps >= 90 ? 2 : 1;
            CmbCaptureFps.SelectedIndex = s.CaptureFps <= 40 ? 0 : 1;
            TglDxgi.IsChecked = s.EnableDxgiCapture;
            UpdateDiagnostics();
        }
        finally
        {
            _loading = false;
        }
    }

    private void UpdateShapeButtons(WidgetShape selected)
    {
        BtnShapeCard.Classes.Set("selected", selected == WidgetShape.Card);
        BtnShapeOrb.Classes.Set("selected", selected == WidgetShape.Orb);
        BtnShapeVertical.Classes.Set("selected", selected == WidgetShape.VerticalDock);
        BtnShapeCompact.Classes.Set("selected", selected == WidgetShape.Compact);
        BtnShapeDashboard.Classes.Set("selected", selected == WidgetShape.Dashboard);
    }

    private void RebuildMetricsList()
    {
        MetricsListPanel.Children.Clear();
        var list = _settingsService.Current.Metrics;
        for (int i = 0; i < list.Count; i++)
        {
            int idx = i;
            var item = list[i];

            var rowBorder = new Border
            {
                Background = new SolidColorBrush(Color.Parse("#0F172A")),
                BorderBrush = new SolidColorBrush(Color.Parse("#293548")),
                BorderThickness = new Thickness(1),
                CornerRadius = new CornerRadius(9),
                Padding = new Thickness(10, 7)
            };

            var grid = new Grid
            {
                ColumnDefinitions = new ColumnDefinitions("Auto,120,Auto,Auto,*,Auto")
            };

            var toggle = new ToggleSwitch
            {
                IsChecked = item.IsEnabled,
                OnContent = string.Empty,
                OffContent = string.Empty,
                MinWidth = 42,
                VerticalAlignment = VerticalAlignment.Center
            };
            toggle.IsCheckedChanged += (_, _) =>
            {
                if (_loading) return;
                _settingsService.Mutate(s =>
                {
                    if (idx < s.Metrics.Count) s.Metrics[idx].IsEnabled = toggle.IsChecked == true;
                });
            };
            Grid.SetColumn(toggle, 0);
            grid.Children.Add(toggle);

            var txtLabel = new TextBox
            {
                Text = item.Label,
                FontSize = 12,
                Margin = new Thickness(6, 0, 8, 0),
                VerticalAlignment = VerticalAlignment.Center
            };
            txtLabel.TextChanged += (_, _) =>
            {
                if (_loading) return;
                _settingsService.Mutate(s =>
                {
                    if (idx < s.Metrics.Count) s.Metrics[idx].Label = txtLabel.Text ?? string.Empty;
                });
            };
            Grid.SetColumn(txtLabel, 1);
            grid.Children.Add(txtLabel);

            // Color swatch cycler
            var swatchBtn = new Button
            {
                Width = 24, Height = 24, Padding = new Thickness(0),
                CornerRadius = new CornerRadius(12),
                Background = new SolidColorBrush(ParseHex(item.AccentHex)),
                BorderBrush = new SolidColorBrush(Color.FromArgb(140, 255, 255, 255)),
                BorderThickness = new Thickness(1.2),
                Margin = new Thickness(0, 0, 8, 0),
                Cursor = new Avalonia.Input.Cursor(Avalonia.Input.StandardCursorType.Hand),
                VerticalAlignment = VerticalAlignment.Center
            };
            ToolTip.SetTip(swatchBtn, $"点击切换颜色 ({item.AccentHex})");
            swatchBtn.Click += (_, _) =>
            {
                int cur = Array.FindIndex(PresetColors, c => string.Equals(c, item.AccentHex, StringComparison.OrdinalIgnoreCase));
                string nextHex = PresetColors[(cur + 1) % PresetColors.Length];
                item.AccentHex = nextHex;
                swatchBtn.Background = new SolidColorBrush(ParseHex(nextHex));
                ToolTip.SetTip(swatchBtn, $"点击切换颜色 ({nextHex})");
                _settingsService.Mutate(s =>
                {
                    if (idx < s.Metrics.Count) s.Metrics[idx].AccentHex = nextHex;
                });
            };
            Grid.SetColumn(swatchBtn, 2);
            grid.Children.Add(swatchBtn);

            var chkSpark = new CheckBox
            {
                Content = "曲线",
                FontSize = 11.5,
                IsChecked = item.ShowSparkline,
                Margin = new Thickness(0, 0, 8, 0),
                VerticalAlignment = VerticalAlignment.Center
            };
            chkSpark.IsCheckedChanged += (_, _) =>
            {
                if (_loading) return;
                _settingsService.Mutate(s =>
                {
                    if (idx < s.Metrics.Count) s.Metrics[idx].ShowSparkline = chkSpark.IsChecked == true;
                });
            };
            Grid.SetColumn(chkSpark, 3);
            grid.Children.Add(chkSpark);

            var meta = new TextBlock
            {
                Text = item.IsCustom && !string.IsNullOrWhiteSpace(item.CustomTarget)
                    ? $"{DescribeKind(item.Kind)} · {item.CustomTarget}"
                    : DescribeKind(item.Kind),
                FontSize = 11,
                Foreground = new SolidColorBrush(Color.Parse("#64748B")),
                VerticalAlignment = VerticalAlignment.Center,
                TextTrimming = TextTrimming.CharacterEllipsis,
                Margin = new Thickness(4, 0, 6, 0)
            };
            Grid.SetColumn(meta, 4);
            grid.Children.Add(meta);

            var actions = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 4, VerticalAlignment = VerticalAlignment.Center };
            var btnUp = MakeTinyBtn("↑", "上移", idx > 0);
            btnUp.Click += (_, _) => MoveMetric(idx, -1);
            var btnDown = MakeTinyBtn("↓", "下移", idx < list.Count - 1);
            btnDown.Click += (_, _) => MoveMetric(idx, 1);
            actions.Children.Add(btnUp);
            actions.Children.Add(btnDown);

            if (item.IsCustom)
            {
                var btnDel = MakeTinyBtn("✕", "删除自定义指标", true);
                btnDel.Foreground = new SolidColorBrush(Color.Parse("#FB7185"));
                btnDel.Click += (_, _) =>
                {
                    _settingsService.Mutate(s =>
                    {
                        if (idx < s.Metrics.Count) s.Metrics.RemoveAt(idx);
                    }, true);
                    RebuildMetricsList();
                };
                actions.Children.Add(btnDel);
            }

            Grid.SetColumn(actions, 5);
            grid.Children.Add(actions);

            rowBorder.Child = grid;
            MetricsListPanel.Children.Add(rowBorder);
        }
    }

    private static Button MakeTinyBtn(string text, string tip, bool enabled)
    {
        var b = new Button
        {
            Content = text,
            Width = 24, Height = 24, Padding = new Thickness(0),
            FontSize = 11,
            Background = new SolidColorBrush(Color.Parse("#1E293B")),
            CornerRadius = new CornerRadius(6),
            IsEnabled = enabled,
            HorizontalContentAlignment = HorizontalAlignment.Center,
            VerticalContentAlignment = VerticalAlignment.Center
        };
        ToolTip.SetTip(b, tip);
        return b;
    }

    private void MoveMetric(int index, int delta)
    {
        int target = index + delta;
        _settingsService.Mutate(s =>
        {
            if (index < 0 || index >= s.Metrics.Count || target < 0 || target >= s.Metrics.Count) return;
            (s.Metrics[index], s.Metrics[target]) = (s.Metrics[target], s.Metrics[index]);
        }, true);
        RebuildMetricsList();
    }

    private void OnToggleAddCustomPanel(object? sender, RoutedEventArgs e)
    {
        AddCustomPanel.IsVisible = !AddCustomPanel.IsVisible;
    }

    private void OnCancelAddCustom(object? sender, RoutedEventArgs e)
    {
        AddCustomPanel.IsVisible = false;
    }

    private void OnCustomKindChanged(object? sender, SelectionChangedEventArgs e)
    {
        if (LblCustomTarget == null || TxtCustomTarget == null || TxtCustomUnit == null || TxtCustomScale == null || LblCustomExtra == null) return;
        switch (CmbCustomKind.SelectedIndex)
        {
            case 0:
                LblCustomTarget.Text = "主机或 IP";
                TxtCustomTarget.Watermark = "例如：223.5.5.5 或 8.8.8.8";
                LblCustomExtra.Text = "刷新间隔(秒)";
                TxtCustomUnit.IsVisible = false;
                TxtCustomScale.IsVisible = false;
                NumCustomRefresh.IsVisible = true;
                break;
            case 1:
                LblCustomTarget.Text = "磁盘盘符";
                TxtCustomTarget.Watermark = "例如：D: 或 E:";
                LblCustomExtra.Text = "颜色 (#HEX)";
                TxtCustomUnit.IsVisible = false;
                TxtCustomScale.IsVisible = false;
                NumCustomRefresh.IsVisible = false;
                break;
            case 2:
                LblCustomTarget.Text = "PDH 路径";
                TxtCustomTarget.Watermark = @"例如：\Memory\Available MBytes";
                LblCustomExtra.Text = "单位 / 倍率";
                TxtCustomUnit.IsVisible = true;
                TxtCustomScale.IsVisible = true;
                NumCustomRefresh.IsVisible = false;
                break;
            case 3:
                LblCustomTarget.Text = "CMD 命令";
                TxtCustomTarget.Watermark = "例如：powershell -c \"(Get-Date).DayOfWeek\"";
                LblCustomExtra.Text = "刷新间隔(秒)";
                TxtCustomUnit.IsVisible = false;
                TxtCustomScale.IsVisible = false;
                NumCustomRefresh.IsVisible = true;
                break;
        }
    }

    private void OnConfirmAddCustom(object? sender, RoutedEventArgs e)
    {
        string target = TxtCustomTarget.Text?.Trim() ?? string.Empty;
        if (string.IsNullOrWhiteSpace(target)) return;

        var kind = CmbCustomKind.SelectedIndex switch
        {
            0 => MetricKind.CustomPing,
            1 => MetricKind.CustomDrive,
            2 => MetricKind.CustomPdh,
            3 => MetricKind.CustomCommand,
            _ => MetricKind.CustomPing
        };

        string label = TxtCustomLabel.Text?.Trim() ?? string.Empty;
        if (string.IsNullOrWhiteSpace(label))
        {
            label = kind switch
            {
                MetricKind.CustomPing => "Ping",
                MetricKind.CustomDrive => $"{target.ToUpperInvariant().TrimEnd('\\')} 盘",
                MetricKind.CustomPdh => "PDH",
                _ => "脚本"
            };
        }

        double scale = 1.0;
        if (double.TryParse(TxtCustomScale.Text, out double parsedScale) && parsedScale != 0)
        {
            scale = parsedScale;
        }

        string color = TxtCustomColor.Text?.Trim() ?? "#38BDF8";
        var newItem = new MetricItemConfig
        {
            Id = $"custom_{Guid.NewGuid():N}"[..16],
            Kind = kind,
            Label = label,
            AccentHex = color,
            IsEnabled = true,
            ShowSparkline = kind is MetricKind.CustomPing or MetricKind.CustomPdh,
            CustomTarget = target,
            CustomUnit = TxtCustomUnit.Text?.Trim(),
            CustomScale = scale,
            WarningThreshold = kind == MetricKind.CustomPing ? 150 : 90,
            RefreshSeconds = (int)(NumCustomRefresh.Value ?? 3)
        };

        _settingsService.Mutate(s => s.Metrics.Add(newItem), true);
        TxtCustomLabel.Text = string.Empty;
        TxtCustomTarget.Text = string.Empty;
        AddCustomPanel.IsVisible = false;
        RebuildMetricsList();
    }

    private void PickShape(WidgetShape shape)
    {
        UpdateShapeButtons(shape);
        _settingsService.Mutate(s => s.Shape = shape, true);
    }

    private void OnPickShapeCard(object? sender, RoutedEventArgs e) => PickShape(WidgetShape.Card);
    private void OnPickShapeOrb(object? sender, RoutedEventArgs e) => PickShape(WidgetShape.Orb);
    private void OnPickShapeVertical(object? sender, RoutedEventArgs e) => PickShape(WidgetShape.VerticalDock);
    private void OnPickShapeCompact(object? sender, RoutedEventArgs e) => PickShape(WidgetShape.Compact);
    private void OnPickShapeDashboard(object? sender, RoutedEventArgs e) => PickShape(WidgetShape.Dashboard);

    private void OnLayoutSliderChanged(object? sender, Avalonia.Controls.Primitives.RangeBaseValueChangedEventArgs e)
    {
        if (_loading) return;
        TxtScaleVal.Text = $"{SldScale.Value:0.00}x";
        TxtRadiusVal.Text = $"{SldRadiusScale.Value:0.00}x";
        TxtSnapVal.Text = $"{(int)Math.Round(SldSnapDist.Value)} px";
        TxtHideDelayVal.Text = $"{(int)Math.Round(SldHideDelay.Value)} ms";
        TxtPeekVal.Text = $"{(int)Math.Round(SldPeekWidth.Value)} px";

        _settingsService.Mutate(s =>
        {
            s.Scale = Math.Round(SldScale.Value, 2);
            s.CornerRadiusScale = Math.Round(SldRadiusScale.Value, 2);
            s.SnapDistance = (int)Math.Round(SldSnapDist.Value);
            s.AutoHideDelayMs = (int)Math.Round(SldHideDelay.Value);
            s.PeekWidth = (int)Math.Round(SldPeekWidth.Value);
        });
    }

    private void OnBehaviorChanged(object? sender, RoutedEventArgs e)
    {
        if (_loading) return;
        _settingsService.Mutate(s =>
        {
            s.EnableEdgeAutoHide = TglAutoHide.IsChecked == true;
            s.Topmost = TglTopmost.IsChecked == true;
            s.ClickThrough = TglClickThrough.IsChecked == true;
        }, true);
    }

    private void OnAutoStartChanged(object? sender, RoutedEventArgs e)
    {
        if (_loading) return;
        bool on = TglAutoStart.IsChecked == true;
        Win32Native.SetAutoStartEnabled(on);
        _settingsService.Mutate(s => s.AutoStart = on, true);
    }

    private void OnColorModeChanged(object? sender, SelectionChangedEventArgs e)
    {
        if (_loading) return;
        var mode = CmbColorMode.SelectedIndex switch
        {
            0 => GlassColorMode.AdaptiveTinted,
            1 => GlassColorMode.Adaptive,
            2 => GlassColorMode.ForceDark,
            3 => GlassColorMode.ForceLight,
            _ => GlassColorMode.AdaptiveTinted
        };
        _settingsService.Mutate(s => s.GlassColorMode = mode, true);
    }

    private void OnGlassSliderChanged(object? sender, Avalonia.Controls.Primitives.RangeBaseValueChangedEventArgs e)
    {
        if (_loading) return;
        TxtTransparencyVal.Text = $"{SldTransparency.Value:0.00}";
        TxtRefractionVal.Text = $"{SldRefraction.Value:0}";
        TxtEdgeSensVal.Text = $"{SldEdgeSens.Value:0.00}";
        TxtSideBoostVal.Text = $"{SldSideBoost.Value:0.00}";
        TxtPhysicsVal.Text = $"{SldPhysics.Value:0.00}";

        _settingsService.Mutate(s =>
        {
            s.GlassTransparency = Math.Round(SldTransparency.Value, 2);
            s.RefractionStrength = Math.Round(SldRefraction.Value, 1);
            s.EdgeRefractionSensitivity = Math.Round(SldEdgeSens.Value, 2);
            s.SideRefractionBoost = Math.Round(SldSideBoost.Value, 2);
            s.DragPhysicsIntensity = Math.Round(SldPhysics.Value, 2);
        });
    }

    private void OnFpsChanged(object? sender, SelectionChangedEventArgs e)
    {
        if (_loading) return;
        int target = CmbTargetFps.SelectedIndex switch { 0 => 30, 2 => 120, _ => 60 };
        int capture = CmbCaptureFps.SelectedIndex == 0 ? 30 : 60;
        _settingsService.Mutate(s =>
        {
            s.TargetFps = target;
            s.CaptureFps = capture;
        }, true);
    }

    private void OnDxgiChanged(object? sender, RoutedEventArgs e)
    {
        if (_loading) return;
        _settingsService.Mutate(s => s.EnableDxgiCapture = TglDxgi.IsChecked == true, true);
    }

    private void UpdateDiagnostics()
    {
        var cap = DesktopBackdropCaptureService.Instance;
        TxtDiagMode.Text = $"捕获模式：{cap.LastCaptureModeSummary}";
        TxtDiagFps.Text = $"渲染 {LiquidGlassClock.MeasuredRenderFps:0} FPS  |  捕获 {cap.MeasuredCaptureFps:0} FPS  |  背景亮度 {_colorAnalyzer.SmoothedLuminance:0.00}";
        DiagSwatch.Background = new SolidColorBrush(Color.FromRgb(_colorAnalyzer.SmoothedR, _colorAnalyzer.SmoothedG, _colorAnalyzer.SmoothedB));
    }

    private void OnResetPositionClick(object? sender, RoutedEventArgs e) => _resetPositionAction();
    private void OnCloseClick(object? sender, RoutedEventArgs e) => Close();

    private static Color ParseHex(string hex)
    {
        try { return Color.Parse(hex); }
        catch { return Color.Parse("#38BDF8"); }
    }

    private static string DescribeKind(MetricKind k) => k switch
    {
        MetricKind.CpuUsage => "CPU 负载",
        MetricKind.GpuUsage => "GPU 负载",
        MetricKind.VramUsage => "显存占用",
        MetricKind.RamUsage => "内存占用",
        MetricKind.NetPair => "上下行网速",
        MetricKind.NetDown => "下行网速",
        MetricKind.NetUp => "上行网速",
        MetricKind.DiskIo => "磁盘读写",
        MetricKind.DiskSpace => "磁盘空间",
        MetricKind.GpuTemp => "GPU 温度",
        MetricKind.Battery => "电池电量",
        MetricKind.Clock => "实时时钟",
        MetricKind.Uptime => "开机时长",
        MetricKind.Ping => "网络延迟",
        MetricKind.CustomPing => "自定义 Ping",
        MetricKind.CustomDrive => "自定义盘符",
        MetricKind.CustomPdh => "自定义 PDH",
        MetricKind.CustomCommand => "自定义命令",
        _ => k.ToString()
    };
}
