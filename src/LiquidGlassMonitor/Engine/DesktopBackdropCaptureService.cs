using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Runtime.Intrinsics;
using System.Text;
using System.Threading;
using Avalonia.Threading;
using SkiaSharp;

namespace LiquidGlassMonitor.Engine;

public sealed class DesktopBackdropCaptureService : IDisposable
{
    private struct RECT
    {
        public int Left;
        public int Top;
        public int Right;
        public int Bottom;
    }

    private struct BITMAPINFOHEADER
    {
        public uint biSize;
        public int biWidth;
        public int biHeight;
        public ushort biPlanes;
        public ushort biBitCount;
        public uint biCompression;
        public uint biSizeImage;
        public int biXPelsPerMeter;
        public int biYPelsPerMeter;
        public uint biClrUsed;
        public uint biClrImportant;
    }

    private struct BITMAPINFO
    {
        public BITMAPINFOHEADER bmiHeader;
        public uint bmiColors;
    }

    private static readonly uint CurrentProcessId = (uint)Environment.ProcessId;

    private readonly object _reqLock = new();
    private readonly ManualResetEventSlim _wakeEvent = new(initialState: false);
    private Thread? _workerThread;
    private nint _targetExcludeHwnd;
    private int _reqX;
    private int _reqY;
    private int _reqW;
    private int _reqH;
    private long _lastRequestTicks;
    private volatile bool _disposed;

    private readonly object _frameLock = new();
    private byte[]? _publishedPixels;
    private byte[]? _backBuffer;
    private int _pubX;
    private int _pubY;
    private int _pubW;
    private int _pubH;
    private long _publishedVersion;
    private long _lastRealCaptureTicks;

    private nint _affinityHwnd;
    private bool _affinityApplied;
    private long _lastAffinityCheckTicks;

    private readonly object _wallpaperLock = new();
    private SKBitmap? _wallpaperBitmap;
    private string? _lastWallpaperPath;
    private double _lastWallpaperCheckTime = -100.0;

    [ThreadStatic] private static SKBitmap? _rtBitmap0;
    [ThreadStatic] private static SKBitmap? _rtBitmap1;
    [ThreadStatic] private static SKImage? _rtImage0;
    [ThreadStatic] private static SKImage? _rtImage1;
    [ThreadStatic] private static SKShader? _rtShader0;
    [ThreadStatic] private static SKShader? _rtShader1;
    [ThreadStatic] private static int _rtSlot;
    [ThreadStatic] private static long _rtVersion;
    [ThreadStatic] private static int _rtOriginX;
    [ThreadStatic] private static int _rtOriginY;
    [ThreadStatic] private static int _rtW;
    [ThreadStatic] private static int _rtH;

    private int _cachedScreenX;
    private int _cachedScreenY;
    private int _cachedScreenW;
    private int _cachedScreenH;
    private long _lastScreenMetricsTicks;

    private nint _bitBltMemDc;
    private nint _bitBltDib;
    private nint _bitBltOldObj;
    private nint _bitBltBits;
    private int _bitBltW;
    private int _bitBltH;

    private int _unionMinX = int.MaxValue;
    private int _unionMinY = int.MaxValue;
    private int _unionMaxX = int.MinValue;
    private int _unionMaxY = int.MinValue;
    private long _unionWindowStartTicks;

    private const uint SPI_GETDESKWALLPAPER = 115u;
    private const int SM_CXSCREEN = 0;
    private const int SM_CYSCREEN = 1;
    private const int SM_XVIRTUALSCREEN = 76;
    private const int SM_YVIRTUALSCREEN = 77;
    private const int SM_CXVIRTUALSCREEN = 78;
    private const int SM_CYVIRTUALSCREEN = 79;
    private const uint SRCCOPY = 13369376u;
    private const uint WDA_NONE = 0u;
    private const uint WDA_EXCLUDEFROMCAPTURE = 17u;

    public string LastCaptureModeSummary { get; private set; } = "初始化中";
    public float LastMeasuredLuminance { get; private set; } = 0.25f;
    public byte LastAvgR { get; private set; } = 28;
    public byte LastAvgG { get; private set; } = 36;
    public byte LastAvgB { get; private set; } = 56;
    public double MeasuredCaptureFps { get; private set; }

    public static DesktopBackdropCaptureService Instance { get; } = new();

    private DesktopBackdropCaptureService()
    {
    }

