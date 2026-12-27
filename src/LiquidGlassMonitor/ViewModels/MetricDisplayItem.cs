using System;
using System.ComponentModel;
using System.Runtime.CompilerServices;
using Avalonia.Media;
using LiquidGlassMonitor.Models;

namespace LiquidGlassMonitor.ViewModels;

public sealed class MetricDisplayItem : INotifyPropertyChanged
{
    private string _label = string.Empty;
    private string _primaryValue = "--";
    private string _secondaryValue = string.Empty;
    private double _normalizedRatio;
    private Color _accentColor = Color.Parse("#38BDF8");
    private IBrush _accentBrush = new SolidColorBrush(Color.Parse("#38BDF8"));
    private IBrush _primaryTextBrush = new SolidColorBrush(Colors.White);
    private IBrush _secondaryTextBrush = new SolidColorBrush(Color.FromArgb(200, 226, 236, 250));
    private IBrush _mutedTextBrush = new SolidColorBrush(Color.FromArgb(156, 200, 214, 232));
    private IBrush _tileBgBrush = new SolidColorBrush(Color.FromArgb(34, 255, 255, 255));
    private IBrush _tileBorderBrush = new SolidColorBrush(Color.FromArgb(44, 255, 255, 255));
    private IBrush _valueTextBrush = new SolidColorBrush(Colors.White);
    private Color _sparklineBaseColor = Color.FromArgb(40, 255, 255, 255);
    private bool _showSparkline;
    private bool _isWarning;
    private float[] _history = Array.Empty<float>();
    private string _iconGlyph = "●";

    public string Id { get; init; } = string.Empty;
    public MetricKind Kind { get; set; }

    public string Label { get => _label; set => SetField(ref _label, value); }
    public string PrimaryValue { get => _primaryValue; set => SetField(ref _primaryValue, value); }
    public string SecondaryValue { get => _secondaryValue; set => SetField(ref _secondaryValue, value); }
    public double NormalizedRatio { get => _normalizedRatio; set => SetField(ref _normalizedRatio, value); }
    public Color AccentColor { get => _accentColor; set => SetField(ref _accentColor, value); }
    public IBrush AccentBrush { get => _accentBrush; set => SetField(ref _accentBrush, value); }
    public IBrush PrimaryTextBrush { get => _primaryTextBrush; set => SetField(ref _primaryTextBrush, value); }
    public IBrush SecondaryTextBrush { get => _secondaryTextBrush; set => SetField(ref _secondaryTextBrush, value); }
    public IBrush MutedTextBrush { get => _mutedTextBrush; set => SetField(ref _mutedTextBrush, value); }
    public IBrush TileBgBrush { get => _tileBgBrush; set => SetField(ref _tileBgBrush, value); }
    public IBrush TileBorderBrush { get => _tileBorderBrush; set => SetField(ref _tileBorderBrush, value); }
    public IBrush ValueTextBrush { get => _valueTextBrush; set => SetField(ref _valueTextBrush, value); }
    public Color SparklineBaseColor { get => _sparklineBaseColor; set => SetField(ref _sparklineBaseColor, value); }
    public bool ShowSparkline { get => _showSparkline; set => SetField(ref _showSparkline, value); }
    public bool IsWarning { get => _isWarning; set => SetField(ref _isWarning, value); }
    public float[] History { get => _history; set => SetField(ref _history, value); }
    public string IconGlyph { get => _iconGlyph; set => SetField(ref _iconGlyph, value); }

    public bool HasSecondary => !string.IsNullOrWhiteSpace(SecondaryValue);

    public void UpdateFromSnapshot(MetricSnapshot s)
    {
        Kind = s.Kind;
        Label = s.Label;
        PrimaryValue = s.PrimaryValue;
        if (_secondaryValue != s.SecondaryValue)
        {
            _secondaryValue = s.SecondaryValue;
            OnPropertyChanged(nameof(SecondaryValue));
            OnPropertyChanged(nameof(HasSecondary));
        }
        NormalizedRatio = s.NormalizedRatio;
        ShowSparkline = s.ShowSparkline;
        IsWarning = s.IsWarning;
        History = s.History;
        IconGlyph = s.IconGlyph;

        var parsed = TryParseHex(s.AccentHex, Color.Parse("#38BDF8"));
        if (_accentColor != parsed)
        {
            AccentColor = parsed;
            AccentBrush = new SolidColorBrush(parsed);
        }
        UpdateValueBrush();
    }

    public void ApplyTheme(IBrush primary, IBrush secondary, IBrush muted, IBrush tileBg, IBrush tileBorder, Color sparkBase)
    {
        PrimaryTextBrush = primary;
        SecondaryTextBrush = secondary;
        MutedTextBrush = muted;
        TileBgBrush = tileBg;
        TileBorderBrush = tileBorder;
        SparklineBaseColor = sparkBase;
        UpdateValueBrush();
    }

    private void UpdateValueBrush()
    {
        ValueTextBrush = _isWarning
            ? new SolidColorBrush(Color.Parse("#FB7185"))
            : _primaryTextBrush;
    }

    public static Color TryParseHex(string? hex, Color fallback)
    {
        if (string.IsNullOrWhiteSpace(hex)) return fallback;
        try
        {
            return Color.Parse(hex.Trim());
        }
        catch
        {
            return fallback;
        }
    }

    public event PropertyChangedEventHandler? PropertyChanged;

    private void OnPropertyChanged([CallerMemberName] string? name = null)
        => PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));

    private void SetField<T>(ref T field, T value, [CallerMemberName] string? name = null)
    {
        if (!Equals(field, value))
        {
            field = value;
            OnPropertyChanged(name);
        }
    }
}
