#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <string>
#include <vector>
#include <functional>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "config.h"
#include "metrics.h"
#include "hardware_info.h"

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

// Modern Dark-Glass Direct2D Dashboard Window (Per-Monitor DPI Aware, 1:1 Hit-Testing, Resizable & Scrollable)
class DashboardWindow {
public:
    using OnChangedCb = std::function<void(bool shapeChanged)>;
    using OnExitCb = std::function<void()>;

    void Show(HINSTANCE hInst, AppConfig* cfg, SystemMetrics* metrics, OnChangedCb onChanged, OnExitCb onExit) {
        cfg_ = cfg;
        metrics_ = metrics;
        onChanged_ = onChanged;
        onExit_ = onExit;
        hw_ = WindowsHardwareInventory::Collect();

        if (hwnd_ && IsWindow(hwnd_)) {
            ShowWindow(hwnd_, SW_SHOW);
            if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
            SetForegroundWindow(hwnd_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }

        static bool reg = false;
        if (!reg) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.style = CS_HREDRAW | CS_VREDRAW;
            wc.lpfnWndProc = WndProc;
            wc.hInstance = hInst;
            wc.hIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR);
            wc.hIconSm = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = L"LiquidGlassDashboardWnd";
            RegisterClassExW(&wc);
            reg = true;
        }

        // Determine monitor work area & DPI at cursor so window opens at exact right physical size
        POINT pt{};
        GetCursorPos(&pt);
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(mon, &mi);
        RECT wa = mi.rcWork;

        UINT initDpi = QuerySystemOrMonitorDpi(mon);
        dpi_ = (float)initDpi;
        dpiScale_ = std::max(1.0f, dpi_ / 96.0f);

        // Target logical client size: 940 x 660 DIPs
        DWORD style = WS_OVERLAPPEDWINDOW;
        RECT rcClient = { 0, 0, (LONG)std::round(940.0f * dpiScale_), (LONG)std::round(660.0f * dpiScale_) };
        AdjustWindowRectForDpiCompat(&rcClient, style, 0, initDpi);
        int w = rcClient.right - rcClient.left;
        int h = rcClient.bottom - rcClient.top;

        // Clamp to 92% of monitor work area so it never clips off-screen on high-DPI laptops
        int maxW = (int)((wa.right - wa.left) * 0.92f);
        int maxH = (int)((wa.bottom - wa.top) * 0.92f);
        if (w > maxW) w = maxW;
        if (h > maxH) h = maxH;

        int sx = wa.left + ((wa.right - wa.left) - w) / 2;
        int sy = wa.top + ((wa.bottom - wa.top) - h) / 2;

        hwnd_ = CreateWindowExW(
            0, L"LiquidGlassDashboardWnd", L"iLyk LiquidGlass Monitor — 硬件中心与悬浮定制",
            style, sx, sy, w, h, nullptr, nullptr, hInst, this
        );

        // Refresh exact window DPI after creation
        UpdateDpiFromWindow();