    private void GetCachedVirtualScreenBounds(long nowTicks, out int screenX, out int screenY, out int screenW, out int screenH)
    {
        if (_cachedScreenW > 0 && _cachedScreenH > 0 && (nowTicks - _lastScreenMetricsTicks) < Stopwatch.Frequency * 2)
        {
            screenX = _cachedScreenX;
            screenY = _cachedScreenY;
            screenW = _cachedScreenW;
            screenH = _cachedScreenH;
            return;
        }
        int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (vw <= 0 || vh <= 0)
        {
            vx = 0;
            vy = 0;
            vw = Math.Max(640, GetSystemMetrics(SM_CXSCREEN));
            vh = Math.Max(480, GetSystemMetrics(SM_CYSCREEN));
        }
        screenX = vx;
        screenY = vy;
        screenW = Math.Max(640, vw);
        screenH = Math.Max(480, vh);
        _cachedScreenX = screenX;
        _cachedScreenY = screenY;
        _cachedScreenW = screenW;
        _cachedScreenH = screenH;
        _lastScreenMetricsTicks = nowTicks;
    }

    public SKShader? AcquireBackdropShader(nint excludeHwnd, int minX, int minY, int maxX, int maxY, out int imgOriginX, out int imgOriginY, out int imgWidth, out int imgHeight)
    {
        imgWidth = 0;
        imgHeight = 0;
        if (AcquireBackdropBitmap(excludeHwnd, minX, minY, maxX, maxY, out imgOriginX, out imgOriginY) == null)
        {
            return null;
        }
        var img = _rtSlot != 0 ? _rtImage1 : _rtImage0;
        if (img == null)
        {
            return null;
        }
        ref SKShader? shaderSlot = ref (_rtSlot != 0 ? ref _rtShader1 : ref _rtShader0);
        shaderSlot ??= img.ToShader(SKShaderTileMode.Clamp, SKShaderTileMode.Clamp);
        imgWidth = img.Width;
        imgHeight = img.Height;
        return shaderSlot;
    }

