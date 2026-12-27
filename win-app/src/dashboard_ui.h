#pragma once
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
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

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif

class DashboardWindow {
public:
    using OnChangedCb = std::function<void(bool shapeChanged)>;
    using OnSimpleCb = std::function<void()>;

    void Show(HINSTANCE hInst, HWND owner, AppConfig* cfg, SystemMetrics* metrics,
              OnChangedCb onChanged, OnSimpleCb onResetPos, OnSimpleCb onHideToTray, OnSimpleCb onExit,
              int initialTab = 0) {
        hInst_ = hInst;
        cfg_ = cfg;
        metrics_ = metrics;
        onChanged_ = std::move(onChanged);
        onResetPos_ = std::move(onResetPos);
        onHideToTray_ = std::move(onHideToTray);
        onExit_ = std::move(onExit);
        activeTab_ = std::clamp(initialTab, 0, 2);
        scrollY_ = 0.0f;

        if (!hwLoaded_) {
            hwReport_ = HardwareInspector::ReadAll();
            hwLoaded_ = true;
        }

        if (hwnd_ && IsWindow(hwnd_)) {
            SyncChildEditVisibility();
            ShowWindow(hwnd_, SW_SHOWNORMAL);
            SetForegroundWindow(hwnd_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }

        static bool registered = false;
        if (!registered) {
            WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
            wc.style = CS_HREDRAW | CS_VREDRAW;
            wc.lpfnWndProc = WndProc;
            wc.hInstance = hInst;
            wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
            wc.hIconSm = LoadIconW(hInst, MAKEINTRESOURCEW(101));
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = L"LiquidGlassDashboardWnd";
            RegisterClassExW(&wc);
            registered = true;
        }

        int w = 880, h = 650;
        int sx = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
        int sy = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;

        hwnd_ = CreateWindowExW(
            0, L"LiquidGlassDashboardWnd", L"LiquidGlass Monitor · 硬件信息与控制中心",
            WS_OVERLAPPEDWINDOW,
            sx, sy, w, h, nullptr, nullptr, hInst, this
        );
        if (!hwnd_) return;

        BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        DWORD cornerPref = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));