        // Enable Windows 10/11 immersive dark title bar
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof(dark));

        ShowWindow(hwnd_, SW_SHOW);
        UpdateWindow(hwnd_);
        SetForegroundWindow(hwnd_);
        SetFocus(hwnd_);
    }

    void Hide() {
        if (hwnd_ && IsWindow(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
    }

    void CloseDestroy() {
        if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }

    bool IsVisible() const {
        return hwnd_ && IsWindow(hwnd_) && IsWindowVisible(hwnd_);
    }

    void TickRefresh() {
        if (IsVisible()) {
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }

private:
    struct HitBox {
        D2D1_RECT_F rect; // Always in DIPs
        int actionId;
        int param;
        bool inContentArea;
    };

    struct SliderBox {
        D2D1_RECT_F track; // Always in DIPs
        int sliderId; // 1=scale, 2=trans, 3=refract
    };

    enum ActionId {
        ACT_TAB = 1,
        ACT_COPY_HW,
        ACT_REFRESH_HW,
        ACT_SET_SHAPE,
        ACT_SET_THEME,
        ACT_TOGGLE_OUTLINE,
        ACT_TOGGLE_OVERLAY,
        ACT_TOGGLE_TOPMOST,
        ACT_TOGGLE_AUTOHIDE,
        ACT_TOGGLE_CLOSE_TRAY,
        ACT_TOGGLE_AUTOSTART,
        ACT_TOGGLE_CLAMP,
        ACT_TOGGLE_LOCK,
        ACT_TOGGLE_CLICK_SHAPE,
        ACT_TOGGLE_START_DASH,
        ACT_TOGGLE_PRANK_JUMP,
        ACT_TOGGLE_PRANK_MEGA,
        ACT_TOGGLE_PRANK_CARD,
        ACT_TOGGLE_PRANK_EXIT,
        ACT_TOGGLE_MOD,
        ACT_ADD_CUSTOM,
        ACT_DEL_CUSTOM,
        ACT_OPEN_WEBSITE,
        ACT_OPEN_GITHUB,
        ACT_EXIT_APP
    };

    HWND hwnd_ = nullptr;
    AppConfig* cfg_ = nullptr;
    SystemMetrics* metrics_ = nullptr;
    OnChangedCb onChanged_;
    OnExitCb onExit_;
    WindowsHardwareInventory hw_;

    float dpi_ = 96.0f;
    float dpiScale_ = 1.0f;
    float lastSideW_ = 196.0f;
    float lastViewH_ = 640.0f;

    ID2D1Factory* d2dFactory_ = nullptr;
    ID2D1HwndRenderTarget* rt_ = nullptr;
    IDWriteFactory* dwrite_ = nullptr;
    IDWriteTextFormat* fH1_ = nullptr;
    IDWriteTextFormat* fH2_ = nullptr;
    IDWriteTextFormat* fBody_ = nullptr;
    IDWriteTextFormat* fBold_ = nullptr;
    IDWriteTextFormat* fSmall_ = nullptr;
    IDWriteTextFormat* fCenter_ = nullptr;

    // Native child edits for Custom Module tab (only shown on Tab 2)
    HWND hEditName_ = nullptr;
    HWND hEditUnit_ = nullptr;
    HWND hEditCmd_ = nullptr;
    HFONT uiFont_ = nullptr;
    HBRUSH editBgBrush_ = nullptr;
    RECT lastEditNameRc_{};
    RECT lastEditUnitRc_{};
    RECT lastEditCmdRc_{};

    int activeTab_ = 0; // 0=硬件总览, 1=悬浮定制, 2=监控与自定义
    float scrollY_ = 0.0f;
    float maxScroll_ = 0.0f;
    int draggingSlider_ = 0;
    bool draggingScrollbar_ = false;
    float sbDragStartY_ = 0.0f;
    float sbDragStartScroll_ = 0.0f;
    D2D1_RECT_F sbTrackRect_{};
    D2D1_RECT_F sbThumbRect_{};
    bool hoverInteractive_ = false;
    std::wstring toastMsg_;
    ULONGLONG toastUntil_ = 0;

    std::vector<HitBox> hits_;
    std::vector<SliderBox> sliders_;

    template<typename T>
    static void SafeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

    static UINT QuerySystemOrMonitorDpi(HMONITOR mon) {
        HMODULE shcore = LoadLibraryW(L"shcore.dll");
        if (shcore) {
            using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
            auto fn = (GetDpiForMonitorFn)GetProcAddress(shcore, "GetDpiForMonitor");
            UINT dx = 96, dy = 96;
            if (fn && SUCCEEDED(fn(mon, 0 /*MDT_EFFECTIVE_DPI*/, &dx, &dy)) && dx >= 96) {
                FreeLibrary(shcore);
                return dx;
            }
            FreeLibrary(shcore);
        }
        HDC dc = GetDC(nullptr);
        UINT d = dc ? (UINT)GetDeviceCaps(dc, LOGPIXELSX) : 96;
        if (dc) ReleaseDC(nullptr, dc);
        return std::max<UINT>(96, d);
    }

    static void AdjustWindowRectForDpiCompat(RECT* rc, DWORD style, DWORD exStyle, UINT dpi) {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        using AdjustFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
        auto fn = (AdjustFn)GetProcAddress(u32, "AdjustWindowRectExForDpi");
        if (fn) {
            fn(rc, style, FALSE, exStyle, dpi);
        } else {
            AdjustWindowRectEx(rc, style, FALSE, exStyle);
        }
    }

    void UpdateDpiFromWindow() {
        if (!hwnd_) return;
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        auto fn = (GetDpiForWindowFn)GetProcAddress(u32, "GetDpiForWindow");
        UINT d = fn ? fn(hwnd_) : 96;
        if (d < 96) d = 96;
        dpi_ = (float)d;
        dpiScale_ = dpi_ / 96.0f;
        if (rt_) {
            rt_->SetDpi(dpi_, dpi_);
        }
        RebuildEditFont();
    }

    void RebuildEditFont() {
        if (uiFont_) { DeleteObject(uiFont_); uiFont_ = nullptr; }
        int pxH = -(int)std::round(13.5f * dpiScale_);
        uiFont_ = CreateFontW(pxH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        if (hEditName_) SendMessageW(hEditName_, WM_SETFONT, (WPARAM)uiFont_, TRUE);
        if (hEditUnit_) SendMessageW(hEditUnit_, WM_SETFONT, (WPARAM)uiFont_, TRUE);
        if (hEditCmd_)  SendMessageW(hEditCmd_,  WM_SETFONT, (WPARAM)uiFont_, TRUE);
    }

    void InitGraphics() {
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFactory_);
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&dwrite_);

        auto mk = [&](float sz, DWRITE_FONT_WEIGHT w, IDWriteTextFormat** out, DWRITE_TEXT_ALIGNMENT al = DWRITE_TEXT_ALIGNMENT_LEADING) {
            dwrite_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, w, DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, sz, L"zh-CN", out);
            if (*out) {
                (*out)->SetTextAlignment(al);
                (*out)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                (*out)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            }
        };
        mk(19.0f, DWRITE_FONT_WEIGHT_BOLD, &fH1_);
        mk(14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fH2_);
        mk(12.5f, DWRITE_FONT_WEIGHT_NORMAL, &fBody_);
        mk(13.0f, DWRITE_FONT_WEIGHT_BOLD, &fBold_);
        mk(11.0f, DWRITE_FONT_WEIGHT_NORMAL, &fSmall_);
        mk(12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fCenter_, DWRITE_TEXT_ALIGNMENT_CENTER);

        editBgBrush_ = CreateSolidBrush(RGB(18, 25, 42));
        hEditName_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 100, 22, hwnd_, nullptr, nullptr, nullptr);
        hEditUnit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 70, 22, hwnd_, nullptr, nullptr, nullptr);
        hEditCmd_  = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 300, 22, hwnd_, nullptr, nullptr, nullptr);
        RebuildEditFont();
        SendMessageW(hEditName_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(4, 4));
        SendMessageW(hEditUnit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(4, 4));
        SendMessageW(hEditCmd_,  EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(4, 4));
        SendMessageW(hEditName_, EM_SETCUEBANNER, FALSE, (LPARAM)L"名称 如: 显卡温度");
        SendMessageW(hEditUnit_, EM_SETCUEBANNER, FALSE, (LPARAM)L"单位 如: °C");
        SendMessageW(hEditCmd_,  EM_SETCUEBANNER, FALSE, (LPARAM)L"CMD/PowerShell 命令 如: nvidia-smi --query-gpu=temperature.gpu --format=csv,noheader");
        UpdateChildEditsVisibility();
    }

    void EnsureRT() {
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        UINT pw = std::max<UINT>(1, (UINT)(rc.right - rc.left));
        UINT ph = std::max<UINT>(1, (UINT)(rc.bottom - rc.top));
        if (rt_) {
            D2D1_SIZE_U cur = rt_->GetPixelSize();
            if (cur.width != pw || cur.height != ph) {
                rt_->Resize(D2D1::SizeU(pw, ph));
            }
            return;
        }
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_PREMULTIPLIED),
            dpi_, dpi_
        );
        d2dFactory_->CreateHwndRenderTarget(
            props,
            D2D1::HwndRenderTargetProperties(hwnd_, D2D1::SizeU(pw, ph)),
            &rt_
        );
        if (rt_) {
            rt_->SetDpi(dpi_, dpi_);
            rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        }
    }

    void UpdateChildEditsVisibility() {
        int show = (activeTab_ == 2) ? SW_SHOW : SW_HIDE;
        if (hEditName_) ShowWindow(hEditName_, show);
        if (hEditUnit_) ShowWindow(hEditUnit_, show);
        if (hEditCmd_)  ShowWindow(hEditCmd_, show);
    }

    void PlaceEditDip(HWND hEdit, RECT& lastRc, float dipX, float dipY, float dipW, float dipH, float viewH) {
        if (!hEdit) return;
        bool visible = (activeTab_ == 2) && (dipY + dipH > 8.0f) && (dipY < viewH - 8.0f);
        if (!visible) {
            if (IsWindowVisible(hEdit)) ShowWindow(hEdit, SW_HIDE);
            return;
        }
        int px = (int)std::round(dipX * dpiScale_);
        int py = (int)std::round(dipY * dpiScale_);
        int pw = std::max(20, (int)std::round(dipW * dpiScale_));
        int ph = std::max(20, (int)std::round(dipH * dpiScale_));
        RECT nr = { px, py, px + pw, py + ph };
        if (nr.left != lastRc.left || nr.top != lastRc.top || nr.right != lastRc.right || nr.bottom != lastRc.bottom) {
            MoveWindow(hEdit, px, py, pw, ph, TRUE);
            lastRc = nr;
        }
        if (!IsWindowVisible(hEdit)) ShowWindow(hEdit, SW_SHOW);
    }

    void ShowToast(const std::wstring& msg) {
        toastMsg_ = msg;
        toastUntil_ = GetTickCount64() + 2400;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void DrawCard(float x, float y, float w, float h, D2D1_COLOR_F bg, D2D1_COLOR_F border, float r = 14.0f) {
        ID2D1SolidColorBrush* bBg = nullptr;
        ID2D1SolidColorBrush* bBd = nullptr;
        rt_->CreateSolidColorBrush(bg, &bBg);
        rt_->CreateSolidColorBrush(border, &bBd);
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), r, r);
        rt_->FillRoundedRectangle(rr, bBg);
        rt_->DrawRoundedRectangle(rr, bBd, 1.0f);
        bBg->Release();
        bBd->Release();
    }

    void DrawToggleRow(float x, float y, float w, const std::wstring& title, const std::wstring& sub, bool val, int actId, int param = 0) {
        ID2D1SolidColorBrush* bWhite = nullptr;
        ID2D1SolidColorBrush* bMuted = nullptr;
        rt_->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.97f, 1.0f), &bWhite);
        rt_->CreateSolidColorBrush(D2D1::ColorF(0.60f, 0.66f, 0.78f), &bMuted);

        rt_->DrawTextW(title.c_str(), (UINT32)title.size(), fBold_, D2D1::RectF(x, y, x + w - 60, y + 20), bWhite);
        if (!sub.empty()) {
            rt_->DrawTextW(sub.c_str(), (UINT32)sub.size(), fSmall_, D2D1::RectF(x, y + 19, x + w - 60, y + 36), bMuted);
        }

        // Pill switch
        float sx = x + w - 46, sy = y + 7, sw = 44, sh = 24;
        ID2D1SolidColorBrush* bPill = nullptr;
        rt_->CreateSolidColorBrush(val ? D2D1::ColorF(0.22f, 0.62f, 1.0f) : D2D1::ColorF(0.22f, 0.25f, 0.33f), &bPill);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(sx, sy, sx + sw, sy + sh), 12, 12), bPill);
        bPill->Release();

        float knobX = val ? (sx + sw - 12) : (sx + 12);
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, sy + 12), 9.0f, 9.0f), bWhite);

        hits_.push_back({ D2D1::RectF(x, y, x + w, y + 38), actId, param, true });

        bWhite->Release();
        bMuted->Release();
    }

    void DrawSliderRow(float x, float y, float w, const std::wstring& title, const std::wstring& valStr, float norm, int sliderId) {
        ID2D1SolidColorBrush* bWhite = nullptr;
        ID2D1SolidColorBrush* bAcc = nullptr;
        ID2D1SolidColorBrush* bTrack = nullptr;
        rt_->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.97f, 1.0f), &bWhite);
        rt_->CreateSolidColorBrush(D2D1::ColorF(0.26f, 0.68f, 1.0f), &bAcc);
        rt_->CreateSolidColorBrush(D2D1::ColorF(0.20f, 0.24f, 0.34f), &bTrack);

        rt_->DrawTextW(title.c_str(), (UINT32)title.size(), fBold_, D2D1::RectF(x, y, x + 160, y + 20), bWhite);
        IDWriteTextFormat* fRight = fBold_;
        fRight->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        rt_->DrawTextW(valStr.c_str(), (UINT32)valStr.size(), fRight, D2D1::RectF(x + w - 90, y, x + w, y + 20), bAcc);
        fRight->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        float ty = y + 28.0f;
        D2D1_RECT_F tr = D2D1::RectF(x, ty, x + w, ty + 6.0f);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(tr, 3.0f, 3.0f), bTrack);
        float fillW = w * std::clamp(norm, 0.0f, 1.0f);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, ty, x + fillW, ty + 6.0f), 3.0f, 3.0f), bAcc);
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + fillW, ty + 3.0f), 7.5f, 7.5f), bWhite);

        sliders_.push_back({ D2D1::RectF(x - 6, ty - 12, x + w + 6, ty + 18), sliderId });

        bWhite->Release(); bAcc->Release(); bTrack->Release();
    }

    void Paint() {
        EnsureRT();
        if (!rt_ || !cfg_) return;

        hits_.clear();
        sliders_.clear();

        // CRITICAL: Always use Direct2D DIP size (never raw physical GetClientRect)!
        D2D1_SIZE_F sz = rt_->GetSize();
        float W = sz.width;
        float H = sz.height;
        lastViewH_ = H;

        rt_->BeginDraw();
        rt_->Clear(D2D1::ColorF(0.06f, 0.075f, 0.115f));

        ID2D1SolidColorBrush* bSide = nullptr;
        ID2D1SolidColorBrush* bWhite = nullptr;
        ID2D1SolidColorBrush* bMuted = nullptr;
        ID2D1SolidColorBrush* bAcc = nullptr;
        ID2D1SolidColorBrush* bDiv = nullptr;
        rt_->CreateSolidColorBrush(D2D1::ColorF(0.085f, 0.10f, 0.155f), &bSide);
        rt_->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.97f, 1.0f), &bWhite);
        rt_->CreateSolidColorBrush(D2D1::ColorF(0.58f, 0.65f, 0.78f), &bMuted);
        rt_->CreateSolidColorBrush(D2D1::ColorF(0.24f, 0.66f, 1.0f), &bAcc);
        rt_->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.09f), &bDiv);

        // Left Sidebar
        float sideW = std::clamp(W * 0.22f, 176.0f, 206.0f);
        lastSideW_ = sideW;
        rt_->FillRectangle(D2D1::RectF(0, 0, sideW, H), bSide);
        rt_->DrawLine(D2D1::Point2F(sideW, 0), D2D1::Point2F(sideW, H), bDiv, 1.0f);

        // Brand header
        rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(16, 18, 48, 50), 10, 10), bAcc);
        rt_->DrawTextW(L"LG", 2, fCenter_, D2D1::RectF(16, 18, 48, 50), bWhite);
        rt_->DrawTextW(L"LiquidGlass", 11, fH2_, D2D1::RectF(56, 16, sideW - 10, 36), bWhite);
        rt_->DrawTextW(L"Windows 监控中心", 12, fSmall_, D2D1::RectF(56, 34, sideW - 10, 52), bMuted);

        const wchar_t* tabNames[3] = { L"电脑硬件总览", L"悬浮窗定制", L"监控与自定义" };
        for (int i = 0; i < 3; ++i) {
            float ty = 78.0f + i * 46.0f;
            D2D1_RECT_F tr = D2D1::RectF(12, ty, sideW - 12, ty + 38);
            if (activeTab_ == i) {
                DrawCard(12, ty, sideW - 24, 38, D2D1::ColorF(0.22f, 0.56f, 1.0f, 0.22f), D2D1::ColorF(0.32f, 0.72f, 1.0f, 0.55f), 10.0f);
            }
            rt_->DrawTextW(tabNames[i], (UINT32)wcslen(tabNames[i]), fBold_,
                D2D1::RectF(26, ty, sideW - 16, ty + 38), activeTab_ == i ? bWhite : bMuted);
            hits_.push_back({ tr, ACT_TAB, i, false });
        }

        // Personal website & GitHub links above exit button
        D2D1_RECT_F webRect = D2D1::RectF(12, H - 126, sideW - 12, H - 96);
        DrawCard(12, H - 126, sideW - 24, 30, D2D1::ColorF(0.20f, 0.54f, 1.0f, 0.14f), D2D1::ColorF(0.32f, 0.72f, 1.0f, 0.35f), 8.0f);
        rt_->DrawTextW(L"www.iLyk.top", 12, fCenter_, webRect, bAcc);
        hits_.push_back({ webRect, ACT_OPEN_WEBSITE, 0, false });

        D2D1_RECT_F ghRect = D2D1::RectF(12, H - 90, sideW - 12, H - 60);
        DrawCard(12, H - 90, sideW - 24, 30, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.06f), D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.16f), 8.0f);
        rt_->DrawTextW(L"GitHub · iLyktop", 16, fCenter_, ghRect, bMuted);
        hits_.push_back({ ghRect, ACT_OPEN_GITHUB, 0, false });

        // Bottom sidebar exit button
        D2D1_RECT_F exitRect = D2D1::RectF(12, H - 52, sideW - 12, H - 16);
        DrawCard(12, H - 52, sideW - 24, 36, D2D1::ColorF(0.90f, 0.26f, 0.34f, 0.16f), D2D1::ColorF(0.95f, 0.35f, 0.42f, 0.45f), 10.0f);
        rt_->DrawTextW(L"退出程序", 4, fCenter_, exitRect, bWhite);
        hits_.push_back({ exitRect, ACT_EXIT_APP, 0, false });

        // Content area (clipped & scrollable for all tabs)
        float cx = sideW + 22.0f;
        float cw = std::max(320.0f, W - sideW - 48.0f);
        MetricsSnapshot snap = metrics_ ? metrics_->GetSnapshot() : MetricsSnapshot{};

        rt_->PushAxisAlignedClip(D2D1::RectF(sideW + 2, 0, W, H), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

        float contentStartY = 18.0f - scrollY_;
        float contentEndY = contentStartY;
        if (activeTab_ == 0) {
            contentEndY = PaintHardwareTab(cx, contentStartY, cw, snap, bWhite, bMuted, bAcc);
        } else if (activeTab_ == 1) {
            contentEndY = PaintCustomizeTab(cx, contentStartY, cw, bWhite, bMuted, bAcc);
        } else {
            contentEndY = PaintModulesTab(cx, contentStartY, cw, H, bWhite, bMuted, bAcc);
        }

        float totalContentH = (contentEndY - contentStartY) + 32.0f;
        maxScroll_ = std::max(0.0f, totalContentH - H);
        scrollY_ = std::clamp(scrollY_, 0.0f, maxScroll_);

        // Interactive vertical scrollbar thumb if scrollable
        if (maxScroll_ > 1.0f) {
            float barTrackH = H - 20.0f;
            float thumbH = std::max(40.0f, barTrackH * (H / std::max(H, totalContentH)));
            float thumbY = 10.0f + (barTrackH - thumbH) * (scrollY_ / maxScroll_);
            sbTrackRect_ = D2D1::RectF(W - 14.0f, 10.0f, W - 2.0f, H - 10.0f);
            sbThumbRect_ = D2D1::RectF(W - 12.0f, thumbY, W - 4.0f, thumbY + thumbH);
            ID2D1SolidColorBrush* bScroll = nullptr;
            rt_->CreateSolidColorBrush(D2D1::ColorF(0.75f, 0.85f, 1.0f, draggingScrollbar_ ? 0.58f : 0.30f), &bScroll);
            rt_->FillRoundedRectangle(D2D1::RoundedRect(sbThumbRect_, 4.0f, 4.0f), bScroll);
            bScroll->Release();
        } else {
            sbTrackRect_ = D2D1::RectF(0, 0, 0, 0);
            sbThumbRect_ = D2D1::RectF(0, 0, 0, 0);
        }

        rt_->PopAxisAlignedClip();

        // Toast notification
        if (GetTickCount64() < toastUntil_ && !toastMsg_.empty()) {
            float tw = 240.0f, th = 34.0f;
            float tx = sideW + (W - sideW - tw) * 0.5f;
            float ty = H - 52.0f;
            DrawCard(tx, ty, tw, th, D2D1::ColorF(0.12f, 0.72f, 0.52f, 0.94f), D2D1::ColorF(0.4f, 1.0f, 0.78f, 0.8f), 17.0f);
            rt_->DrawTextW(toastMsg_.c_str(), (UINT32)toastMsg_.size(), fCenter_, D2D1::RectF(tx, ty, tx + tw, ty + th), bWhite);
        }

        bSide->Release(); bWhite->Release(); bMuted->Release(); bAcc->Release(); bDiv->Release();

        HRESULT hr = rt_->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) SafeRelease(rt_);
    }

    float PaintHardwareTab(float x, float y, float w, const MetricsSnapshot& snap,
                           ID2D1SolidColorBrush* bWhite, ID2D1SolidColorBrush* bMuted, ID2D1SolidColorBrush* bAcc) {
        // Header + Copy/Refresh buttons (clip title so it never overlaps buttons)
        rt_->DrawTextW(L"电脑硬件信息总览", 8, fH1_, D2D1::RectF(x, y, x + std::max(100.0f, w - 216.0f), y + 32), bWhite, D2D1_DRAW_TEXT_OPTIONS_CLIP);

        D2D1_RECT_F btnCopy = D2D1::RectF(x + w - 208, y + 2, x + w - 90, y + 30);
        DrawCard(btnCopy.left, btnCopy.top, 118, 28, D2D1::ColorF(0.22f, 0.58f, 1.0f, 0.24f), D2D1::ColorF(0.32f, 0.72f, 1.0f, 0.6f), 8.0f);
        rt_->DrawTextW(L"复制配置报告", 6, fCenter_, btnCopy, bWhite);
        hits_.push_back({ btnCopy, ACT_COPY_HW, 0, true });

        D2D1_RECT_F btnRef = D2D1::RectF(x + w - 80, y + 2, x + w, y + 30);
        DrawCard(btnRef.left, btnRef.top, 80, 28, D2D1::ColorF(1, 1, 1, 0.08f), D2D1::ColorF(1, 1, 1, 0.18f), 8.0f);
        rt_->DrawTextW(L"刷新", 2, fCenter_, btnRef, bWhite);
        hits_.push_back({ btnRef, ACT_REFRESH_HW, 0, true });

        y += 44.0f;

        // Live 4-KPI Grid (4 columns when wide, 2x2 grid when narrow)
        bool kpiFourCol = (w >= 560.0f);
        float kpiW = kpiFourCol ? ((w - 30.0f) / 4.0f) : ((w - 10.0f) / 2.0f);
        struct Kpi { std::wstring t, v, sub; D2D1_COLOR_F c; };
        wchar_t b1[32], b2[32], b3[32], b4[48];
        swprintf_s(b1, L"%.0f%%", snap.cpuPercent);
        swprintf_s(b2, L"%.0f%%", snap.gpuPercent);
        swprintf_s(b3, L"%.0f%%", snap.ramPercent);
        swprintf_s(b4, L"%.1f / %.0f GB", snap.ramUsedGB, snap.ramTotalGB);
        Kpi kpis[4] = {
            { L"CPU 实时负载", b1, std::to_wstring(hw_.cpuLogicalCores) + L" 线程", D2D1::ColorF(0.24f, 0.66f, 1.0f) },
            { L"GPU 实时负载", b2, hw_.gpus.empty() ? L"集成显卡" : L"DXGI 引擎", D2D1::ColorF(0.72f, 0.44f, 1.0f) },
            { L"内存占用", b3, b4, D2D1::ColorF(0.18f, 0.85f, 0.65f) },
            { L"下载网速", SystemMetrics::FormatSpeed(snap.netDownBps), L"↑ " + SystemMetrics::FormatSpeed(snap.netUpBps), D2D1::ColorF(0.15f, 0.82f, 0.98f) }
        };
        for (int i = 0; i < 4; ++i) {
            int col = kpiFourCol ? i : (i % 2);
            int row = kpiFourCol ? 0 : (i / 2);
            float kx = x + col * (kpiW + 10.0f);
            float ky = y + row * 86.0f;
            DrawCard(kx, ky, kpiW, 76, D2D1::ColorF(0.11f, 0.135f, 0.205f), D2D1::ColorF(1, 1, 1, 0.10f), 12.0f);
            ID2D1SolidColorBrush* bc = nullptr;
            rt_->CreateSolidColorBrush(kpis[i].c, &bc);
            rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(kx + 12, ky + 12, kx + 16, ky + 24), 2, 2), bc);
            rt_->DrawTextW(kpis[i].t.c_str(), (UINT32)kpis[i].t.size(), fSmall_, D2D1::RectF(kx + 22, ky + 9, kx + kpiW - 8, ky + 27), bMuted, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            rt_->DrawTextW(kpis[i].v.c_str(), (UINT32)kpis[i].v.size(), fH1_, D2D1::RectF(kx + 12, ky + 27, kx + kpiW - 8, ky + 53), bWhite, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            rt_->DrawTextW(kpis[i].sub.c_str(), (UINT32)kpis[i].sub.size(), fSmall_, D2D1::RectF(kx + 12, ky + 53, kx + kpiW - 8, ky + 71), bc, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            bc->Release();
        }
        y += kpiFourCol ? 90.0f : 176.0f;

        auto drawSection = [&](const std::wstring& title, const std::vector<std::pair<std::wstring, std::wstring>>& rows) {
            float h = 38.0f + rows.size() * 24.0f + 10.0f;
            DrawCard(x, y, w, h, D2D1::ColorF(0.105f, 0.125f, 0.19f), D2D1::ColorF(1, 1, 1, 0.09f), 14.0f);
            rt_->DrawTextW(title.c_str(), (UINT32)title.size(), fH2_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), bAcc);
            float ry = y + 36.0f;
            for (const auto& kv : rows) {
                rt_->DrawTextW(kv.first.c_str(), (UINT32)kv.first.size(), fSmall_, D2D1::RectF(x + 16, ry, x + 145, ry + 22), bMuted);
                rt_->DrawTextW(kv.second.c_str(), (UINT32)kv.second.size(), fBody_, D2D1::RectF(x + 150, ry, x + w - 16, ry + 22), bWhite);
                ry += 24.0f;
            }
            y += h + 12.0f;
        };

        // Core Hardware Section
        wchar_t ramBuf[64], cpuSub[128];
        swprintf_s(ramBuf, L"%.1f GB 物理内存", hw_.ramTotalGB);
        swprintf_s(cpuSub, L"%d 逻辑核心  |  基准 %d MHz  |  %ls", hw_.cpuLogicalCores, hw_.cpuBaseMhz, hw_.cpuArch.c_str());
        std::vector<std::pair<std::wstring, std::wstring>> coreRows = {
            { L"处理器 (CPU)", hw_.cpuName },
            { L"处理器规格", cpuSub },
            { L"系统内存 (RAM)", ramBuf },
            { L"主板 / 机型", (hw_.motherboardVendor + L" " + hw_.motherboardProduct) },
            { L"BIOS 版本", hw_.biosVersion + (hw_.biosDate.empty() ? L"" : L" (" + hw_.biosDate + L")") },
            { L"操作系统", hw_.osProductName + L" " + hw_.osBuild },
            { L"主机名 / 运行时长", hw_.computerName + L"  |  已开机 " + hw_.uptimeStr }
        };
        drawSection(L"核心平台与系统", coreRows);

        // GPU & Display Section
        std::vector<std::pair<std::wstring, std::wstring>> gpuRows;
        for (size_t i = 0; i < hw_.gpus.size(); ++i) {
            wchar_t gb[128];
            swprintf_s(gb, L"%ls  (独立显存 %.1f GB / 共享 %.1f GB)", hw_.gpus[i].name.c_str(), hw_.gpus[i].vramGB, hw_.gpus[i].sharedGB);
            gpuRows.push_back({ L"显卡 #" + std::to_wstring(i + 1), gb });
        }
        for (const auto& d : hw_.displays) {
            wchar_t db[64];
            swprintf_s(db, L"%d × %d  @ %d Hz", d.width, d.height, d.refreshHz);
            gpuRows.push_back({ d.name, db });
        }
        if (!gpuRows.empty()) drawSection(L"显卡与显示器", gpuRows);

        // Disks Section
        std::vector<std::pair<std::wstring, std::wstring>> diskRows;
        for (const auto& d : hw_.disks) {
            double used = d.totalGB - d.freeGB;
            double pct = d.totalGB > 0 ? (used / d.totalGB * 100.0) : 0.0;
            wchar_t db[128];
            swprintf_s(db, L"已用 %.1f GB / 共 %.1f GB (%.0f%%)  [%ls]", used, d.totalGB, pct, d.fs.c_str());
            diskRows.push_back({ d.root + (d.label.empty() ? L"" : L" " + d.label), db });
        }
        if (!diskRows.empty()) drawSection(L"存储分区", diskRows);

        // Network Section
        std::vector<std::pair<std::wstring, std::wstring>> netRows;
        for (const auto& n : hw_.nets) {
            wchar_t nb[128];
            swprintf_s(nb, L"IPv4: %ls  |  速率: %.0f Mbps", n.ipv4.c_str(), n.linkMbps);
            netRows.push_back({ n.name, nb });
        }
        if (!netRows.empty()) drawSection(L"活动网络适配器", netRows);

        return y;
    }

    float PaintCustomizeTab(float x, float y, float w,
                            ID2D1SolidColorBrush* bWhite, ID2D1SolidColorBrush* bMuted, ID2D1SolidColorBrush* bAcc) {
        (void)bMuted;
        rt_->DrawTextW(L"悬浮窗外观与性能定制", 10, fH1_, D2D1::RectF(x, y, x + std::min(w, 340.0f), y + 32), bWhite);
        y += 42.0f;

        // 1. Shape selector cards (5 shapes including VerticalCapsule — responsive 5-col or 3+2 wrap)
        const wchar_t* shapes[5] = { L"圆角卡片", L"横向胶囊", L"竖向胶囊", L"悬浮圆球", L"紧凑方砖" };
        const int shapeIds[5] = { 0, 1, 4, 2, 3 };
        bool compactShapes = (w < 560.0f);
        float shapeCardH = compactShapes ? 136.0f : 92.0f;
        DrawCard(x, y, w, shapeCardH, D2D1::ColorF(0.105f, 0.125f, 0.19f), D2D1::ColorF(1, 1, 1, 0.09f), 14.0f);
        rt_->DrawTextW(L"悬浮形态（推荐侧边用「竖向胶囊」）", 18, fH2_, D2D1::RectF(x + 16, y + 8, x + w - 16, y + 28), bAcc);
        if (!compactShapes) {
            float sw = (w - 32.0f - 32.0f) / 5.0f;
            for (int i = 0; i < 5; ++i) {
                float sx = x + 16.0f + i * (sw + 8.0f);
                bool sel = ((int)cfg_->shape == shapeIds[i]);
                DrawCard(sx, y + 36.0f, sw, 40.0f,
                    sel ? D2D1::ColorF(0.22f, 0.58f, 1.0f, 0.28f) : D2D1::ColorF(1, 1, 1, 0.05f),
                    sel ? D2D1::ColorF(0.35f, 0.78f, 1.0f, 0.85f) : D2D1::ColorF(1, 1, 1, 0.12f), 10.0f);
                rt_->DrawTextW(shapes[i], (UINT32)wcslen(shapes[i]), fCenter_, D2D1::RectF(sx, y + 36.0f, sx + sw, y + 76.0f), bWhite);
                hits_.push_back({ D2D1::RectF(sx, y + 36.0f, sx + sw, y + 76.0f), ACT_SET_SHAPE, shapeIds[i], true });
            }
        } else {
            float sw3 = (w - 32.0f - 16.0f) / 3.0f;
            float sw2 = (w - 32.0f - 8.0f) / 2.0f;
            for (int i = 0; i < 5; ++i) {
                int row = (i < 3) ? 0 : 1;
                int col = (i < 3) ? i : (i - 3);
                float cw = (i < 3) ? sw3 : sw2;
                float sx = x + 16.0f + col * (cw + 8.0f);
                float sy = y + 36.0f + row * 46.0f;
                bool sel = ((int)cfg_->shape == shapeIds[i]);
                DrawCard(sx, sy, cw, 38.0f,
                    sel ? D2D1::ColorF(0.22f, 0.58f, 1.0f, 0.28f) : D2D1::ColorF(1, 1, 1, 0.05f),
                    sel ? D2D1::ColorF(0.35f, 0.78f, 1.0f, 0.85f) : D2D1::ColorF(1, 1, 1, 0.12f), 10.0f);
                rt_->DrawTextW(shapes[i], (UINT32)wcslen(shapes[i]), fCenter_, D2D1::RectF(sx, sy, sx + cw, sy + 38.0f), bWhite);
                hits_.push_back({ D2D1::RectF(sx, sy, sx + cw, sy + 38.0f), ACT_SET_SHAPE, shapeIds[i], true });
            }
        }
        y += shapeCardH + 12.0f;

        // 2. Performance sliders card — PLACED HIGH SO USER SEES BOTH SLIDERS IMMEDIATELY!
        static constexpr int kFpsStops[8] = { 15, 30, 45, 60, 90, 120, 144, 0 }; // 0 = Vsync / follow screen (default)
        int fpsIdx = 7;
        for (int i = 0; i < 8; ++i) {
            if (kFpsStops[i] == cfg_->renderFps) { fpsIdx = i; break; }
        }
        wchar_t vFps[32], vSample[32];
        if (cfg_->renderFps <= 0) swprintf_s(vFps, L"跟随屏幕 (默认)");
        else swprintf_s(vFps, L"%d FPS", cfg_->renderFps);
        swprintf_s(vSample, L"%d ms", cfg_->sampleIntervalMs);

        DrawCard(x, y, w, 122.0f, D2D1::ColorF(0.09f, 0.145f, 0.24f), D2D1::ColorF(0.28f, 0.72f, 1.0f, 0.45f), 14.0f);
        rt_->DrawTextW(L"性能调节（刷新率与采样率）", 13, fH2_, D2D1::RectF(x + 16, y + 8, x + w - 16, y + 28), bAcc);
        DrawSliderRow(x + 16, y + 32, w - 32, L"悬浮窗渲染刷新率", vFps, (float)fpsIdx / 7.0f, 4);
        DrawSliderRow(x + 16, y + 74, w - 32, L"硬件数据采样间隔", vSample, (float)(cfg_->sampleIntervalMs - 200) / 2800.0f, 5);
        y += 134.0f;

        // 3. Visual sliders card (Scale + Font Scale + Transparency + Refraction)
        DrawCard(x, y, w, 180.0f, D2D1::ColorF(0.105f, 0.125f, 0.19f), D2D1::ColorF(1, 1, 1, 0.09f), 14.0f);
        wchar_t v1[32], vFont[32], v2[32], v3[32];
        swprintf_s(v1, L"%d%%", (int)std::round(cfg_->scale * 100));
        swprintf_s(vFont, L"%d%%", (int)std::round(cfg_->fontScale * 100));
        swprintf_s(v2, L"%d%%", (int)std::round(cfg_->transparency * 100));
        swprintf_s(v3, L"%.0f", cfg_->refraction);
        DrawSliderRow(x + 16, y + 10,  w - 32, L"悬浮窗整体大小", v1,    (cfg_->scale - 0.65f) / 1.35f, 1);
        DrawSliderRow(x + 16, y + 52,  w - 32, L"悬浮窗字体大小", vFont, (cfg_->fontScale - 0.70f) / 0.90f, 6);
        DrawSliderRow(x + 16, y + 94,  w - 32, L"液态玻璃通透度", v2,    cfg_->transparency, 2);
        DrawSliderRow(x + 16, y + 136, w - 32, L"边缘折射强度",   v3,    cfg_->refraction / 120.0f, 3);
        y += 192.0f;

        // 4. Theme & Text Outline card
        DrawCard(x, y, w, 130.0f, D2D1::ColorF(0.105f, 0.125f, 0.19f), D2D1::ColorF(1, 1, 1, 0.09f), 14.0f);
        rt_->DrawTextW(L"背景自适应与文字清晰度", 11, fH2_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 30), bAcc);
        const wchar_t* themes[3] = { L"自动自适应背景", L"浅色背景 (深黑字)", L"深色背景 (亮白字)" };
        float tw = (w - 32 - 16) / 3.0f;
        for (int i = 0; i < 3; ++i) {
            float tx = x + 16 + i * (tw + 8);
            bool sel = ((int)cfg_->themeMode == i);
            DrawCard(tx, y + 36, tw, 36,
                sel ? D2D1::ColorF(0.22f, 0.58f, 1.0f, 0.28f) : D2D1::ColorF(1, 1, 1, 0.05f),
                sel ? D2D1::ColorF(0.35f, 0.78f, 1.0f, 0.85f) : D2D1::ColorF(1, 1, 1, 0.12f), 9.0f);
            rt_->DrawTextW(themes[i], (UINT32)wcslen(themes[i]), fCenter_, D2D1::RectF(tx, y + 36, tx + tw, y + 72), bWhite);
            hits_.push_back({ D2D1::RectF(tx, y + 36, tx + tw, y + 72), ACT_SET_THEME, i, true });
        }
        DrawToggleRow(x + 16, y + 80, w - 32,
            L"文字反色描边（黑字包白边 / 白字包黑边）",
            L"在纯黑、纯白或复杂壁纸/视频画面上始终保持极致清晰",
            cfg_->textOutline, ACT_TOGGLE_OUTLINE);
        y += 142.0f;

        // 5. Behavior toggles (responsive 2 columns or 1 column on narrow windows)
        bool twoCol = (w >= 540.0f);
        float behH = twoCol ? 216.0f : 380.0f;
        DrawCard(x, y, w, behH, D2D1::ColorF(0.105f, 0.125f, 0.19f), D2D1::ColorF(1, 1, 1, 0.09f), 14.0f);
        if (twoCol) {
            float halfW = (w - 48.0f) * 0.5f;
            DrawToggleRow(x + 16, y + 10, halfW, L"显示桌面悬浮窗", L"开关实时液态玻璃浮窗", cfg_->showOverlay, ACT_TOGGLE_OVERLAY);
            DrawToggleRow(x + 32 + halfW, y + 10, halfW, L"始终置顶", L"保持悬浮在普通窗口之上", cfg_->alwaysOnTop, ACT_TOGGLE_TOPMOST);
            DrawToggleRow(x + 16, y + 50, halfW, L"靠边自动隐藏", L"拖到屏幕边缘自动吸附缩进", cfg_->edgeAutoHide, ACT_TOGGLE_AUTOHIDE);
            DrawToggleRow(x + 32 + halfW, y + 50, halfW, L"关闭窗口隐藏到托盘", L"点击右上角 X 缩进任务栏托盘", cfg_->closeToTray, ACT_TOGGLE_CLOSE_TRAY);
            DrawToggleRow(x + 16, y + 90, halfW, L"开机自启动", L"登录 Windows 自动启动本程序", cfg_->autoStart, ACT_TOGGLE_AUTOSTART);
            DrawToggleRow(x + 32 + halfW, y + 90, halfW, L"禁止拖出屏幕边缘", L"只能贴边停靠，防止手滑拖进边缘", cfg_->clampToScreen, ACT_TOGGLE_CLAMP);
            DrawToggleRow(x + 16, y + 130, halfW, L"锁定悬浮窗位置", L"锁定后无法拖动，右键可随时解锁", cfg_->lockPosition, ACT_TOGGLE_LOCK);
            DrawToggleRow(x + 32 + halfW, y + 130, halfW, L"点击切换悬浮形态", L"每左键点击一次循环切换 5 种形态", cfg_->clickCycleShape, ACT_TOGGLE_CLICK_SHAPE);
            DrawToggleRow(x + 16, y + 170, halfW, L"启动时显示主界面", L"关闭后启动仅显示悬浮窗（托盘可打开）", cfg_->showDashboardOnStart, ACT_TOGGLE_START_DASH);
        } else {
            DrawToggleRow(x + 16, y + 10,  w - 32, L"显示桌面悬浮窗", L"开关实时液态玻璃浮窗", cfg_->showOverlay, ACT_TOGGLE_OVERLAY);
            DrawToggleRow(x + 16, y + 50,  w - 32, L"始终置顶", L"保持悬浮在普通窗口之上", cfg_->alwaysOnTop, ACT_TOGGLE_TOPMOST);
            DrawToggleRow(x + 16, y + 90,  w - 32, L"靠边自动隐藏", L"拖到屏幕边缘自动吸附缩进", cfg_->edgeAutoHide, ACT_TOGGLE_AUTOHIDE);
            DrawToggleRow(x + 16, y + 130, w - 32, L"关闭窗口隐藏到托盘", L"点击右上角 X 缩进任务栏托盘", cfg_->closeToTray, ACT_TOGGLE_CLOSE_TRAY);
            DrawToggleRow(x + 16, y + 170, w - 32, L"开机自启动", L"登录 Windows 自动启动本程序", cfg_->autoStart, ACT_TOGGLE_AUTOSTART);
            DrawToggleRow(x + 16, y + 210, w - 32, L"禁止拖出屏幕边缘", L"只能贴边停靠，防止手滑拖进边缘", cfg_->clampToScreen, ACT_TOGGLE_CLAMP);
            DrawToggleRow(x + 16, y + 250, w - 32, L"锁定悬浮窗位置", L"锁定后无法拖动，右键可随时解锁", cfg_->lockPosition, ACT_TOGGLE_LOCK);
            DrawToggleRow(x + 16, y + 290, w - 32, L"点击切换悬浮形态", L"每左键点击一次循环切换 5 种形态", cfg_->clickCycleShape, ACT_TOGGLE_CLICK_SHAPE);
            DrawToggleRow(x + 16, y + 330, w - 32, L"启动时显示主界面", L"关闭后启动仅显示悬浮窗（托盘可打开）", cfg_->showDashboardOnStart, ACT_TOGGLE_START_DASH);
        }
        y += behH + 14.0f;

        // 6. Prank Mode card (ALL default OFF!)
        float prankH = 208.0f;
        DrawCard(x, y, w, prankH, D2D1::ColorF(0.145f, 0.105f, 0.165f), D2D1::ColorF(0.95f, 0.45f, 0.72f, 0.35f), 14.0f);
        ID2D1SolidColorBrush* bPrank = nullptr;
        rt_->CreateSolidColorBrush(D2D1::ColorF(0.98f, 0.56f, 0.80f), &bPrank);
        rt_->DrawTextW(L"恶搞模式（娱乐选项 · 全部默认关闭）", 20, fH2_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), bPrank ? bPrank : bAcc);
        if (bPrank) bPrank->Release();
        DrawToggleRow(x + 16, y + 38, w - 32,
            L"点击随机闪现位置",
            L"左键点击悬浮窗后，立刻在屏幕工作区内随机瞬移（每拖动 1 秒算点击 1 次）",
            cfg_->prankRandomJump, ACT_TOGGLE_PRANK_JUMP);
        DrawToggleRow(x + 16, y + 78, w - 32,
            L"连击 5 次变巨无霸（2 秒自动复原）",
            L"连续点击/每拖动 1 秒满 5 次后突然暴涨顶住屏幕边缘，展示 2 秒后缩回原位",
            cfg_->prankMegaGrow, ACT_TOGGLE_PRANK_MEGA);
        DrawToggleRow(x + 16, y + 118, w - 32,
            L"巨无霸时改用方形卡片展示",
            L"恶搞暴涨的 2 秒内临时切换为「圆角卡片」形态，信息更全、反差更炸裂",
            cfg_->prankUseCard, ACT_TOGGLE_PRANK_CARD);
        DrawToggleRow(x + 16, y + 158, w - 32,
            L"退出时上演谢幕秀（乱闪 + 变形态）",
            L"点击退出后每 0.5 秒随机闪现并切换一种形态，最后巨无霸居中停留 1 秒后退出",
            cfg_->prankExitShow, ACT_TOGGLE_PRANK_EXIT);
        y += prankH + 16.0f;

        return y;
    }

    float PaintModulesTab(float x, float y, float w, float viewH,
                          ID2D1SolidColorBrush* bWhite, ID2D1SolidColorBrush* bMuted, ID2D1SolidColorBrush* bAcc) {
        rt_->DrawTextW(L"监控模块与自定义命令", 10, fH1_, D2D1::RectF(x, y, x + 320, y + 32), bWhite);
        y += 44.0f;

        // Built-in modules grid
        DrawCard(x, y, w, 164, D2D1::ColorF(0.105f, 0.125f, 0.19f), D2D1::ColorF(1, 1, 1, 0.09f), 14.0f);
        rt_->DrawTextW(L"内置实时监控项（点击切换显示）", 15, fH2_, D2D1::RectF(x + 16, y + 10, x + 320, y + 30), bAcc);

        struct ModChip { const wchar_t* name; bool on; };
        ModChip chips[9] = {
            { L"CPU 负载", cfg_->showCpu },
            { L"GPU 负载", cfg_->showGpu },
            { L"内存占用", cfg_->showRam },
            { L"下载网速", cfg_->showNetDown },
            { L"上传网速", cfg_->showNetUp },
            { L"磁盘活动", cfg_->showDisk },
            { L"电池电量", cfg_->showBattery },
            { L"实时时钟", cfg_->showClock },
            { L"Ping 延迟", cfg_->showPing }
        };
        float cw = (w - 32 - 20) / 3.0f;
        for (int i = 0; i < 9; ++i) {
            int col = i % 3, row = i / 3;
            float mx = x + 16 + col * (cw + 10);
            float my = y + 38 + row * 39;
            DrawCard(mx, my, cw, 32,
                chips[i].on ? D2D1::ColorF(0.16f, 0.66f, 0.52f, 0.28f) : D2D1::ColorF(1, 1, 1, 0.04f),
                chips[i].on ? D2D1::ColorF(0.28f, 0.88f, 0.68f, 0.8f) : D2D1::ColorF(1, 1, 1, 0.12f), 9.0f);
            std::wstring lbl = std::wstring(chips[i].on ? L"✓ " : L"+ ") + chips[i].name;
            rt_->DrawTextW(lbl.c_str(), (UINT32)lbl.size(), fCenter_, D2D1::RectF(mx, my, mx + cw, my + 32), chips[i].on ? bWhite : bMuted);
            hits_.push_back({ D2D1::RectF(mx, my, mx + cw, my + 32), ACT_TOGGLE_MOD, i, true });
        }
        y += 178.0f;

        // Custom modules list + native edit inputs
        DrawCard(x, y, w, 300, D2D1::ColorF(0.105f, 0.125f, 0.19f), D2D1::ColorF(1, 1, 1, 0.09f), 14.0f);
        rt_->DrawTextW(L"自定义监控模块（静默执行 CMD/PowerShell 并显示首行）", 28, fH2_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 30), bAcc);

        float ly = y + 38;
        if (cfg_->customModules.empty()) {
            rt_->DrawTextW(L"暂无自定义模块，可在下方输入名称与命令添加（例如显卡温度 nvidia-smi）", 37, fSmall_,
                D2D1::RectF(x + 16, ly + 20, x + w - 16, ly + 50), bMuted);
        } else {
            for (size_t i = 0; i < cfg_->customModules.size() && i < 4; ++i) {
                const auto& cm = cfg_->customModules[i];
                DrawCard(x + 16, ly, w - 32, 28, D2D1::ColorF(1, 1, 1, 0.05f), D2D1::ColorF(1, 1, 1, 0.10f), 7.0f);
                std::wstring line = cm.name + L"  [" + cm.command + L"]";
                rt_->DrawTextW(line.c_str(), (UINT32)line.size(), fSmall_, D2D1::RectF(x + 26, ly, x + w - 82, ly + 28), bWhite);
                D2D1_RECT_F delR = D2D1::RectF(x + w - 72, ly + 3, x + w - 22, ly + 25);
                DrawCard(delR.left, delR.top, 50, 22, D2D1::ColorF(0.90f, 0.28f, 0.35f, 0.35f), D2D1::ColorF(1, 0.4f, 0.45f, 0.7f), 6.0f);
                rt_->DrawTextW(L"删除", 2, fCenter_, delR, bWhite);
                hits_.push_back({ delR, ACT_DEL_CUSTOM, (int)i, true });
                ly += 33;
            }
        }

        // Draw sleek dark rounded frames matching the dashboard theme around native EDIT inputs
        D2D1_COLOR_F inpBg = D2D1::ColorF(0.071f, 0.098f, 0.165f, 1.0f); // RGB(18, 25, 42)
        D2D1_COLOR_F inpBd = D2D1::ColorF(0.24f, 0.34f, 0.50f, 0.85f);
        DrawCard(x + 16,  y + 183, 145,    28, inpBg, inpBd, 7.0f);
        DrawCard(x + 172, y + 183, 84,     28, inpBg, inpBd, 7.0f);
        DrawCard(x + 16,  y + 221, w - 32, 28, inpBg, inpBd, 7.0f);

        // Position borderless dark native EDIT controls snugly inside rounded frames
        PlaceEditDip(hEditName_, lastEditNameRc_, x + 22,  y + 187, 133,    20, viewH);
        PlaceEditDip(hEditUnit_, lastEditUnitRc_, x + 178, y + 187, 72,     20, viewH);
        PlaceEditDip(hEditCmd_,  lastEditCmdRc_,  x + 22,  y + 225, w - 44, 20, viewH);

        D2D1_RECT_F addR = D2D1::RectF(x + 270, y + 183, x + 390, y + 211);
        DrawCard(addR.left, addR.top, 120, 28, D2D1::ColorF(0.22f, 0.62f, 1.0f, 0.85f), D2D1::ColorF(0.45f, 0.82f, 1.0f, 0.9f), 8.0f);
        rt_->DrawTextW(L"+ 添加模块", 6, fCenter_, addR, bWhite);
        hits_.push_back({ addR, ACT_ADD_CUSTOM, 0, true });

        rt_->DrawTextW(L"示例：nvidia-smi --query-gpu=temperature.gpu --format=csv,noheader", 66, fSmall_,
            D2D1::RectF(x + 16, y + 258, x + w - 16, y + 282), bMuted);

        return y + 312.0f;
    }

    void ApplySliderAt(float mxDip) {
        for (const auto& s : sliders_) {
            if (s.sliderId == draggingSlider_) {
                float trackL = s.track.left + 6.0f;
                float trackR = s.track.right - 6.0f;
                float t = std::clamp((mxDip - trackL) / std::max(1.0f, trackR - trackL), 0.0f, 1.0f);
                if (s.sliderId == 1) cfg_->scale = 0.65f + t * 1.35f;
                else if (s.sliderId == 2) cfg_->transparency = t;
                else if (s.sliderId == 3) cfg_->refraction = t * 120.0f;
                else if (s.sliderId == 6) cfg_->fontScale = 0.70f + t * 0.90f;
                else if (s.sliderId == 4) {
                    static constexpr int kFpsStops[8] = { 15, 30, 45, 60, 90, 120, 144, 0 };
                    int idx = std::clamp((int)std::round(t * 7.0f), 0, 7);
                    cfg_->renderFps = kFpsStops[idx];
                } else if (s.sliderId == 5) {
                    int ms = 200 + (int)std::round(t * 28.0f) * 100;
                    cfg_->sampleIntervalMs = std::clamp(ms, 200, 3000);
                }
                cfg_->Save();
                if (onChanged_) onChanged_(false);
                InvalidateRect(hwnd_, nullptr, FALSE);
                break;
            }
        }
    }

    bool IsPointInteractive(float mxDip, float myDip) const {
        for (const auto& s : sliders_) {
            if (mxDip >= s.track.left && mxDip <= s.track.right && myDip >= s.track.top && myDip <= s.track.bottom) {
                if (mxDip >= lastSideW_ && myDip >= 0.0f && myDip <= lastViewH_) return true;
            }
        }
        for (const auto& h : hits_) {
            if (h.inContentArea && (mxDip < lastSideW_ || myDip < 0.0f || myDip > lastViewH_)) continue;
            if (mxDip >= h.rect.left && mxDip <= h.rect.right && myDip >= h.rect.top && myDip <= h.rect.bottom) {
                return true;
            }
        }
        return false;
    }

    void HandleClick(float mxDip, float myDip) {
        for (const auto& s : sliders_) {
            if (mxDip >= lastSideW_ && mxDip >= s.track.left && mxDip <= s.track.right && myDip >= s.track.top && myDip <= s.track.bottom) {
                draggingSlider_ = s.sliderId;
                SetCapture(hwnd_);
                ApplySliderAt(mxDip);
                return;
            }
        }
        for (const auto& h : hits_) {
            if (h.inContentArea && (mxDip < lastSideW_ || myDip < 0.0f || myDip > lastViewH_)) continue;
            if (mxDip >= h.rect.left && mxDip <= h.rect.right && myDip >= h.rect.top && myDip <= h.rect.bottom) {
                ExecuteAction(h.actionId, h.param);
                return;
            }
        }
    }

    void ExecuteAction(int act, int param) {
        bool shapeChanged = false;
        switch (act) {
            case ACT_TAB:
                activeTab_ = param;
                scrollY_ = 0.0f;
                UpdateChildEditsVisibility();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            case ACT_OPEN_WEBSITE:
                ShellExecuteW(hwnd_, L"open", L"https://www.iLyk.top", nullptr, nullptr, SW_SHOWNORMAL);
                return;
            case ACT_OPEN_GITHUB:
                ShellExecuteW(hwnd_, L"open", L"https://github.com/iLyktop", nullptr, nullptr, SW_SHOWNORMAL);
                return;
            case ACT_REFRESH_HW:
                hw_ = WindowsHardwareInventory::Collect();
                ShowToast(L"硬件信息已刷新");
                return;
            case ACT_COPY_HW: {
                std::wstring txt = hw_.ToSummaryText();
                if (OpenClipboard(hwnd_)) {
                    EmptyClipboard();
                    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (txt.size() + 1) * sizeof(wchar_t));
                    if (hg) {
                        memcpy(GlobalLock(hg), txt.c_str(), (txt.size() + 1) * sizeof(wchar_t));
                        GlobalUnlock(hg);
                        SetClipboardData(CF_UNICODETEXT, hg);
                    }
                    CloseClipboard();
                    ShowToast(L"硬件配置已复制到剪贴板");
                }
                return;
            }
            case ACT_SET_SHAPE: cfg_->shape = (WidgetShape)param; shapeChanged = true; break;
            case ACT_SET_THEME: cfg_->themeMode = (ThemeMode)param; break;
            case ACT_TOGGLE_OUTLINE: cfg_->textOutline = !cfg_->textOutline; break;
            case ACT_TOGGLE_OVERLAY: cfg_->showOverlay = !cfg_->showOverlay; break;
            case ACT_TOGGLE_TOPMOST: cfg_->alwaysOnTop = !cfg_->alwaysOnTop; break;
            case ACT_TOGGLE_AUTOHIDE: cfg_->edgeAutoHide = !cfg_->edgeAutoHide; break;
            case ACT_TOGGLE_CLOSE_TRAY: cfg_->closeToTray = !cfg_->closeToTray; break;
            case ACT_TOGGLE_AUTOSTART:
                cfg_->autoStart = !cfg_->autoStart;
                AppConfig::ApplyAutoStart(cfg_->autoStart);
                ShowToast(cfg_->autoStart ? L"已开启开机自启动" : L"已关闭开机自启动");
                break;
            case ACT_TOGGLE_CLAMP:
                cfg_->clampToScreen = !cfg_->clampToScreen;
                ShowToast(cfg_->clampToScreen ? L"已禁止拖出屏幕边缘（仅贴边停靠）" : L"已允许拖出屏幕边缘");
                break;
            case ACT_TOGGLE_LOCK:
                cfg_->lockPosition = !cfg_->lockPosition;
                ShowToast(cfg_->lockPosition ? L"已锁定悬浮窗位置（右键可解锁）" : L"已解锁悬浮窗位置");
                break;
            case ACT_TOGGLE_CLICK_SHAPE:
                cfg_->clickCycleShape = !cfg_->clickCycleShape;
                ShowToast(cfg_->clickCycleShape ? L"已开启：点击悬浮窗循环切换形态" : L"已关闭点击切换形态");
                break;
            case ACT_TOGGLE_START_DASH:
                cfg_->showDashboardOnStart = !cfg_->showDashboardOnStart;
                ShowToast(cfg_->showDashboardOnStart ? L"下次启动将显示主界面" : L"下次启动仅显示悬浮窗（托盘可打开主界面）");
                break;
            case ACT_TOGGLE_PRANK_JUMP:
                cfg_->prankRandomJump = !cfg_->prankRandomJump;
                ShowToast(cfg_->prankRandomJump ? L"已开启恶搞：点击随机闪现！" : L"已关闭点击随机闪现");
                break;
            case ACT_TOGGLE_PRANK_MEGA:
                cfg_->prankMegaGrow = !cfg_->prankMegaGrow;
                ShowToast(cfg_->prankMegaGrow ? L"已开启恶搞：连击 5 次变巨无霸！" : L"已关闭连击 5 次变巨无霸");
                break;
            case ACT_TOGGLE_PRANK_CARD:
                cfg_->prankUseCard = !cfg_->prankUseCard;
                ShowToast(cfg_->prankUseCard ? L"巨无霸时将临时切换为方形卡片！" : L"巨无霸时保持当前悬浮窗形态");
                break;
            case ACT_TOGGLE_PRANK_EXIT:
                cfg_->prankExitShow = !cfg_->prankExitShow;
                ShowToast(cfg_->prankExitShow ? L"已开启恶搞：退出时上演谢幕秀！" : L"已关闭退出谢幕秀");
                break;
            case ACT_TOGGLE_MOD:
                switch (param) {
                    case 0: cfg_->showCpu = !cfg_->showCpu; break;
                    case 1: cfg_->showGpu = !cfg_->showGpu; break;
                    case 2: cfg_->showRam = !cfg_->showRam; break;
                    case 3: cfg_->showNetDown = !cfg_->showNetDown; break;
                    case 4: cfg_->showNetUp = !cfg_->showNetUp; break;
                    case 5: cfg_->showDisk = !cfg_->showDisk; break;
                    case 6: cfg_->showBattery = !cfg_->showBattery; break;
                    case 7: cfg_->showClock = !cfg_->showClock; break;
                    case 8: cfg_->showPing = !cfg_->showPing; break;
                }
                break;
            case ACT_ADD_CUSTOM: {
                wchar_t n[64]{}, u[32]{}, c[256]{};
                GetWindowTextW(hEditName_, n, 64);
                GetWindowTextW(hEditUnit_, u, 32);
                GetWindowTextW(hEditCmd_, c, 256);
                if (wcslen(n) > 0 && wcslen(c) > 0) {
                    cfg_->customModules.push_back({ n, c, u, 5, true });
                    SetWindowTextW(hEditName_, L"");
                    SetWindowTextW(hEditUnit_, L"");
                    SetWindowTextW(hEditCmd_, L"");
                    ShowToast(L"已添加自定义监控模块");
                }
                break;
            }
            case ACT_DEL_CUSTOM:
                if (param >= 0 && param < (int)cfg_->customModules.size()) {
                    cfg_->customModules.erase(cfg_->customModules.begin() + param);
                }
                break;
            case ACT_EXIT_APP:
                if (onExit_) onExit_();
                return;
        }
        cfg_->Save();
        if (onChanged_) onChanged_(shapeChanged);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        DashboardWindow* self = (DashboardWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        if (msg == WM_NCCREATE) {
            auto* cs = (CREATESTRUCTW*)lp;
            self = (DashboardWindow*)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
            self->hwnd_ = hwnd;
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
            case WM_CREATE:
                self->UpdateDpiFromWindow();
                self->InitGraphics();
                return 0;
            case WM_GETMINMAXINFO: {
                auto* mmi = (MINMAXINFO*)lp;
                mmi->ptMinTrackSize.x = (LONG)std::round(620.0f * self->dpiScale_);
                mmi->ptMinTrackSize.y = (LONG)std::round(420.0f * self->dpiScale_);
                return 0;
            }
            case WM_SIZE: {
                UINT pw = LOWORD(lp);
                UINT ph = HIWORD(lp);
                if (self->rt_ && pw > 0 && ph > 0) {
                    self->rt_->Resize(D2D1::SizeU(pw, ph));
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            case WM_DPICHANGED: {
                UINT newDpi = HIWORD(wp);
                if (newDpi >= 96) {
                    self->dpi_ = (float)newDpi;
                    self->dpiScale_ = self->dpi_ / 96.0f;
                    if (self->rt_) self->rt_->SetDpi(self->dpi_, self->dpi_);
                    self->RebuildEditFont();
                }
                RECT* suggested = (RECT*)lp;
                if (suggested) {
                    SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                        suggested->right - suggested->left, suggested->bottom - suggested->top,
                        SWP_NOZORDER | SWP_NOACTIVATE);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            case WM_PAINT: {
                PAINTSTRUCT ps{};
                BeginPaint(hwnd, &ps);
                self->Paint();
                EndPaint(hwnd, &ps);
                return 0;
            }
            case WM_ERASEBKGND:
                return 1;
            case WM_LBUTTONDOWN: {
                SetFocus(hwnd);
                float mxDip = (float)GET_X_LPARAM(lp) / self->dpiScale_;
                float myDip = (float)GET_Y_LPARAM(lp) / self->dpiScale_;
                // Scrollbar thumb drag or track jump
                if (self->maxScroll_ > 1.0f &&
                    mxDip >= self->sbTrackRect_.left && mxDip <= self->sbTrackRect_.right &&
                    myDip >= self->sbTrackRect_.top && myDip <= self->sbTrackRect_.bottom) {
                    if (myDip >= self->sbThumbRect_.top && myDip <= self->sbThumbRect_.bottom) {
                        self->draggingScrollbar_ = true;
                        self->sbDragStartY_ = myDip;
                        self->sbDragStartScroll_ = self->scrollY_;
                        SetCapture(hwnd);
                    } else {
                        float trackH = std::max(1.0f, self->sbTrackRect_.bottom - self->sbTrackRect_.top);
                        float t = std::clamp((myDip - self->sbTrackRect_.top) / trackH, 0.0f, 1.0f);
                        self->scrollY_ = t * self->maxScroll_;
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                    return 0;
                }
                self->HandleClick(mxDip, myDip);
                return 0;
            }
            case WM_MOUSEMOVE: {
                float mxDip = (float)GET_X_LPARAM(lp) / self->dpiScale_;
                float myDip = (float)GET_Y_LPARAM(lp) / self->dpiScale_;
                if (self->draggingScrollbar_) {
                    float trackH = std::max(1.0f, self->sbTrackRect_.bottom - self->sbTrackRect_.top);
                    float thumbH = std::max(24.0f, self->sbThumbRect_.bottom - self->sbThumbRect_.top);
                    float usable = std::max(1.0f, trackH - thumbH);
                    float dy = myDip - self->sbDragStartY_;
                    self->scrollY_ = std::clamp(self->sbDragStartScroll_ + (dy / usable) * self->maxScroll_, 0.0f, self->maxScroll_);
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (self->draggingSlider_ != 0) {
                    self->ApplySliderAt(mxDip);
                } else {
                    self->hoverInteractive_ = self->IsPointInteractive(mxDip, myDip) ||
                        (self->maxScroll_ > 1.0f && mxDip >= self->sbTrackRect_.left && mxDip <= self->sbTrackRect_.right);
                }
                return 0;
            }
            case WM_SETCURSOR:
                if (LOWORD(lp) == HTCLIENT) {
                    SetCursor(LoadCursorW(nullptr, self->hoverInteractive_ ? IDC_HAND : IDC_ARROW));
                    return TRUE;
                }
                break;
            case WM_LBUTTONUP:
                if (self->draggingScrollbar_) {
                    self->draggingScrollbar_ = false;
                    ReleaseCapture();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                if (self->draggingSlider_ != 0) {
                    self->draggingSlider_ = 0;
                    ReleaseCapture();
                }
                return 0;
            case WM_MOUSEWHEEL: {
                int delta = GET_WHEEL_DELTA_WPARAM(wp);
                if (self->maxScroll_ > 0.0f) {
                    float step = (delta / 120.0f) * 64.0f;
                    self->scrollY_ = std::clamp(self->scrollY_ - step, 0.0f, self->maxScroll_);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            case WM_KEYDOWN: {
                if (self->maxScroll_ > 0.0f) {
                    bool handled = true;
                    switch (wp) {
                        case VK_DOWN:  self->scrollY_ = std::clamp(self->scrollY_ + 56.0f, 0.0f, self->maxScroll_); break;
                        case VK_UP:    self->scrollY_ = std::clamp(self->scrollY_ - 56.0f, 0.0f, self->maxScroll_); break;
                        case VK_NEXT:  self->scrollY_ = std::clamp(self->scrollY_ + std::max(160.0f, self->lastViewH_ * 0.8f), 0.0f, self->maxScroll_); break;
                        case VK_PRIOR: self->scrollY_ = std::clamp(self->scrollY_ - std::max(160.0f, self->lastViewH_ * 0.8f), 0.0f, self->maxScroll_); break;
                        case VK_HOME:  self->scrollY_ = 0.0f; break;
                        case VK_END:   self->scrollY_ = self->maxScroll_; break;
                        default: handled = false; break;
                    }
                    if (handled) {
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
                break;
            }
            case WM_CLOSE:
                if (self->cfg_ && self->cfg_->closeToTray) {
                    ShowWindow(hwnd, SW_HIDE);
                    return 0;
                } else {
                    if (self->onExit_) self->onExit_();
                    return 0;
                }
            case WM_CTLCOLOREDIT: {
                HDC hdc = (HDC)wp;
                SetTextColor(hdc, RGB(238, 244, 255));
                SetBkColor(hdc, RGB(18, 25, 42));
                if (self->editBgBrush_) return (LRESULT)self->editBgBrush_;
                break;
            }
            case WM_DESTROY:
                SafeRelease(self->rt_);
                SafeRelease(self->fH1_); SafeRelease(self->fH2_); SafeRelease(self->fBody_);
                SafeRelease(self->fBold_); SafeRelease(self->fSmall_); SafeRelease(self->fCenter_);
                SafeRelease(self->dwrite_); SafeRelease(self->d2dFactory_);
                if (self->uiFont_) { DeleteObject(self->uiFont_); self->uiFont_ = nullptr; }
                if (self->editBgBrush_) { DeleteObject(self->editBgBrush_); self->editBgBrush_ = nullptr; }
                self->hwnd_ = nullptr;
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};