    public unsafe SKBitmap? AcquireBackdropBitmap(nint excludeHwnd, int minX, int minY, int maxX, int maxY, out int imgOriginX, out int imgOriginY)
    {
        imgOriginX = minX;
        imgOriginY = minY;
        if (_disposed || !OperatingSystem.IsWindows() || maxX - minX <= 2 || maxY - minY <= 2)
        {
            return null;
        }
        long timestamp = Stopwatch.GetTimestamp();
        GetCachedVirtualScreenBounds(timestamp, out int vLeft, out int vTop, out int vW, out int vH);
        int vRight = vLeft + vW;
        int vBottom = vTop + vH;
        int unionMinX, unionMinY, unionMaxX, unionMaxY;
        lock (_reqLock)
        {
            if ((timestamp - _unionWindowStartTicks) * 1000 / Stopwatch.Frequency > 120)
            {
                _unionMinX = minX;
                _unionMinY = minY;
                _unionMaxX = maxX;
                _unionMaxY = maxY;
                _unionWindowStartTicks = timestamp;
            }
            else
            {
                _unionMinX = Math.Min(_unionMinX, minX);
                _unionMinY = Math.Min(_unionMinY, minY);
                _unionMaxX = Math.Max(_unionMaxX, maxX);
                _unionMaxY = Math.Max(_unionMaxY, maxY);
            }
            unionMinX = _unionMinX;
            unionMinY = _unionMinY;
            unionMaxX = _unionMaxX;
            unionMaxY = _unionMaxY;
        }
        int reqX = Math.Clamp((unionMinX - 48) >> 6 << 6, vLeft, Math.Max(vLeft, vRight - 64));
        int reqW = Math.Clamp(Math.Clamp((unionMaxX + 48 + 63) >> 6 << 6, reqX + 64, vRight) - reqX, 64, 3840);
        int reqY = Math.Clamp((unionMinY - 32) >> 5 << 5, vTop, Math.Max(vTop, vBottom - 64));
        int reqH = Math.Clamp(Math.Clamp((unionMaxY + 32 + 31) >> 5 << 5, reqY + 64, vBottom) - reqY, 64, 1440);
        UpdateRequestAndStartWorker(excludeHwnd, reqX, reqY, reqW, reqH);

        int px = 0, py = 0, pw = 0, ph = 0;
        long rtVersion = 0L;
        int nextSlot = _rtSlot ^ 1;
        ref SKBitmap? bmpRef = ref (nextSlot == 0 ? ref _rtBitmap0 : ref _rtBitmap1);
        ref SKImage? imgRef = ref (nextSlot == 0 ? ref _rtImage0 : ref _rtImage1);
        ref SKShader? shaderRef = ref (nextSlot == 0 ? ref _rtShader0 : ref _rtShader1);
        nint copiedPixels = IntPtr.Zero;
        lock (_frameLock)
        {
            if (_publishedPixels != null && _pubW > 0 && _pubH > 0)
            {
                var curBmp = _rtSlot == 0 ? _rtBitmap0 : _rtBitmap1;
                var curImg = _rtSlot == 0 ? _rtImage0 : _rtImage1;
                if (curBmp != null && curImg != null && _rtVersion == _publishedVersion && _rtW == _pubW && _rtH == _pubH)
                {
                    imgOriginX = _rtOriginX;
                    imgOriginY = _rtOriginY;
                    return curBmp;
                }
                px = _pubX;
                py = _pubY;
                pw = _pubW;
                ph = _pubH;
                rtVersion = _publishedVersion;
                if (bmpRef == null || bmpRef.Width != pw || bmpRef.Height != ph)
                {
                    shaderRef?.Dispose();
                    shaderRef = null;
                    imgRef?.Dispose();
                    imgRef = null;
                    bmpRef?.Dispose();
                    bmpRef = new SKBitmap(new SKImageInfo(pw, ph, SKColorType.Bgra8888, SKAlphaType.Premul));
                }
                nint pixels = bmpRef.GetPixels();
                int bytes = pw * ph * 4;
                if (pixels != IntPtr.Zero && _publishedPixels.Length >= bytes)
                {
                    fixed (byte* srcPtr = _publishedPixels)
                    {
                        Buffer.MemoryCopy(srcPtr, (void*)pixels, bytes, bytes);
                    }
                    copiedPixels = pixels;
                }
            }
        }
        if (copiedPixels != IntPtr.Zero && bmpRef != null && pw > 0 && ph > 0)
        {
            shaderRef?.Dispose();
            shaderRef = null;
            imgRef?.Dispose();
            imgRef = SKImage.FromPixels(bmpRef.Info, copiedPixels, bmpRef.RowBytes);
            _rtSlot = nextSlot;
            _rtVersion = rtVersion;
            _rtOriginX = px;
            _rtOriginY = py;
            _rtW = pw;
            _rtH = ph;
            imgOriginX = px;
            imgOriginY = py;
            return bmpRef;
        }
        var fallbackBmp = _rtSlot == 0 ? _rtBitmap0 : _rtBitmap1;
        var fallbackImg = _rtSlot == 0 ? _rtImage0 : _rtImage1;
        if (fallbackBmp != null && fallbackImg != null)
        {
            imgOriginX = _rtOriginX;
            imgOriginY = _rtOriginY;
            return fallbackBmp;
        }
        return null;
    }

