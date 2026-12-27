using System;
using System.IO;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Threading;
using LiquidGlassMonitor.Models;

namespace LiquidGlassMonitor.Services;

public sealed class SettingsService : IDisposable
{
    public static readonly JsonSerializerOptions JsonOptions = new()
    {
        WriteIndented = true,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        Converters = { new JsonStringEnumConverter() }
    };

    private readonly object _lock = new();
    private Timer? _debounceTimer;
    private bool _disposed;

    public string FilePath { get; }
    public AppSettings Current { get; private set; }

    public event Action<AppSettings>? SettingsChanged;

    public SettingsService(string? customPath = null)
    {
        FilePath = customPath ?? ResolveDefaultPath();
        Current = Load();
    }

    private static string ResolveDefaultPath()
    {
        try
        {
            var appData = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
            if (!string.IsNullOrWhiteSpace(appData))
            {
                return Path.Combine(appData, "LiquidGlassMonitor", "settings.json");
            }
        }
        catch
        {
        }
        return Path.Combine(AppContext.BaseDirectory, "settings.json");
    }

    public static AppSettings CreateDefault()
    {
        var s = new AppSettings();
        s.ClampAndNormalize();
        return s;
    }

    public AppSettings Load()
    {
        try
        {
            if (File.Exists(FilePath))
            {
                var json = File.ReadAllText(FilePath);
                var loaded = JsonSerializer.Deserialize<AppSettings>(json, JsonOptions);
                if (loaded != null)
                {
                    loaded.ClampAndNormalize();
                    return loaded;
                }
            }
        }
        catch
        {
        }
        return CreateDefault();
    }

    public void ApplyAndNotify(AppSettings updated, bool saveImmediately = false)
    {
        updated.ClampAndNormalize();
        Current = updated;
        if (saveImmediately)
        {
            SaveNow();
        }
        else
        {
            SaveDebounced();
        }
        RaiseSettingsChanged();
    }

    public void Mutate(Action<AppSettings> mutator, bool saveImmediately = false)
    {
        mutator(Current);
        Current.ClampAndNormalize();
        if (saveImmediately)
        {
            SaveNow();
        }
        else
        {
            SaveDebounced();
        }
        RaiseSettingsChanged();
    }

    public void SaveDebounced(int delayMs = 350)
    {
        lock (_lock)
        {
            if (_disposed)
            {
                return;
            }
            if (_debounceTimer == null)
            {
                _debounceTimer = new Timer(_ => SaveNow(), null, delayMs, Timeout.Infinite);
            }
            else
            {
                _debounceTimer.Change(delayMs, Timeout.Infinite);
            }
        }
    }

    public void SaveNow()
    {
        string json;
        string path;
        lock (_lock)
        {
            Current.ClampAndNormalize();
            json = JsonSerializer.Serialize(Current, JsonOptions);
            path = FilePath;
        }

        try
        {
            var dir = Path.GetDirectoryName(path);
            if (!string.IsNullOrEmpty(dir))
            {
                Directory.CreateDirectory(dir);
            }
            var tempPath = path + ".tmp";
            File.WriteAllText(tempPath, json);
            File.Move(tempPath, path, overwrite: true);
        }
        catch
        {
            try
            {
                var fallback = Path.Combine(AppContext.BaseDirectory, "settings.json");
                File.WriteAllText(fallback, json);
            }
            catch
            {
            }
        }
    }

    private void RaiseSettingsChanged()
    {
        var handler = SettingsChanged;
        if (handler == null)
        {
            return;
        }
        foreach (var d in handler.GetInvocationList())
        {
            try
            {
                ((Action<AppSettings>)d)(Current);
            }
            catch
            {
            }
        }
    }

    public void Dispose()
    {
        lock (_lock)
        {
            if (_disposed)
            {
                return;
            }
            _disposed = true;
            _debounceTimer?.Dispose();
            _debounceTimer = null;
        }
        SaveNow();
    }
}
