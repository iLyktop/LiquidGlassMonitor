using System;
using System.Threading;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using Avalonia.Platform;
using LiquidGlassMonitor.Engine;
using LiquidGlassMonitor.Models;
using LiquidGlassMonitor.Services;
using LiquidGlassMonitor.Views;

namespace LiquidGlassMonitor;

public partial class App : Application
{
    private SettingsService? _settingsService;
    private SystemMonitorService? _monitorService;
    private AdaptiveColorAnalyzer? _colorAnalyzer;
    private FloatingWidgetWindow? _widgetWindow;
    private SettingsWindow? _settingsWindow;
    private TrayIcon? _trayIcon;
    private NativeMenuItem? _toggleVisibleItem;
    private NativeMenuItem? _toggleAutoHideItem;
    private NativeMenuItem? _toggleClickThroughItem;

    public override void Initialize()
    {
        AvaloniaXamlLoader.Load(this);
    }

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop)
        {
            desktop.ShutdownMode = ShutdownMode.OnExplicitShutdown;

            _settingsService = new SettingsService();
            _colorAnalyzer = new AdaptiveColorAnalyzer();
            _monitorService = new SystemMonitorService(_settingsService);
            _monitorService.Start();

            _widgetWindow = new FloatingWidgetWindow(
                _settingsService,
                _monitorService,
                _colorAnalyzer,
                OpenSettings,
                () => ExitApplication(desktop));
            desktop.MainWindow = _widgetWindow;
            _widgetWindow.Show();

            CreateTrayIcon(desktop);
            _settingsService.SettingsChanged += _ => SyncTrayMenuState();

            desktop.Exit += (_, _) =>
            {
                _trayIcon?.Dispose();
                _monitorService?.Dispose();
                DesktopBackdropCaptureService.Instance.Dispose();
                _settingsService?.Dispose();
            };
        }

        base.OnFrameworkInitializationCompleted();
    }

    private void CreateTrayIcon(IClassicDesktopStyleApplicationLifetime desktop)
    {
        try
        {
            var iconUri = new Uri("avares://LiquidGlassMonitor/Assets/app-icon.png");
            using var iconStream = AssetLoader.Open(iconUri);
            var winIcon = new WindowIcon(iconStream);

            var menu = new NativeMenu();

            _toggleVisibleItem = new NativeMenuItem("隐藏悬浮窗");
            _toggleVisibleItem.Click += (_, _) => ToggleWidgetVisibility();
            menu.Add(_toggleVisibleItem);

            var shapeMenu = new NativeMenu();
            shapeMenu.Add(MakeShapeItem("灵动卡片 (Card)", WidgetShape.Card));
            shapeMenu.Add(MakeShapeItem("悬浮水滴球 (Orb)", WidgetShape.Orb));
            shapeMenu.Add(MakeShapeItem("侧边胶囊 (Vertical)", WidgetShape.VerticalDock));
            shapeMenu.Add(MakeShapeItem("精致迷你块 (Compact)", WidgetShape.Compact));
            shapeMenu.Add(MakeShapeItem("波形监控板 (Dashboard)", WidgetShape.Dashboard));
            menu.Add(new NativeMenuItem("切换形态") { Menu = shapeMenu });

            menu.Add(new NativeMenuItemSeparator());

            _toggleAutoHideItem = new NativeMenuItem("靠边自动隐藏") { ToggleType = NativeMenuItemToggleType.CheckBox };
            _toggleAutoHideItem.Click += (_, _) => _settingsService?.Mutate(s => s.EnableEdgeAutoHide = !s.EnableEdgeAutoHide, true);
            menu.Add(_toggleAutoHideItem);

            _toggleClickThroughItem = new NativeMenuItem("鼠标穿透（锁定）") { ToggleType = NativeMenuItemToggleType.CheckBox };
            _toggleClickThroughItem.Click += (_, _) => _settingsService?.Mutate(s => s.ClickThrough = !s.ClickThrough, true);
            menu.Add(_toggleClickThroughItem);

            menu.Add(new NativeMenuItemSeparator());

            var settingsItem = new NativeMenuItem("打开设置与自定义指标...");
            settingsItem.Click += (_, _) => OpenSettings();
            menu.Add(settingsItem);

            var resetItem = new NativeMenuItem("重置悬浮窗位置");
            resetItem.Click += (_, _) => _widgetWindow?.ResetToDefaultPosition();
            menu.Add(resetItem);

            menu.Add(new NativeMenuItemSeparator());

            var exitItem = new NativeMenuItem("退出");
            exitItem.Click += (_, _) => ExitApplication(desktop);
            menu.Add(exitItem);

            _trayIcon = new TrayIcon
            {
                Icon = winIcon,
                ToolTipText = "LiquidGlass Monitor 液态玻璃系统监控",
                Menu = menu,
                IsVisible = true
            };
            _trayIcon.Clicked += (_, _) => OpenSettings();

            var icons = new TrayIcons { _trayIcon };
            TrayIcon.SetIcons(this, icons);
            SyncTrayMenuState();
        }
        catch
        {
        }
    }

    private NativeMenuItem MakeShapeItem(string label, WidgetShape shape)
    {
        var item = new NativeMenuItem(label);
        item.Click += (_, _) => _widgetWindow?.SetShape(shape);
        return item;
    }

    private void SyncTrayMenuState()
    {
        if (_settingsService == null) return;
        if (_toggleVisibleItem != null)
            _toggleVisibleItem.Header = _widgetWindow?.IsVisible == true ? "隐藏悬浮窗" : "显示悬浮窗";
        if (_toggleAutoHideItem != null)
            _toggleAutoHideItem.IsChecked = _settingsService.Current.EnableEdgeAutoHide;
        if (_toggleClickThroughItem != null)
            _toggleClickThroughItem.IsChecked = _settingsService.Current.ClickThrough;
    }

    private void ToggleWidgetVisibility()
    {
        if (_widgetWindow == null) return;
        if (_widgetWindow.IsVisible) _widgetWindow.Hide();
        else _widgetWindow.Show();
        SyncTrayMenuState();
    }

    private void OpenSettings()
    {
        if (_settingsService == null || _colorAnalyzer == null) return;
        if (_settingsWindow != null && _settingsWindow.IsVisible)
        {
            _settingsWindow.Activate();
            return;
        }
        _settingsWindow = new SettingsWindow(
            _settingsService,
            _colorAnalyzer,
            () => _widgetWindow?.ResetToDefaultPosition());
        _settingsWindow.Closed += (_, _) =>
        {
            if (_widgetWindow != null) _widgetWindow.IsSettingsWindowOpen = false;
            _settingsWindow = null;
        };
        if (_widgetWindow != null) _widgetWindow.IsSettingsWindowOpen = true;
        _settingsWindow.Show();
        _settingsWindow.Activate();
    }

    private static void ExitApplication(IClassicDesktopStyleApplicationLifetime desktop)
    {
        desktop.Shutdown();
    }
}