    /// <summary>
    /// Samples a 5x5 grid over the screen rectangle to compute average perceptual luminance and RGB backdrop tint.
    /// </summary>
    public bool TrySampleRegionStats(int screenMinX, int screenMinY, int screenMaxX, int screenMaxY,
        out float luminance, out byte avgR, out byte avgG, out byte avgB)
    {
        luminance = LastMeasuredLuminance;
        avgR = LastAvgR;
        avgG = LastAvgG;
        avgB = LastAvgB;
        if (screenMaxX <= screenMinX || screenMaxY <= screenMinY)
        {
            return false;
        }
        lock (_frameLock)
        {
            if (_publishedPixels == null || _pubW <= 0 || _pubH <= 0)
            {
                return false;
            }
            int x0 = Math.Clamp(screenMinX - _pubX, 0, _pubW - 1);
            int y0 = Math.Clamp(screenMinY - _pubY, 0, _pubH - 1);
            int x1 = Math.Clamp(screenMaxX - _pubX, 0, _pubW - 1);
            int y1 = Math.Clamp(screenMaxY - _pubY, 0, _pubH - 1);
            if (x1 <= x0 || y1 <= y0)
            {
                return false;
            }
            double sumLum = 0.0;
            double sumR = 0.0;
            double sumG = 0.0;
            double sumB = 0.0;
            int count = 0;
            const int grid = 5;
            for (int row = 0; row < grid; row++)
            {
                int sy = y0 + (int)((y1 - y0) * ((row + 0.5) / grid));
                int rowOffset = sy * _pubW * 4;
                for (int col = 0; col < grid; col++)
                {
                    int sx = x0 + (int)((x1 - x0) * ((col + 0.5) / grid));
                    int idx = rowOffset + sx * 4;
                    if (idx + 2 < _publishedPixels.Length)
                    {
                        byte b = _publishedPixels[idx];
                        byte g = _publishedPixels[idx + 1];
                        byte r = _publishedPixels[idx + 2];
                        sumR += r;
                        sumG += g;
                        sumB += b;
                        sumLum += (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255.0;
                        count++;
                    }
                }
            }
            if (count == 0)
            {
                return false;
            }
            luminance = (float)(sumLum / count);
            avgR = (byte)Math.Clamp((int)Math.Round(sumR / count), 0, 255);
            avgG = (byte)Math.Clamp((int)Math.Round(sumG / count), 0, 255);
            avgB = (byte)Math.Clamp((int)Math.Round(sumB / count), 0, 255);
            LastMeasuredLuminance = luminance;
            LastAvgR = avgR;
            LastAvgG = avgG;
            LastAvgB = avgB;
            return true;
        }
    }

    public void SyncCaptureExclusionForWindow(nint hwnd, bool excludeFromCapture)
    {
        if (hwnd == IntPtr.Zero || !OperatingSystem.IsWindows())
        {
            return;
        }
        uint desired = excludeFromCapture ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE;
        if (GetWindowDisplayAffinity(hwnd, out var curAffinity) && curAffinity == desired)
        {
            _affinityHwnd = hwnd;
            _affinityApplied = excludeFromCapture;
            return;
        }
        Dispatcher.UIThread.Post(() =>
        {
            try
            {
                if (!_disposed && hwnd != IntPtr.Zero && IsWindow(hwnd))
                {
                    SetWindowDisplayAffinity(hwnd, desired);
                    _affinityHwnd = hwnd;
                    _affinityApplied = excludeFromCapture;
                }
            }
            catch
            {
            }
        }, DispatcherPriority.Send);
    }

    private void UpdateRequestAndStartWorker(nint excludeHwnd, int reqX, int reqY, int reqW, int reqH)
    {
        long timestamp = Stopwatch.GetTimestamp();
        lock (_reqLock)
        {
            bool changed = _reqX != reqX || _reqY != reqY || _reqW != reqW || _reqH != reqH;
            _targetExcludeHwnd = excludeHwnd;
            _reqX = reqX;
            _reqY = reqY;
            _reqW = reqW;
            _reqH = reqH;
            _lastRequestTicks = timestamp;
            if (_workerThread == null && !_disposed)
            {
                _workerThread = new Thread(CaptureWorkerLoop)
                {
                    Name = "LiquidGlassMonitor.DesktopCapture",
                    IsBackground = true,
                    Priority = ThreadPriority.AboveNormal
                };
                _workerThread.Start();
            }
            if (changed || !_wakeEvent.IsSet)
            {
                _wakeEvent.Set();
            }
        }
    }

    private void CaptureWorkerLoop()
    {
        bool periodSet = false;
        try { periodSet = timeBeginPeriod(1u) == 0; } catch { }
        try
        {
            CaptureWorkerLoopCore();
        }
        finally
        {
            if (periodSet)
            {
                try { timeEndPeriod(1u); } catch { }
            }
        }
    }

    private void CaptureWorkerLoopCore()
    {
        using var dxgi = new DxgiDesktopDuplicator();
        long retryDxgiAfter = 0L;
        long frequency = Stopwatch.Frequency;
        int lastX = -1, lastY = -1, lastW = -1, lastH = -1;
        int frameCount = 0;
        long fpsWindowStart = Stopwatch.GetTimestamp();
        try
        {
            while (!_disposed)
            {
                long elapsedSinceReqMs;
                nint excludeHwnd;
                int reqX, reqY, reqW, reqH;
                bool shouldSleep;
                lock (_reqLock)
                {
                    elapsedSinceReqMs = (Stopwatch.GetTimestamp() - _lastRequestTicks) * 1000 / frequency;
                    excludeHwnd = _targetExcludeHwnd;
                    reqX = _reqX;
                    reqY = _reqY;
                    reqW = _reqW;
                    reqH = _reqH;
                    shouldSleep = elapsedSinceReqMs > 450 || reqW <= 0 || reqH <= 0;
                    if (shouldSleep)
                    {
                        _wakeEvent.Reset();
                    }
                }
                if (shouldSleep)
                {
                    MeasuredCaptureFps = 0.0;
                    _wakeEvent.Wait(500);
                    fpsWindowStart = Stopwatch.GetTimestamp();
                    frameCount = 0;
                    continue;
                }

                long timestamp = Stopwatch.GetTimestamp();
                bool useDxgi = LiquidGlassConfig.EnableDxgiHardwareCapture;
                bool excluded = true;
                if (excludeHwnd != IntPtr.Zero)
                {
                    excluded = GetWindowDisplayAffinity(excludeHwnd, out var aff) && aff == WDA_EXCLUDEFROMCAPTURE;
                    if (!excluded && (timestamp - _lastAffinityCheckTicks) * 1000 / frequency > 60)
                    {
                        _lastAffinityCheckTicks = timestamp;
                        SyncCaptureExclusionForWindow(excludeHwnd, true);
                    }
                }

                try
                {
                    bool captured = false;
                    bool rectChanged = reqX != lastX || reqY != lastY || reqW != lastW || reqH != lastH;
                    if (excluded)
                    {
                        if (useDxgi)
                        {
                            int cx = reqX + reqW / 2;
                            int cy = reqY + reqH / 2;
                            if ((!dxgi.IsInitialized || !dxgi.ContainsPoint(cx, cy)) && timestamp >= retryDxgiAfter && !dxgi.TryInitialize(cx, cy))
                            {
                                retryDxgiAfter = timestamp + frequency / 8;
                            }
                            if (dxgi.IsInitialized)
                            {
                                byte[] buf = RentBackBuffer(reqW * reqH * 4);
                                bool published = false;
                                try
                                {
                                    var status = dxgi.TryCaptureStrip(reqX, reqY, reqW, reqH, buf, rectChanged, rectChanged ? 4u : 0u);
                                    if (status == DxgiCaptureStatus.AccessLost)
                                    {
                                        if (dxgi.TryInitialize(cx, cy))
                                        {
                                            status = dxgi.TryCaptureStrip(reqX, reqY, reqW, reqH, buf, true, 8u);
                                        }
                                        else
                                        {
                                            retryDxgiAfter = timestamp + frequency / 10;
                                        }
                                    }
                                    switch (status)
                                    {
                                        case DxgiCaptureStatus.NewFrame:
                                            PublishFrame(buf, reqX, reqY, reqW, reqH, true);
                                            published = true;
                                            lastX = reqX; lastY = reqY; lastW = reqW; lastH = reqH;
                                            LastCaptureModeSummary = $"DXGI 硬件捕获 ({reqW}×{reqH})";
                                            captured = true;
                                            break;
                                        case DxgiCaptureStatus.NoChange:
                                            if (_publishedVersion > 0)
                                            {
                                                LastCaptureModeSummary = $"DXGI 静止复用 ({reqW}×{reqH})";
                                                captured = true;
                                            }
                                            break;
                                    }
                                }
                                finally
                                {
                                    if (!published)
                                    {
                                        ReturnBackBuffer(buf);
                                    }
                                }
                            }
                        }

                        if (!captured)
                        {
                            byte[] buf = RentBackBuffer(reqW * reqH * 4);
                            if (TryCaptureDesktopBitBlt(reqX, reqY, reqW, reqH, buf))
                            {
                                PublishFrame(buf, reqX, reqY, reqW, reqH, true);
                                lastX = reqX; lastY = reqY; lastW = reqW; lastH = reqH;
                                LastCaptureModeSummary = $"BitBlt 捕获 ({reqW}×{reqH})";
                                captured = true;
                            }
                            else
                            {
                                ReturnBackBuffer(buf);
                            }
                        }
                    }
                    else if (_publishedVersion > 0)
                    {
                        captured = true;
                    }

                    if (!captured)
                    {
                        long ageMs = _lastRealCaptureTicks > 0 ? (timestamp - _lastRealCaptureTicks) * 1000 / frequency : long.MaxValue;
                        bool fs = IsForegroundFullscreenApp(excludeHwnd);
                        if (_publishedVersion > 0 && (ageMs < 2500 || fs))
                        {
                            LastCaptureModeSummary = fs ? "全屏保护（保留上一帧）" : "切换保护（保留上一帧）";
                        }
                        else
                        {
                            byte[] buf = RentBackBuffer(reqW * reqH * 4);
                            if (TryCaptureWallpaperStrip(reqX, reqY, reqW, reqH, buf))
                            {
                                PublishFrame(buf, reqX, reqY, reqW, reqH, false);
                                lastX = reqX; lastY = reqY; lastW = reqW; lastH = reqH;
                                LastCaptureModeSummary = "壁纸回退模式";
                            }
                            else
                            {
                                ReturnBackBuffer(buf);
                            }
                        }
                    }
                }
                catch
                {
                }

                frameCount++;
                long now = Stopwatch.GetTimestamp();
                double window = (double)(now - fpsWindowStart) / frequency;
                if (window >= 0.5)
                {
                    MeasuredCaptureFps = frameCount / window;
                    frameCount = 0;
                    fpsWindowStart = now;
                }

                int fps = Math.Clamp(LiquidGlassConfig.BackdropCaptureFps, 10, 120);
                long targetEnd = timestamp + (long)(frequency / (double)fps);
                while (!_disposed)
                {
                    double remMs = (targetEnd - Stopwatch.GetTimestamp()) * 1000.0 / frequency;
                    if (remMs <= 0.15) break;
                    if (remMs > 1.5) Thread.Sleep((int)(remMs - 0.5));
                    else if (remMs > 0.6) Thread.Sleep(1);
                    else Thread.Yield();
                }
            }
        }
        finally
        {
            ReleaseBitBltCache();
            nint affHwnd = _affinityHwnd;
            if (affHwnd != IntPtr.Zero && _affinityApplied)
            {
                _affinityApplied = false;
                try
                {
                    if (IsWindow(affHwnd))
                    {
                        SetWindowDisplayAffinity(affHwnd, WDA_NONE);
                    }
                }
                catch { }
            }
        }
    }

    private static bool IsForegroundFullscreenApp(nint excludeHwnd)
    {
        try
        {
            nint fg = GetForegroundWindow();
            if (fg == IntPtr.Zero || fg == excludeHwnd) return false;
            GetWindowThreadProcessId(fg, out uint pid);
            if (pid == CurrentProcessId) return false;
            string cls = GetWindowClassName(fg);
            if (cls is "Progman" or "WorkerW" or "Shell_TrayWnd") return false;
            if (cls.Contains("SlideShow", StringComparison.OrdinalIgnoreCase) || cls == "screenClass") return true;
            if (!GetWindowRect(fg, out var r)) return false;
            int sw = Math.Max(640, GetSystemMetrics(SM_CXSCREEN));
            int sh = Math.Max(480, GetSystemMetrics(SM_CYSCREEN));
            return (r.Right - r.Left) >= sw - 8 && (r.Bottom - r.Top) >= sh - 8;
        }
        catch
        {
            return false;
        }
    }

    private byte[] RentBackBuffer(int requiredBytes)
    {
        lock (_frameLock)
        {
            if (_backBuffer != null && _backBuffer.Length >= requiredBytes && _backBuffer.Length <= requiredBytes * 2)
            {
                var buf = _backBuffer;
                _backBuffer = null;
                return buf;
            }
        }
        return new byte[requiredBytes];
    }

    private void ReturnBackBuffer(byte[]? buffer)
    {
        if (buffer == null) return;
        lock (_frameLock)
        {
            if (!_disposed && _backBuffer == null)
            {
                _backBuffer = buffer;
            }
        }
    }

    private void PublishFrame(byte[] pixels, int x, int y, int w, int h, bool isRealCapture)
    {
        lock (_frameLock)
        {
            if (!_disposed)
            {
                _backBuffer = _publishedPixels;
                _publishedPixels = pixels;
                _pubX = x;
                _pubY = y;
                _pubW = w;
                _pubH = h;
                _publishedVersion++;
                if (isRealCapture)
                {
                    _lastRealCaptureTicks = Stopwatch.GetTimestamp();
                }
            }
        }
    }

    private void ReleaseBitBltCache()
    {
        if (_bitBltMemDc != IntPtr.Zero)
        {
            if (_bitBltOldObj != IntPtr.Zero)
            {
                SelectObject(_bitBltMemDc, _bitBltOldObj);
                _bitBltOldObj = IntPtr.Zero;
            }
            if (_bitBltDib != IntPtr.Zero)
            {
                DeleteObject(_bitBltDib);
                _bitBltDib = IntPtr.Zero;
            }
            DeleteDC(_bitBltMemDc);
            _bitBltMemDc = IntPtr.Zero;
        }
        else if (_bitBltDib != IntPtr.Zero)
        {
            DeleteObject(_bitBltDib);
            _bitBltDib = IntPtr.Zero;
        }
        _bitBltBits = IntPtr.Zero;
        _bitBltW = 0;
        _bitBltH = 0;
    }

    private static unsafe void CopyPixelsOpaqueSimd(uint* src, uint* dst, int pixelCount)
    {
        int i = 0;
        if (Vector256.IsHardwareAccelerated && pixelCount >= 8)
        {
            var alphaMask = Vector256.Create(0xFF000000u);
            int limit = pixelCount - 7;
            for (; i < limit; i += 8)
            {
                Vector256.Store(Vector256.BitwiseOr(Vector256.Load(src + i), alphaMask), dst + i);
            }
        }
        else if (Vector128.IsHardwareAccelerated && pixelCount >= 4)
        {
            var alphaMask = Vector128.Create(0xFF000000u);
            int limit = pixelCount - 3;
            for (; i < limit; i += 4)
            {
                Vector128.Store(Vector128.BitwiseOr(Vector128.Load(src + i), alphaMask), dst + i);
            }
        }
        for (; i < pixelCount; i++)
        {
            dst[i] = src[i] | 0xFF000000u;
        }
    }

    private unsafe bool TryCaptureDesktopBitBlt(int screenX, int screenY, int width, int height, byte[] destBgra)
    {
        nint dc = GetDC(IntPtr.Zero);
        if (dc == IntPtr.Zero) return false;
        try
        {
            if (_bitBltMemDc == IntPtr.Zero || _bitBltDib == IntPtr.Zero || _bitBltBits == IntPtr.Zero || _bitBltW != width || _bitBltH != height)
            {
                ReleaseBitBltCache();
                nint memDc = CreateCompatibleDC(dc);
                if (memDc == IntPtr.Zero) return false;
                var bmi = new BITMAPINFO
                {
                    bmiHeader = new BITMAPINFOHEADER
                    {
                        biSize = (uint)Marshal.SizeOf<BITMAPINFOHEADER>(),
                        biWidth = width,
                        biHeight = -height,
                        biPlanes = 1,
                        biBitCount = 32,
                        biCompression = 0u
                    }
                };
                nint dib = CreateDIBSection(memDc, ref bmi, 0u, out nint ppvBits, IntPtr.Zero, 0u);
                if (dib == IntPtr.Zero || ppvBits == IntPtr.Zero)
                {
                    DeleteDC(memDc);
                    return false;
                }
                _bitBltOldObj = SelectObject(memDc, dib);
                _bitBltMemDc = memDc;
                _bitBltDib = dib;
                _bitBltBits = ppvBits;
                _bitBltW = width;
                _bitBltH = height;
            }
            if (!BitBlt(_bitBltMemDc, 0, 0, width, height, dc, screenX, screenY, SRCCOPY))
            {
                ReleaseBitBltCache();
                return false;
            }
            int pixelCount = width * height;
            if (destBgra.Length < pixelCount * 4) return false;
            fixed (byte* dstPtr = destBgra)
            {
                CopyPixelsOpaqueSimd((uint*)_bitBltBits, (uint*)dstPtr, pixelCount);
            }
            return true;
        }
        finally
        {
            ReleaseDC(IntPtr.Zero, dc);
        }
    }

    private bool TryCaptureWallpaperStrip(int screenX, int screenY, int width, int height, byte[] destBgra)
    {
        EnsureWallpaperLoaded(LiquidGlassClock.ElapsedSeconds);
        using var bmp = new SKBitmap(new SKImageInfo(width, height, SKColorType.Bgra8888, SKAlphaType.Premul));
        using (var canvas = new SKCanvas(bmp))
        {
            int sw = Math.Max(1, GetSystemMetrics(SM_CXSCREEN));
            int sh = Math.Max(1, GetSystemMetrics(SM_CYSCREEN));
            lock (_wallpaperLock)
            {
                if (_wallpaperBitmap != null)
                {
                    float scale = Math.Max((float)sw / _wallpaperBitmap.Width, (float)sh / _wallpaperBitmap.Height);
                    float dw = _wallpaperBitmap.Width * scale;
                    float dh = _wallpaperBitmap.Height * scale;
                    float ox = (sw - dw) * 0.5f - screenX;
                    float oy = (sh - dh) * 0.5f - screenY;
                    using var p = new SKPaint { FilterQuality = SKFilterQuality.Low, IsAntialias = false };
                    canvas.DrawBitmap(_wallpaperBitmap, new SKRect(ox, oy, ox + dw, oy + dh), p);
                }
                else
                {
                    canvas.Clear(LiquidGlassConfig.IsDarkTheme ? new SKColor(12, 18, 42) : new SKColor(225, 235, 250));
                }
            }
        }
        nint pixels = bmp.GetPixels();
        if (pixels == IntPtr.Zero) return false;
        Marshal.Copy(pixels, destBgra, 0, width * height * 4);
        return true;
    }

    private void EnsureWallpaperLoaded(double now)
    {
        lock (_wallpaperLock)
        {
            if (_wallpaperBitmap != null && now - _lastWallpaperCheckTime < 15.0) return;
            _lastWallpaperCheckTime = now;
            try
            {
                var sb = new StringBuilder(520);
                string? path = null;
                if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, (uint)sb.Capacity, sb, 0u))
                {
                    string candidate = sb.ToString().TrimEnd('\0');
                    if (!string.IsNullOrWhiteSpace(candidate) && File.Exists(candidate))
                    {
                        path = candidate;
                    }
                }
                if (path == null)
                {
                    string transcoded = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
                        "Microsoft", "Windows", "Themes", "TranscodedWallpaper");
                    if (File.Exists(transcoded)) path = transcoded;
                }
                if (path == null || (string.Equals(path, _lastWallpaperPath, StringComparison.OrdinalIgnoreCase) && _wallpaperBitmap != null))
                {
                    return;
                }
                using var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
                using var decoded = SKBitmap.Decode(fs);
                if (decoded == null) return;
                if (decoded.Width > 1920)
                {
                    float s = 1920f / decoded.Width;
                    var info = new SKImageInfo(1920, Math.Max(1, (int)(decoded.Height * s)), SKColorType.Bgra8888, SKAlphaType.Premul);
                    var resized = decoded.Resize(info, SKFilterQuality.Medium);
                    if (resized != null)
                    {
                        _wallpaperBitmap?.Dispose();
                        _wallpaperBitmap = resized;
                        _lastWallpaperPath = path;
                        return;
                    }
                }
                _wallpaperBitmap?.Dispose();
                _wallpaperBitmap = decoded.Copy();
                _lastWallpaperPath = path;
            }
            catch
            {
            }
        }
    }

    private static string GetWindowClassName(nint hwnd)
    {
        var sb = new StringBuilder(128);
        return GetClassNameW(hwnd, sb, sb.Capacity) <= 0 ? string.Empty : sb.ToString();
    }

    public void Dispose()
    {
        _disposed = true;
        _wakeEvent.Set();
        Thread? worker;
        lock (_reqLock) worker = _workerThread;
        if (worker != null && worker != Thread.CurrentThread && worker.IsAlive)
        {
            try { worker.Join(400); } catch { }
        }
        lock (_wallpaperLock)
        {
            _wallpaperBitmap?.Dispose();
            _wallpaperBitmap = null;
        }
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern bool SystemParametersInfoW(uint uiAction, uint uiParam, StringBuilder pvParam, uint fWinIni);
    [DllImport("user32.dll")] private static extern int GetSystemMetrics(int nIndex);
    [DllImport("user32.dll")] private static extern nint GetDC(nint hWnd);
    [DllImport("user32.dll")] private static extern int ReleaseDC(nint hWnd, nint hDC);
    [DllImport("user32.dll")] private static extern bool IsWindow(nint hWnd);
    [DllImport("user32.dll")] private static extern nint GetForegroundWindow();
    [DllImport("user32.dll")] private static extern bool GetWindowRect(nint hWnd, out RECT lpRect);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(nint hWnd, out uint lpdwProcessId);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetClassNameW(nint hWnd, StringBuilder lpClassName, int nMaxCount);
    [DllImport("user32.dll")] private static extern bool SetWindowDisplayAffinity(nint hWnd, uint dwAffinity);
    [DllImport("user32.dll")] private static extern bool GetWindowDisplayAffinity(nint hWnd, out uint pdwAffinity);
    [DllImport("gdi32.dll")] private static extern nint CreateCompatibleDC(nint hdc);
    [DllImport("gdi32.dll")] private static extern bool DeleteDC(nint hdc);
    [DllImport("gdi32.dll")] private static extern nint SelectObject(nint hdc, nint hgdiobj);
    [DllImport("gdi32.dll")] private static extern bool DeleteObject(nint hObject);
    [DllImport("winmm.dll")] private static extern uint timeBeginPeriod(uint uPeriod);
    [DllImport("winmm.dll")] private static extern uint timeEndPeriod(uint uPeriod);
    [DllImport("gdi32.dll")] private static extern nint CreateDIBSection(nint hdc, ref BITMAPINFO pbmi, uint usage, out nint ppvBits, nint hSection, uint offset);
    [DllImport("gdi32.dll")] private static extern bool BitBlt(nint hdcDest, int xDest, int yDest, int width, int height, nint hdcSrc, int xSrc, int ySrc, uint rop);
}