        ShowWindow(hwnd_, SW_SHOWNORMAL);
        UpdateWindow(hwnd_);
        SetForegroundWindow(hwnd_);
    }

    bool IsVisible() const { return hwnd_ && IsWindow(hwnd_) && IsWindowVisible(hwnd_); }

    void Hide() {
        if (hwnd_ && IsWindow(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
    }

    void CloseDestroy() {
        if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }

    void RefreshIfVisible() {
        if (IsVisible()) InvalidateRect(hwnd_, nullptr, FALSE);
    }

private:
    enum ActionKind {
        ACT_NONE = 0,
        ACT_TAB,
        ACT_COPY_HW,
        ACT_REFRESH_HW,
        ACT_SHAPE,
        ACT_THEME,
        ACT_OUTLINE,
        ACT_SLIDER,
        ACT_TOGGLE,
        ACT_ADD_CUSTOM,
        ACT_DEL_CUSTOM,
        ACT_CLOSE_MODE,
        ACT_RESET_POS,
        ACT_EXIT
    };

    struct HitRect {
        D2D1_RECT_F rect;
        ActionKind kind;
        int param;
    };

    HWND hwnd_ = nullptr;
    HINSTANCE hInst_ = nullptr;
    AppConfig* cfg_ = nullptr;
    SystemMetrics* metrics_ = nullptr;
    OnChangedCb onChanged_;
    OnSimpleCb onResetPos_;
    OnSimpleCb onHideToTray_;
    OnSimpleCb onExit_;

    PcHardwareReport hwReport_;
    bool hwLoaded_ = false;
    int activeTab_ = 0; // 0=Hardware, 1=Overlay, 2=General
    float scrollY_ = 0.0f;
    float maxScrollY_ = 0.0f;
    float dpi_ = 1.0f;

    int activeSlider_ = -1; // 0=scale, 1=trans, 2=refract
    D2D1_RECT_F sliderRects_[3]{};
    std::vector<HitRect> hits_;
    int hoverIdx_ = -1;

    ULONGLONG toastExpireTick_ = 0;
    std::wstring toastMsg_;

    // Native child edit inputs only for Tab 1 custom module & ping host
    HWND hEditPing_ = nullptr;
    HWND hEditCName_ = nullptr;
    HWND hEditCCmd_ = nullptr;
    HWND hEditCUnit_ = nullptr;
    HFONT editFont_ = nullptr;
    HBRUSH editBgBrush_ = nullptr;

    // D2D1 + DWrite
    ID2D1Factory* d2dFac_ = nullptr;
    ID2D1HwndRenderTarget* rt_ = nullptr;
    IDWriteFactory* dw_ = nullptr;
    IDWriteTextFormat *fHero_ = nullptr, *fTitle_ = nullptr, *fSection_ = nullptr,
                      *fBody_ = nullptr, *fSmall_ = nullptr, *fMono_ = nullptr, *fBigNum_ = nullptr;

    template<typename T> static void SR(T*& p) { if (p) { p->Release(); p = nullptr; } }

    void InitGraphics() {
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFac_);
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&dw_);
        auto mk = [&](float sz, DWRITE_FONT_WEIGHT w, IDWriteTextFormat** out, const wchar_t* face = L"Microsoft YaHei UI") {
            dw_->CreateTextFormat(face, nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, sz, L"zh-CN", out);
            if (*out) {
                (*out)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                (*out)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            }
        };
        mk(19.0f, DWRITE_FONT_WEIGHT_BOLD, &fHero_);
        mk(14.5f, DWRITE_FONT_WEIGHT_BOLD, &fTitle_);
        mk(13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fSection_);
        mk(12.2f, DWRITE_FONT_WEIGHT_NORMAL, &fBody_);
        mk(11.0f, DWRITE_FONT_WEIGHT_NORMAL, &fSmall_);
        mk(11.8f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fMono_, L"Consolas");
        mk(21.0f, DWRITE_FONT_WEIGHT_BOLD, &fBigNum_);

        editFont_ = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        editBgBrush_ = CreateSolidBrush(RGB(15, 23, 42));

        auto mkEdit = [&](const wchar_t* defText, int id) {
            HWND e = CreateWindowExW(0, L"EDIT", defText, WS_CHILD | WS_BORDER | ES_AUTOHSCROLL,
                0, 0, 120, 24, hwnd_, (HMENU)(INT_PTR)id, hInst_, nullptr);
            SendMessageW(e, WM_SETFONT, (WPARAM)editFont_, TRUE);
            return e;
        };
        hEditPing_  = mkEdit(cfg_ ? cfg_->pingHost.c_str() : L"223.5.5.5", 4001);
        hEditCName_ = mkEdit(L"", 4002);
        hEditCCmd_  = mkEdit(L"", 4003);
        hEditCUnit_ = mkEdit(L"", 4004);
        SyncChildEditVisibility();
    }

    void ReleaseGraphics() {
        SR(rt_);
        SR(fHero_); SR(fTitle_); SR(fSection_); SR(fBody_); SR(fSmall_); SR(fMono_); SR(fBigNum_);
        SR(dw_); SR(d2dFac_);
        if (editFont_) { DeleteObject(editFont_); editFont_ = nullptr; }
        if (editBgBrush_) { DeleteObject(editBgBrush_); editBgBrush_ = nullptr; }
    }

    void EnsureTarget() {
        if (rt_ || !d2dFac_ || !hwnd_) return;
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        UINT w = (UINT)std::max(1L, rc.right - rc.left);
        UINT h = (UINT)std::max(1L, rc.bottom - rc.top);
        d2dFac_->CreateHwndRenderTarget(
            D2D1::RenderTargetProperties(),
            D2D1::HwndRenderTargetProperties(hwnd_, D2D1::SizeU(w, h)),
            &rt_
        );
        if (rt_) {
            rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            rt_->SetDpi(96.0f, 96.0f); // logical pixel coordinates
        }
    }

    void SyncChildEditVisibility() {
        bool show = (activeTab_ == 1);
        ShowWindow(hEditPing_, show ? SW_SHOW : SW_HIDE);
        ShowWindow(hEditCName_, show ? SW_SHOW : SW_HIDE);
        ShowWindow(hEditCCmd_, show ? SW_SHOW : SW_HIDE);
        ShowWindow(hEditCUnit_, show ? SW_SHOW : SW_HIDE);
    }

    void FillRR(D2D1_RECT_F r, float rad, D2D1_COLOR_F col) {
        ID2D1SolidColorBrush* br = nullptr;
        if (SUCCEEDED(rt_->CreateSolidColorBrush(col, &br)) && br) {
            rt_->FillRoundedRectangle(D2D1::RoundedRect(r, rad, rad), br);
            br->Release();
        }
    }

    void DrawRR(D2D1_RECT_F r, float rad, D2D1_COLOR_F col, float sw = 1.0f) {
        ID2D1SolidColorBrush* br = nullptr;
        if (SUCCEEDED(rt_->CreateSolidColorBrush(col, &br)) && br) {
            rt_->DrawRoundedRectangle(D2D1::RoundedRect(r, rad, rad), br, sw);
            br->Release();
        }
    }

    void DrawTxt(const std::wstring& s, IDWriteTextFormat* fmt, D2D1_RECT_F r, D2D1_COLOR_F col,
                 DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        if (!fmt || s.empty()) return;
        fmt->SetTextAlignment(align);
        ID2D1SolidColorBrush* br = nullptr;
        if (SUCCEEDED(rt_->CreateSolidColorBrush(col, &br)) && br) {
            rt_->DrawTextW(s.c_str(), (UINT32)s.size(), fmt, r, br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            br->Release();
        }
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void DrawCard(D2D1_RECT_F r) {
        FillRR(r, 12.0f, D2D1::ColorF(0.09f, 0.13f, 0.21f, 1.0f));
        DrawRR(r, 12.0f, D2D1::ColorF(0.18f, 0.25f, 0.37f, 0.9f), 1.0f);
    }

    void DrawKVRow(float x, float y, float w, const std::wstring& k, const std::wstring& v, D2D1_COLOR_F vCol = D2D1::ColorF(0.93f, 0.96f, 1.0f, 1.0f)) {
        DrawTxt(k, fSmall_, D2D1::RectF(x, y, x + 115.0f, y + 22.0f), D2D1::ColorF(0.58f, 0.66f, 0.78f, 1.0f));
        DrawTxt(v.empty() ? L"--" : v, fBody_, D2D1::RectF(x + 118.0f, y, x + w, y + 22.0f), vCol);
    }

    void DrawPillButton(D2D1_RECT_F r, const std::wstring& label, bool selected, ActionKind kind, int param,
                        D2D1_COLOR_F accent = D2D1::ColorF(0.22f, 0.74f, 0.97f, 1.0f)) {
        int idx = (int)hits_.size();
        hits_.push_back({ r, kind, param });
        bool hov = (idx == hoverIdx_);

        D2D1_COLOR_F bg = selected
            ? D2D1::ColorF(accent.r * 0.24f, accent.g * 0.24f, accent.b * 0.30f, 1.0f)
            : (hov ? D2D1::ColorF(0.15f, 0.21f, 0.32f, 1.0f) : D2D1::ColorF(0.11f, 0.16f, 0.25f, 1.0f));
        D2D1_COLOR_F bd = selected ? accent : D2D1::ColorF(0.22f, 0.30f, 0.43f, 0.9f);
        FillRR(r, 8.0f, bg);
        DrawRR(r, 8.0f, bd, selected ? 1.5f : 1.0f);
        DrawTxt(label, fSmall_, r, selected ? D2D1::ColorF(1, 1, 1, 1) : D2D1::ColorF(0.82f, 0.87f, 0.95f, 1.0f), DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    void DrawToggleRow(float x, float y, float w, const std::wstring& label, bool on, int toggleId) {
        D2D1_RECT_F rowR = D2D1::RectF(x, y, x + w, y + 32.0f);
        int idx = (int)hits_.size();
        hits_.push_back({ rowR, ACT_TOGGLE, toggleId });
        if (idx == hoverIdx_) FillRR(rowR, 8.0f, D2D1::ColorF(0.13f, 0.19f, 0.29f, 0.7f));

        DrawTxt(label, fBody_, D2D1::RectF(x + 6.0f, y, x + w - 54.0f, y + 32.0f), D2D1::ColorF(0.88f, 0.92f, 0.98f, 1.0f));
        D2D1_RECT_F sw = D2D1::RectF(x + w - 46.0f, y + 6.0f, x + w - 6.0f, y + 26.0f);
        FillRR(sw, 10.0f, on ? D2D1::ColorF(0.14f, 0.66f, 0.94f, 1.0f) : D2D1::ColorF(0.20f, 0.26f, 0.36f, 1.0f));
        float knobX = on ? (sw.right - 10.0f) : (sw.left + 10.0f);
        ID2D1SolidColorBrush* br = nullptr;
        if (SUCCEEDED(rt_->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &br)) && br) {
            rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, (sw.top + sw.bottom) * 0.5f), 7.5f, 7.5f), br);
            br->Release();
        }
    }

    void DrawSlider(int slot, float x, float y, float w, const std::wstring& label, float ratio, const std::wstring& valStr) {
        DrawTxt(label, fBody_, D2D1::RectF(x, y, x + 108.0f, y + 26.0f), D2D1::ColorF(0.82f, 0.88f, 0.96f, 1.0f));
        D2D1_RECT_F tr = D2D1::RectF(x + 114.0f, y + 10.0f, x + w - 64.0f, y + 16.0f);
        sliderRects_[slot] = D2D1::RectF(tr.left - 8.0f, y, tr.right + 8.0f, y + 26.0f);
        hits_.push_back({ sliderRects_[slot], ACT_SLIDER, slot });

        FillRR(tr, 3.0f, D2D1::ColorF(0.18f, 0.25f, 0.37f, 1.0f));
        float fillW = std::max(6.0f, (tr.right - tr.left) * std::clamp(ratio, 0.0f, 1.0f));
        FillRR(D2D1::RectF(tr.left, tr.top, tr.left + fillW, tr.bottom), 3.0f, D2D1::ColorF(0.22f, 0.74f, 0.97f, 1.0f));

        ID2D1SolidColorBrush* br = nullptr;
        if (SUCCEEDED(rt_->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &br)) && br) {
            rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(tr.left + fillW, (tr.top + tr.bottom) * 0.5f), 7.5f, 7.5f), br);
            br->Release();
        }
        DrawTxt(valStr, fMono_, D2D1::RectF(x + w - 58.0f, y, x + w, y + 26.0f), D2D1::ColorF(0.22f, 0.78f, 1.0f, 1.0f), DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    void Render() {
        EnsureTarget();
        if (!rt_ || !cfg_) return;

        hits_.clear();
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        float W = (float)std::max(1L, rc.right - rc.left);
        float H = (float)std::max(1L, rc.bottom - rc.top);

        rt_->BeginDraw();
        rt_->Clear(D2D1::ColorF(0.055f, 0.082f, 0.145f, 1.0f)); // Deep sleek slate #0E1525

        // ===== Left Sidebar =====
        const float sideW = 186.0f;
        FillRR(D2D1::RectF(0, 0, sideW, H), 0, D2D1::ColorF(0.043f, 0.065f, 0.118f, 1.0f));
        ID2D1SolidColorBrush* divBr = nullptr;
        rt_->CreateSolidColorBrush(D2D1::ColorF(0.16f, 0.22f, 0.34f, 0.9f), &divBr);
        if (divBr) {
            rt_->DrawLine(D2D1::Point2F(sideW, 0), D2D1::Point2F(sideW, H), divBr, 1.0f);
            divBr->Release();
        }

        // Brand badge
        FillRR(D2D1::RectF(16, 18, 46, 48), 10.0f, D2D1::ColorF(0.14f, 0.56f, 0.92f, 0.25f));
        DrawRR(D2D1::RectF(16, 18, 46, 48), 10.0f, D2D1::ColorF(0.22f, 0.74f, 0.97f, 0.85f), 1.2f);
        DrawTxt(L"◈", fHero_, D2D1::RectF(16, 17, 46, 48), D2D1::ColorF(0.28f, 0.82f, 1.0f, 1.0f), DWRITE_TEXT_ALIGNMENT_CENTER);
        DrawTxt(L"LiquidGlass", fTitle_, D2D1::RectF(54, 17, sideW - 10, 35), D2D1::ColorF(0.96f, 0.98f, 1.0f, 1.0f));
        DrawTxt(L"Monitor v2.0", fSmall_, D2D1::RectF(54, 34, sideW - 10, 50), D2D1::ColorF(0.45f, 0.62f, 0.80f, 1.0f));

        // Nav items
        const wchar_t* navTitles[3] = { L"  电脑硬件大全", L"  悬浮窗定制", L"  常规与托盘" };
        const wchar_t* navIcons[3]  = { L"⊞", L"◈", L"⚙" };
        for (int i = 0; i < 3; ++i) {
            D2D1_RECT_F nr = D2D1::RectF(12, 74.0f + i * 44.0f, sideW - 12, 110.0f + i * 44.0f);
            int idx = (int)hits_.size();
            hits_.push_back({ nr, ACT_TAB, i });
            bool sel = (activeTab_ == i);
            bool hov = (idx == hoverIdx_);
            if (sel) {
                FillRR(nr, 10.0f, D2D1::ColorF(0.14f, 0.44f, 0.74f, 0.28f));
                DrawRR(nr, 10.0f, D2D1::ColorF(0.22f, 0.74f, 0.97f, 0.75f), 1.0f);
                FillRR(D2D1::RectF(nr.left + 3, nr.top + 8, nr.left + 6.5f, nr.bottom - 8), 2.0f, D2D1::ColorF(0.22f, 0.78f, 1.0f, 1.0f));
            } else if (hov) {
                FillRR(nr, 10.0f, D2D1::ColorF(0.12f, 0.17f, 0.27f, 0.85f));
            }
            DrawTxt(std::wstring(navIcons[i]) + navTitles[i], fSection_, D2D1::RectF(nr.left + 14, nr.top, nr.right - 8, nr.bottom),
                sel ? D2D1::ColorF(1, 1, 1, 1) : D2D1::ColorF(0.68f, 0.76f, 0.86f, 1.0f));
        }

        // Sidebar footer live status pill
        D2D1_RECT_F footR = D2D1::RectF(14, H - 56, sideW - 14, H - 16);
        FillRR(footR, 10.0f, D2D1::ColorF(0.08f, 0.12f, 0.20f, 1.0f));
        DrawRR(footR, 10.0f, D2D1::ColorF(0.18f, 0.25f, 0.37f, 0.8f), 1.0f);
        D2D1_COLOR_F dotCol = cfg_->showOverlay ? D2D1::ColorF(0.20f, 0.84f, 0.60f, 1.0f) : D2D1::ColorF(0.55f, 0.62f, 0.72f, 1.0f);
        ID2D1SolidColorBrush* dotBr = nullptr;
        rt_->CreateSolidColorBrush(dotCol, &dotBr);
        if (dotBr) {
            rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(footR.left + 16, (footR.top + footR.bottom) * 0.5f), 4.2f, 4.2f), dotBr);
            dotBr->Release();
        }
        DrawTxt(cfg_->showOverlay ? L"悬浮窗运行中" : L"悬浮窗已隐藏", fSmall_, D2D1::RectF(footR.left + 26, footR.top, footR.right - 6, footR.bottom),
            D2D1::ColorF(0.82f, 0.88f, 0.96f, 1.0f));

        // ===== Right Scrollable Content =====
        float cx = sideW + 20.0f;
        float cw = std::max(260.0f, W - sideW - 40.0f);
        rt_->PushAxisAlignedClip(D2D1::RectF(sideW + 1, 0, W, H), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

        float contentH = 0.0f;
        if (activeTab_ == 0) contentH = RenderHardwareTab(cx, 18.0f - scrollY_, cw);
        else if (activeTab_ == 1) contentH = RenderOverlayTab(cx, 18.0f - scrollY_, cw);
        else contentH = RenderGeneralTab(cx, 18.0f - scrollY_, cw);

        maxScrollY_ = std::max(0.0f, contentH - (H - 36.0f));
        if (scrollY_ > maxScrollY_) scrollY_ = maxScrollY_;

        // Scrollbar thumb
        if (maxScrollY_ > 2.0f) {
            float barH = H - 24.0f;
            float thumbH = std::max(32.0f, barH * (H / (contentH + 36.0f)));
            float thumbY = 12.0f + (barH - thumbH) * (scrollY_ / maxScrollY_);
            FillRR(D2D1::RectF(W - 8.0f, thumbY, W - 3.0f, thumbY + thumbH), 2.5f, D2D1::ColorF(0.35f, 0.45f, 0.62f, 0.65f));
        }

        // Toast banner
        if (GetTickCount64() < toastExpireTick_ && !toastMsg_.empty()) {
            D2D1_RECT_F tr = D2D1::RectF(W - 220.0f, H - 52.0f, W - 22.0f, H - 18.0f);
            FillRR(tr, 9.0f, D2D1::ColorF(0.08f, 0.50f, 0.34f, 0.95f));
            DrawRR(tr, 9.0f, D2D1::ColorF(0.24f, 0.86f, 0.62f, 1.0f), 1.0f);
            DrawTxt(toastMsg_, fSmall_, tr, D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        rt_->PopAxisAlignedClip();
        HRESULT hr = rt_->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) SR(rt_);
    }

    float RenderHardwareTab(float x, float y0, float w) {
        float y = y0;
        auto snap = metrics_ ? metrics_->GetSnapshot() : MetricsSnapshot{};

        // Hero Banner
        DrawCard(D2D1::RectF(x, y, x + w, y + 78.0f));
        DrawTxt(hwReport_.computerName.empty() ? L"我的 Windows 电脑" : hwReport_.computerName,
            fHero_, D2D1::RectF(x + 18, y + 12, x + w - 210, y + 40), D2D1::ColorF(1, 1, 1, 1));
        DrawTxt(hwReport_.osName + L" · " + hwReport_.osBuild + L" · 已运行 " + hwReport_.uptimeStr,
            fSmall_, D2D1::RectF(x + 18, y + 44, x + w - 210, y + 66), D2D1::ColorF(0.58f, 0.72f, 0.88f, 1.0f));
        DrawPillButton(D2D1::RectF(x + w - 196, y + 22, x + w - 92, y + 54), L"复制配置", true, ACT_COPY_HW, 0);
        DrawPillButton(D2D1::RectF(x + w - 84, y + 22, x + w - 14, y + 54), L"刷新", false, ACT_REFRESH_HW, 0);
        y += 92.0f;

        // 4 Live KPI Cards
        float gap = 10.0f;
        float kw = (w - gap * 3.0f) * 0.25f;
        struct Kpi { std::wstring title, val, sub; float pct; D2D1_COLOR_F acc; };
        wchar_t b1[32], b2[32], b3[32], b4[48];
        swprintf_s(b1, L"%.0f%%", snap.cpuPercent);
        swprintf_s(b2, L"%.0f%%", snap.gpuPercent);
        swprintf_s(b3, L"%.0f%%", snap.ramPercent);
        swprintf_s(b4, L"%.1f / %.0f GB", snap.ramUsedGB, snap.ramTotalGB);
        Kpi kpis[4] = {
            { L"CPU 实时负载", b1, std::to_wstring(hwReport_.physicalCores) + L"核 " + std::to_wstring(hwReport_.logicalThreads) + L"线程", snap.cpuPercent / 100.0f, D2D1::ColorF(0.22f, 0.74f, 0.97f, 1) },
            { L"GPU 实时负载", b2, hwReport_.gpus.empty() ? L"图形核心" : hwReport_.gpus[0].vendor, snap.gpuPercent / 100.0f, D2D1::ColorF(0.66f, 0.48f, 0.98f, 1) },
            { L"内存实时占用", b3, b4, snap.ramPercent / 100.0f, D2D1::ColorF(0.20f, 0.84f, 0.60f, 1) },
            { L"实时网络下行", SystemMetrics::FormatSpeed(snap.netDownBps), L"↑ " + SystemMetrics::FormatSpeed(snap.netUpBps), 0.4f, D2D1::ColorF(0.98f, 0.68f, 0.24f, 1) }
        };
        for (int i = 0; i < 4; ++i) {
            float kx = x + i * (kw + gap);
            DrawCard(D2D1::RectF(kx, y, kx + kw, y + 86.0f));
            DrawTxt(kpis[i].title, fSmall_, D2D1::RectF(kx + 12, y + 10, kx + kw - 12, y + 26), D2D1::ColorF(0.62f, 0.70f, 0.82f, 1));
            DrawTxt(kpis[i].val, i == 3 ? fTitle_ : fBigNum_, D2D1::RectF(kx + 12, y + 28, kx + kw - 12, y + 56), kpis[i].acc);
            DrawTxt(kpis[i].sub, fSmall_, D2D1::RectF(kx + 12, y + 58, kx + kw - 12, y + 74), D2D1::ColorF(0.55f, 0.64f, 0.76f, 1));
            FillRR(D2D1::RectF(kx + 12, y + 76, kx + kw - 12, y + 80), 2.0f, D2D1::ColorF(0.16f, 0.22f, 0.34f, 1));
            FillRR(D2D1::RectF(kx + 12, y + 76, kx + 12 + (kw - 24) * std::clamp(kpis[i].pct, 0.03f, 1.0f), y + 80), 2.0f, kpis[i].acc);
        }
        y += 100.0f;

        // CPU Card
        DrawCard(D2D1::RectF(x, y, x + w, y + 126.0f));
        DrawTxt(L"处理器 · CPU", fTitle_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), D2D1::ColorF(0.22f, 0.78f, 1.0f, 1));
        wchar_t specBuf[128], cacheBuf[128];
        swprintf_s(specBuf, L"%d 物理核心 / %d 逻辑线程   ·   基准频率 %d MHz", hwReport_.physicalCores, hwReport_.logicalThreads, hwReport_.baseMHz);
        swprintf_s(cacheBuf, L"L1 %d KB   ·   L2 %d KB   ·   L3 %.1f MB", hwReport_.l1CacheKB, hwReport_.l2CacheKB, hwReport_.l3CacheKB / 1024.0);
        DrawKVRow(x + 16, y + 36, w - 32, L"处理器型号", hwReport_.cpuBrand);
        DrawKVRow(x + 16, y + 58, w - 32, L"核心与频率", specBuf);
        DrawKVRow(x + 16, y + 80, w - 32, L"三级缓存", cacheBuf);
        DrawKVRow(x + 16, y + 102, w - 32, L"扩展指令集", hwReport_.isaFeatures, D2D1::ColorF(0.56f, 0.84f, 1.0f, 1));
        y += 138.0f;

        // GPU & Displays Card
        int gpuLines = std::max(1, (int)hwReport_.gpus.size()) * 2 + (int)hwReport_.monitors.size();
        float gpuCardH = 44.0f + gpuLines * 22.0f + 10.0f;
        DrawCard(D2D1::RectF(x, y, x + w, y + gpuCardH));
        DrawTxt(L"显卡与显示器 · GPU & Display", fTitle_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), D2D1::ColorF(0.72f, 0.56f, 1.0f, 1));
        float gy = y + 36.0f;
        for (size_t i = 0; i < hwReport_.gpus.size(); ++i) {
            const auto& g = hwReport_.gpus[i];
            DrawKVRow(x + 16, gy, w - 32, L"显卡 #" + std::to_wstring(i + 1), g.name + L"  [" + g.vendor + L"]");
            gy += 22.0f;
            wchar_t det[256];
            swprintf_s(det, L"专用显存 %.1f GB   ·   共享内存 %.1f GB", g.vramGB, g.sharedGB);
            std::wstring detS = det;
            if (g.tempC >= 0) detS += L"   ·   温度 " + std::to_wstring(g.tempC) + L"°C";
            if (g.powerW >= 0) detS += L"   ·   功耗 " + std::to_wstring(g.powerW) + L"W";
            if (g.gpuClockMHz > 0) detS += L"   ·   " + std::to_wstring(g.gpuClockMHz) + L" MHz";
            DrawKVRow(x + 16, gy, w - 32, L"显存与传感", detS, D2D1::ColorF(0.78f, 0.72f, 1.0f, 1));
            gy += 22.0f;
        }
        for (size_t i = 0; i < hwReport_.monitors.size(); ++i) {
            const auto& m = hwReport_.monitors[i];
            wchar_t mb[128];
            swprintf_s(mb, L"%d × %d   @ %d Hz   (%d-bit)%s", m.width, m.height, m.refreshHz, m.bpp, m.primary ? L"  [主屏]" : L"");
            DrawKVRow(x + 16, gy, w - 32, L"显示器 #" + std::to_wstring(i + 1), mb);
            gy += 22.0f;
        }
        y += gpuCardH + 12.0f;

        // Memory & SMBIOS Slots Card
        int slotCount = (int)hwReport_.memSlots.size();
        float memCardH = 88.0f + slotCount * 22.0f;
        DrawCard(D2D1::RectF(x, y, x + w, y + memCardH));
        DrawTxt(L"内存与插槽 · Memory (SMBIOS)", fTitle_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), D2D1::ColorF(0.20f, 0.86f, 0.62f, 1));
        wchar_t ramLine[160];
        swprintf_s(ramLine, L"物理内存 %.1f GB (已用 %.1f GB / 可用 %.1f GB)   ·   虚拟提交上限 %.1f GB",
            hwReport_.ramTotalGB, hwReport_.ramUsedGB, hwReport_.ramAvailGB, hwReport_.pageTotalGB);
        DrawKVRow(x + 16, y + 36, w - 32, L"内存概况", ramLine);
        float my = y + 60.0f;
        if (slotCount == 0) {
            DrawKVRow(x + 16, my, w - 32, L"内存条信息", L"未读取到 SMBIOS 插槽详情");
        } else {
            for (const auto& sl : hwReport_.memSlots) {
                wchar_t sb[220];
                swprintf_s(sb, L"%.0f GB  %s  %u MT/s   %s  %s",
                    sl.sizeMB / 1024.0, sl.type.c_str(), sl.speedMTs, sl.manufacturer.c_str(), sl.partNumber.c_str());
                DrawKVRow(x + 16, my, w - 32, sl.locator.empty() ? L"插槽" : sl.locator, sb);
                my += 22.0f;
            }
        }
        y += memCardH + 12.0f;

        // Motherboard & BIOS Card
        DrawCard(D2D1::RectF(x, y, x + w, y + 106.0f));
        DrawTxt(L"主板与固件 · Motherboard & BIOS", fTitle_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), D2D1::ColorF(0.98f, 0.72f, 0.26f, 1));
        DrawKVRow(x + 16, y + 36, w - 32, L"主板型号", (hwReport_.boardManufacturer + L" " + hwReport_.boardProduct));
        DrawKVRow(x + 16, y + 58, w - 32, L"整机型号", (hwReport_.sysManufacturer + L" " + hwReport_.sysProduct));
        DrawKVRow(x + 16, y + 80, w - 32, L"BIOS 版本", hwReport_.biosVendor + L" " + hwReport_.biosVersion + L"  (" + hwReport_.biosDate + L")");
        y += 118.0f;

        // Storage Card
        float stH = 44.0f + hwReport_.physicalDisks.size() * 22.0f + hwReport_.volumes.size() * 34.0f + 12.0f;
        DrawCard(D2D1::RectF(x, y, x + w, y + stH));
        DrawTxt(L"存储磁盘与分区 · Storage", fTitle_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), D2D1::ColorF(0.96f, 0.46f, 0.58f, 1));
        float sy = y + 36.0f;
        for (size_t i = 0; i < hwReport_.physicalDisks.size(); ++i) {
            DrawKVRow(x + 16, sy, w - 32, L"物理硬盘 #" + std::to_wstring(i + 1), hwReport_.physicalDisks[i]);
            sy += 22.0f;
        }
        for (const auto& v : hwReport_.volumes) {
            wchar_t vl[160];
            swprintf_s(vl, L"%s (%s · %s)   已用 %.1f GB / 总计 %.1f GB   剩余 %.1f GB",
                v.root.c_str(), v.label.c_str(), v.fs.c_str(), v.usedGB, v.totalGB, v.freeGB);
            DrawTxt(vl, fSmall_, D2D1::RectF(x + 16, sy, x + w - 16, sy + 18), D2D1::ColorF(0.86f, 0.90f, 0.98f, 1));
            FillRR(D2D1::RectF(x + 16, sy + 20, x + w - 16, sy + 26), 3.0f, D2D1::ColorF(0.16f, 0.22f, 0.34f, 1));
            D2D1_COLOR_F bc = v.usedRatio > 0.88f ? D2D1::ColorF(0.96f, 0.36f, 0.46f, 1) : D2D1::ColorF(0.22f, 0.76f, 0.96f, 1);
            FillRR(D2D1::RectF(x + 16, sy + 20, x + 16 + (w - 32) * std::clamp(v.usedRatio, 0.02f, 1.0f), sy + 26), 3.0f, bc);
            sy += 34.0f;
        }
        y += stH + 12.0f;

        // Network & Power Card
        float netH = 68.0f + std::max(1, (int)hwReport_.networks.size()) * 22.0f + 12.0f;
        DrawCard(D2D1::RectF(x, y, x + w, y + netH));
        DrawTxt(L"网络与电源 · Network & Power", fTitle_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), D2D1::ColorF(0.32f, 0.86f, 0.96f, 1));
        float ny = y + 36.0f;
        for (const auto& n : hwReport_.networks) {
            DrawKVRow(x + 16, ny, w - 32, n.name, n.ipv4 + L"   ·   " + n.linkSpeed + L"   ·   MAC " + n.mac + L"   (" + n.desc + L")");
            ny += 22.0f;
        }
        DrawKVRow(x + 16, ny + 4.0f, w - 32, L"电源状态", hwReport_.powerSummary, D2D1::ColorF(0.34f, 0.88f, 0.56f, 1));
        y += netH + 20.0f;

        return y - y0;
    }

    float RenderOverlayTab(float x, float y0, float w) {
        float y = y0;

        // Card 1: 5 Shapes
        DrawCard(D2D1::RectF(x, y, x + w, y + 114.0f));
        DrawTxt(L"悬浮窗形态（点击即时变形切换）", fTitle_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), D2D1::ColorF(0.95f, 0.98f, 1.0f, 1));
        const wchar_t* sNames[5] = { L"▦ 圆角卡片", L"▭ 极简胶囊", L"◉ 悬浮圆球", L"⊞ 紧凑方砖", L"▮ 竖向侧边" };
        float sw = (w - 32 - 32) / 5.0f;
        for (int i = 0; i < 5; ++i) {
            D2D1_RECT_F sr = D2D1::RectF(x + 16 + i * (sw + 8), y + 42, x + 16 + i * (sw + 8) + sw, y + 98);
            DrawPillButton(sr, sNames[i], (int)cfg_->shape == i, ACT_SHAPE, i);
        }
        y += 126.0f;

        // Card 2: Text Outline & Adaptive Color (User specifically requested Black-on-White & White-on-Black outline options!)
        DrawCard(D2D1::RectF(x, y, x + w, y + 158.0f));
        DrawTxt(L"文字描边与背景配色适应", fTitle_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), D2D1::ColorF(0.22f, 0.78f, 1.0f, 1));
        DrawTxt(L"文字描边模式（解决纯黑 / 纯白 / 复杂壁纸下的文字清晰度）", fSmall_, D2D1::RectF(x + 16, y + 34, x + w - 16, y + 52), D2D1::ColorF(0.58f, 0.68f, 0.80f, 1));
        const wchar_t* oNames[4] = { L"自动反色描边", L"关闭描边", L"白字包黑边", L"黑字包白边" };
        float ow = (w - 32 - 24) / 4.0f;
        for (int i = 0; i < 4; ++i) {
            D2D1_RECT_F orr = D2D1::RectF(x + 16 + i * (ow + 8), y + 56, x + 16 + i * (ow + 8) + ow, y + 90);
            DrawPillButton(orr, oNames[i], (int)cfg_->textOutlineMode == i, ACT_OUTLINE, i, D2D1::ColorF(0.68f, 0.50f, 1.0f, 1));
        }

        DrawTxt(L"背景明暗适应", fSmall_, D2D1::RectF(x + 16, y + 96, x + w - 16, y + 114), D2D1::ColorF(0.58f, 0.68f, 0.80f, 1));
        const wchar_t* tNames[3] = { L"自动自适应背景亮度", L"固定浅色背景 (深字)", L"固定深色背景 (浅字)" };
        float tw = (w - 32 - 16) / 3.0f;
        for (int i = 0; i < 3; ++i) {
            D2D1_RECT_F tr = D2D1::RectF(x + 16 + i * (tw + 8), y + 116, x + 16 + i * (tw + 8) + tw, y + 146);
            DrawPillButton(tr, tNames[i], (int)cfg_->themeMode == i, ACT_THEME, i);
        }
        y += 170.0f;

        // Card 3: Optical Sliders & Shadow / Behavior Toggles
        DrawCard(D2D1::RectF(x, y, x + w, y + 210.0f));
        DrawTxt(L"液态玻璃光学与悬浮行为", fTitle_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), D2D1::ColorF(0.95f, 0.98f, 1.0f, 1));

        wchar_t bSc[32], bTr[32], bRf[32];
        swprintf_s(bSc, L"%.0f%%", cfg_->scale * 100.0f);
        swprintf_s(bTr, L"%.0f%%", cfg_->transparency * 100.0f);
        swprintf_s(bRf, L"%.0f", cfg_->refraction);
        DrawSlider(0, x + 16, y + 38, w - 32, L"缩放大小", (cfg_->scale - 0.65f) / 1.35f, bSc);
        DrawSlider(1, x + 16, y + 70, w - 32, L"玻璃通透度", cfg_->transparency, bTr);
        DrawSlider(2, x + 16, y + 102, w - 32, L"折射强度", cfg_->refraction / 120.0f, bRf);

        float halfW = (w - 44) * 0.5f;
        DrawToggleRow(x + 16, y + 136, halfW, L"始终置顶", cfg_->alwaysOnTop, 1);
        DrawToggleRow(x + 28 + halfW, y + 136, halfW, L"桌面靠边自动隐藏", cfg_->edgeAutoHide, 2);
        DrawToggleRow(x + 16, y + 170, halfW, L"悬浮窗微接触阴影 (默认关)", cfg_->enableShadow, 3);
        DrawToggleRow(x + 28 + halfW, y + 170, halfW, L"鼠标穿透锁定 (托盘可解)", cfg_->clickThrough, 4);
        y += 222.0f;

        // Card 4: Built-in Metrics Grid
        DrawCard(D2D1::RectF(x, y, x + w, y + 156.0f));
        DrawTxt(L"内置监控模块（点击即实时增减）", fTitle_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), D2D1::ColorF(0.20f, 0.86f, 0.62f, 1));
        struct ModItem { const wchar_t* name; bool on; int id; };
        ModItem mods[9] = {
            { L"CPU 负载", cfg_->showCpu, 10 }, { L"GPU 负载", cfg_->showGpu, 11 }, { L"内存占用", cfg_->showRam, 12 },
            { L"下载网速", cfg_->showNetDown, 13 }, { L"上传网速", cfg_->showNetUp, 14 }, { L"磁盘活动", cfg_->showDisk, 15 },
            { L"电池电量", cfg_->showBattery, 16 }, { L"实时时钟", cfg_->showClock, 17 }, { L"Ping 延迟", cfg_->showPing, 18 }
        };
        float mw = (w - 32 - 16) / 3.0f;
        for (int i = 0; i < 9; ++i) {
            int col = i % 3, row = i / 3;
            D2D1_RECT_F mr = D2D1::RectF(x + 16 + col * (mw + 8), y + 40 + row * 36, x + 16 + col * (mw + 8) + mw, y + 70 + row * 36);
            DrawPillButton(mr, std::wstring(mods[i].on ? L"✓ " : L"+ ") + mods[i].name, mods[i].on, ACT_TOGGLE, mods[i].id, D2D1::ColorF(0.20f, 0.84f, 0.60f, 1));
        }
        y += 168.0f;

        // Card 5: Ping host & Custom CMD Modules
        float cmH = 160.0f + cfg_->customModules.size() * 28.0f;
        DrawCard(D2D1::RectF(x, y, x + w, y + cmH));
        DrawTxt(L"Ping 地址与自定义命令模块", fTitle_, D2D1::RectF(x + 16, y + 10, x + w - 16, y + 32), D2D1::ColorF(0.95f, 0.60f, 0.88f, 1));
        DrawTxt(L"Ping 主机：", fSmall_, D2D1::RectF(x + 16, y + 40, x + 92, y + 64), D2D1::ColorF(0.75f, 0.82f, 0.92f, 1));
        DrawTxt(L"名称：", fSmall_, D2D1::RectF(x + 16, y + 76, x + 64, y + 100), D2D1::ColorF(0.75f, 0.82f, 0.92f, 1));
        DrawTxt(L"单位：", fSmall_, D2D1::RectF(x + 206, y + 76, x + 252, y + 100), D2D1::ColorF(0.75f, 0.82f, 0.92f, 1));
        DrawTxt(L"命令：", fSmall_, D2D1::RectF(x + 16, y + 112, x + 64, y + 136), D2D1::ColorF(0.75f, 0.82f, 0.92f, 1));

        // Position native EDIT controls cleanly inside the card
        auto posEdit = [&](HWND e, float ex, float ey, float ew, float eh) {
            if (!e) return;
            bool inView = (ey > -10 && ey < 700);
            ShowWindow(e, inView ? SW_SHOW : SW_HIDE);
            if (inView) MoveWindow(e, (int)ex, (int)ey, (int)ew, (int)eh, TRUE);
        };
        posEdit(hEditPing_,  x + 94,  y + 40, 180, 24);
        posEdit(hEditCName_, x + 66,  y + 76, 130, 24);
        posEdit(hEditCUnit_, x + 254, y + 76, 86,  24);
        posEdit(hEditCCmd_,  x + 66,  y + 112, w - 168, 24);
        DrawPillButton(D2D1::RectF(x + w - 92, y + 110, x + w - 16, y + 138), L"+ 添加", true, ACT_ADD_CUSTOM, 0);

        float cy = y + 148.0f;
        for (size_t i = 0; i < cfg_->customModules.size(); ++i) {
            const auto& cm = cfg_->customModules[i];
            DrawTxt(cm.name + L"  [" + cm.command + L"] " + cm.unit, fSmall_, D2D1::RectF(x + 20, cy, x + w - 84, cy + 24), D2D1::ColorF(0.86f, 0.90f, 0.96f, 1));
            DrawPillButton(D2D1::RectF(x + w - 76, cy + 1, x + w - 16, cy + 23), L"删除", false, ACT_DEL_CUSTOM, (int)i, D2D1::ColorF(0.96f, 0.36f, 0.46f, 1));
            cy += 28.0f;
        }
        y += cmH + 24.0f;
        return y - y0;
    }

    float RenderGeneralTab(float x, float y0, float w) {
        float y = y0;

        // Close behavior card
        DrawCard(D2D1::RectF(x, y, x + w, y + 134.0f));
        DrawTxt(L"关闭主面板窗口时的行为", fTitle_, D2D1::RectF(x + 16, y + 12, x + w - 16, y + 34), D2D1::ColorF(0.22f, 0.78f, 1.0f, 1));
        DrawTxt(L"选择点击本窗口右上角「×」后是隐藏到系统托盘，还是直接退出程序：", fSmall_, D2D1::RectF(x + 16, y + 38, x + w - 16, y + 58), D2D1::ColorF(0.60f, 0.68f, 0.80f, 1));
        float bw = (w - 44) * 0.5f;
        DrawPillButton(D2D1::RectF(x + 16, y + 66, x + 16 + bw, y + 114), L"最小化隐藏到任务栏托盘（推荐）", cfg_->closeToTray, ACT_CLOSE_MODE, 1);
        DrawPillButton(D2D1::RectF(x + 28 + bw, y + 66, x + 28 + bw * 2, y + 114), L"关闭窗口时直接退出程序", !cfg_->closeToTray, ACT_CLOSE_MODE, 0);
        y += 148.0f;

        // Startup & Tray quick actions card
        DrawCard(D2D1::RectF(x, y, x + w, y + 178.0f));
        DrawTxt(L"启动与快捷控制", fTitle_, D2D1::RectF(x + 16, y + 12, x + w - 16, y + 34), D2D1::ColorF(0.95f, 0.98f, 1.0f, 1));
        DrawToggleRow(x + 16, y + 42, w - 32, L"Windows 开机自动启动（静默启动到托盘与悬浮窗）", cfg_->autoStart, 5);
        DrawToggleRow(x + 16, y + 80, w - 32, L"显示桌面液态玻璃悬浮窗", cfg_->showOverlay, 6);

        DrawPillButton(D2D1::RectF(x + 16, y + 124, x + 196, y + 160), L"重置悬浮窗位置与大小", false, ACT_RESET_POS, 0);
        DrawPillButton(D2D1::RectF(x + 210, y + 124, x + 360, y + 160), L"彻底退出程序", true, ACT_EXIT, 0, D2D1::ColorF(0.96f, 0.34f, 0.44f, 1));
        y += 192.0f;

        // Tips card
        DrawCard(D2D1::RectF(x, y, x + w, y + 118.0f));
        DrawTxt(L"实用小贴士", fTitle_, D2D1::RectF(x + 16, y + 12, x + w - 16, y + 34), D2D1::ColorF(0.20f, 0.86f, 0.62f, 1));
        DrawTxt(L"• 双击右下角系统托盘图标可随时唤出本硬件信息与设置面板；右键托盘图标可直接退出程序。", fSmall_, D2D1::RectF(x + 16, y + 40, x + w - 16, y + 60), D2D1::ColorF(0.75f, 0.82f, 0.92f, 1));
        DrawTxt(L"• 在悬浮窗上按住 Ctrl + 鼠标滚轮 可快捷缩放大小；拖动到屏幕左/右/上边缘可自动磁吸隐藏。", fSmall_, D2D1::RectF(x + 16, y + 62, x + w - 16, y + 82), D2D1::ColorF(0.75f, 0.82f, 0.92f, 1));
        DrawTxt(L"• 悬浮窗默认关闭背景大阴影，并支持「自动反色描边 / 白字包黑边 / 黑字包白边」，在任意壁纸下都清晰锐利。", fSmall_, D2D1::RectF(x + 16, y + 84, x + w - 16, y + 104), D2D1::ColorF(0.75f, 0.82f, 0.92f, 1));
        y += 136.0f;

        return y - y0;
    }

    void ApplySliderDrag(int slot, float mouseX) {
        if (!cfg_ || slot < 0 || slot > 2) return;
        float left = sliderRects_[slot].left + 8.0f;
        float right = sliderRects_[slot].right - 8.0f;
        float r = std::clamp((mouseX - left) / std::max(1.0f, right - left), 0.0f, 1.0f);
        if (slot == 0) cfg_->scale = 0.65f + r * 1.35f;
        else if (slot == 1) cfg_->transparency = r;
        else if (slot == 2) cfg_->refraction = r * 120.0f;
        cfg_->Save();
        if (onChanged_) onChanged_(false);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void CopyReportToClipboard() {
        std::wstring text = hwReport_.FormatClipboardReport();
        if (OpenClipboard(hwnd_)) {
            EmptyClipboard();
            size_t bytes = (text.size() + 1) * sizeof(wchar_t);
            HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (hMem) {
                memcpy(GlobalLock(hMem), text.c_str(), bytes);
                GlobalUnlock(hMem);
                SetClipboardData(CF_UNICODETEXT, hMem);
            }
            CloseClipboard();
        }
        toastMsg_ = L"✓ 已复制硬件配置报告";
        toastExpireTick_ = GetTickCount64() + 2400;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void HandleClick(const HitRect& hr, float mx) {
        if (!cfg_) return;
        bool shapeChanged = false;
        switch (hr.kind) {
            case ACT_TAB:
                activeTab_ = hr.param;
                scrollY_ = 0.0f;
                SyncChildEditVisibility();
                break;
            case ACT_COPY_HW:
                CopyReportToClipboard();
                return;
            case ACT_REFRESH_HW:
                hwReport_ = HardwareInspector::ReadAll();
                toastMsg_ = L"✓ 硬件信息已刷新";
                toastExpireTick_ = GetTickCount64() + 1800;
                break;
            case ACT_SHAPE:
                cfg_->shape = (WidgetShape)hr.param;
                shapeChanged = true;
                break;
            case ACT_THEME:
                cfg_->themeMode = (ThemeMode)hr.param;
                break;
            case ACT_OUTLINE:
                cfg_->textOutlineMode = (TextOutlineMode)hr.param;
                break;
            case ACT_SLIDER:
                activeSlider_ = hr.param;
                SetCapture(hwnd_);
                ApplySliderDrag(activeSlider_, mx);
                return;
            case ACT_TOGGLE:
                switch (hr.param) {
                    case 1: cfg_->alwaysOnTop = !cfg_->alwaysOnTop; break;
                    case 2: cfg_->edgeAutoHide = !cfg_->edgeAutoHide; break;
                    case 3: cfg_->enableShadow = !cfg_->enableShadow; break;
                    case 4: cfg_->clickThrough = !cfg_->clickThrough; break;
                    case 5:
                        cfg_->autoStart = !cfg_->autoStart;
                        AppConfig::ApplyAutoStart(cfg_->autoStart);
                        break;
                    case 6: cfg_->showOverlay = !cfg_->showOverlay; break;
                    case 10: cfg_->showCpu = !cfg_->showCpu; break;
                    case 11: cfg_->showGpu = !cfg_->showGpu; break;
                    case 12: cfg_->showRam = !cfg_->showRam; break;
                    case 13: cfg_->showNetDown = !cfg_->showNetDown; break;
                    case 14: cfg_->showNetUp = !cfg_->showNetUp; break;
                    case 15: cfg_->showDisk = !cfg_->showDisk; break;
                    case 16: cfg_->showBattery = !cfg_->showBattery; break;
                    case 17: cfg_->showClock = !cfg_->showClock; break;
                    case 18: cfg_->showPing = !cfg_->showPing; break;
                }
                break;
            case ACT_ADD_CUSTOM: {
                wchar_t nb[64]{}, cb[256]{}, ub[32]{};
                GetWindowTextW(hEditCName_, nb, 64);
                GetWindowTextW(hEditCCmd_, cb, 256);
                GetWindowTextW(hEditCUnit_, ub, 32);
                if (wcslen(nb) > 0 && wcslen(cb) > 0) {
                    CustomModule cm;
                    cm.name = nb; cm.command = cb; cm.unit = ub;
                    cm.intervalSec = 5; cm.enabled = true;
                    cfg_->customModules.push_back(cm);
                    SetWindowTextW(hEditCName_, L"");
                    SetWindowTextW(hEditCCmd_, L"");
                    SetWindowTextW(hEditCUnit_, L"");
                    toastMsg_ = L"✓ 已添加自定义模块";
                    toastExpireTick_ = GetTickCount64() + 1800;
                }
                break;
            }
            case ACT_DEL_CUSTOM:
                if (hr.param >= 0 && hr.param < (int)cfg_->customModules.size()) {
                    cfg_->customModules.erase(cfg_->customModules.begin() + hr.param);
                }
                break;
            case ACT_CLOSE_MODE:
                cfg_->closeToTray = (hr.param != 0);
                break;
            case ACT_RESET_POS:
                if (onResetPos_) onResetPos_();
                toastMsg_ = L"✓ 已重置悬浮窗位置";
                toastExpireTick_ = GetTickCount64() + 1800;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            case ACT_EXIT:
                if (onExit_) onExit_();
                return;
            default:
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
                self->InitGraphics();
                SetTimer(hwnd, 901, 1000, nullptr);
                return 0;
            case WM_GETMINMAXINFO: {
                auto* mmi = (MINMAXINFO*)lp;
                mmi->ptMinTrackSize.x = 760;
                mmi->ptMinTrackSize.y = 560;
                return 0;
            }
            case WM_SIZE:
                if (self->rt_) {
                    self->rt_->Resize(D2D1::SizeU(LOWORD(lp), HIWORD(lp)));
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            case WM_TIMER:
                if (wp == 901 && IsWindowVisible(hwnd)) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            case WM_CTLCOLOREDIT: {
                HDC hdc = (HDC)wp;
                SetTextColor(hdc, RGB(236, 244, 255));
                SetBkColor(hdc, RGB(15, 23, 42));
                return (LRESULT)self->editBgBrush_;
            }
            case WM_COMMAND:
                if (LOWORD(wp) == 4001 && HIWORD(wp) == EN_KILLFOCUS && self->cfg_) {
                    wchar_t buf[128] = {0};
                    GetWindowTextW(self->hEditPing_, buf, 128);
                    if (wcslen(buf) > 0) {
                        self->cfg_->pingHost = buf;
                        self->cfg_->Save();
                        if (self->onChanged_) self->onChanged_(false);
                    }
                }
                return 0;
            case WM_MOUSEWHEEL: {
                int delta = GET_WHEEL_DELTA_WPARAM(wp);
                self->scrollY_ = std::clamp(self->scrollY_ - (delta / 120.0f) * 48.0f, 0.0f, self->maxScrollY_);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            case WM_MOUSEMOVE: {
                float mx = (float)GET_X_LPARAM(lp);
                float my = (float)GET_Y_LPARAM(lp);
                if (self->activeSlider_ >= 0) {
                    self->ApplySliderDrag(self->activeSlider_, mx);
                    return 0;
                }
                int found = -1;
                for (int i = (int)self->hits_.size() - 1; i >= 0; --i) {
                    const auto& r = self->hits_[i].rect;
                    if (mx >= r.left && mx <= r.right && my >= r.top && my <= r.bottom) {
                        found = i;
                        break;
                    }
                }
                if (found != self->hoverIdx_) {
                    self->hoverIdx_ = found;
                    SetCursor(LoadCursorW(nullptr, found >= 0 ? IDC_HAND : IDC_ARROW));
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            case WM_LBUTTONDOWN: {
                float mx = (float)GET_X_LPARAM(lp);
                float my = (float)GET_Y_LPARAM(lp);
                for (int i = (int)self->hits_.size() - 1; i >= 0; --i) {
                    const auto& r = self->hits_[i].rect;
                    if (mx >= r.left && mx <= r.right && my >= r.top && my <= r.bottom) {
                        self->HandleClick(self->hits_[i], mx);
                        break;
                    }
                }
                return 0;
            }
            case WM_LBUTTONUP:
                if (self->activeSlider_ >= 0) {
                    self->activeSlider_ = -1;
                    ReleaseCapture();
                }
                return 0;
            case WM_PAINT: {
                PAINTSTRUCT ps;
                BeginPaint(hwnd, &ps);
                self->Render();
                EndPaint(hwnd, &ps);
                return 0;
            }
            case WM_CLOSE:
                if (self->cfg_ && self->cfg_->closeToTray) {
                    ShowWindow(hwnd, SW_HIDE);
                    if (self->onHideToTray_) self->onHideToTray_();
                } else {
                    if (self->onExit_) self->onExit_();
                }
                return 0;
            case WM_DESTROY:
                KillTimer(hwnd, 901);
                self->ReleaseGraphics();
                self->hwnd_ = nullptr;
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};
