#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <chrono>
#include <cmath>
#include <algorithm>
#include <random>

#include "config.h"
#include "physics.h"
#include "metrics.h"
#include "renderer.h"
#include "dashboard_ui.h"

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

static constexpr UINT WM_TRAYICON = WM_APP + 101;

enum MenuCmd {
    CMD_DASHBOARD = 2001,
    CMD_TOGGLE_OVERLAY,
    CMD_SHAPE_CARD,
    CMD_SHAPE_CAPSULE,
    CMD_SHAPE_ORB,
    CMD_SHAPE_TILE,
    CMD_SHAPE_VCAPSULE,
    CMD_OUTLINE,
    CMD_AUTOHIDE,
    CMD_CLAMP_SCREEN,
    CMD_LOCK_POS,
    CMD_TOPMOST,
    CMD_CLICKTHROUGH,
    CMD_AUTOSTART,
    CMD_RESET_POS,
    CMD_EXIT
};

struct AppState {
    HINSTANCE hInst = nullptr;
    HWND hwnd = nullptr;
    AppConfig cfg;
    JellyPhysics phys;
    SystemMetrics metrics;
    GlassRenderer renderer;
    DashboardWindow dashboard;
    NOTIFYICONDATAW nid{};

    float dpi = 1.0f;
    int glassW = 234;
    int glassH = 180;
    int winW = 302;
    int winH = 248;

    float anchorX = 120.0f;
    float anchorY = 120.0f;
    int curWinX = 86;
    int curWinY = 86;

    bool dragging = false;
    bool resizing = false;
    bool clickPending = false;
    POINT dragStartCursor{};
    float dragStartAnchorX = 0.0f;
    float dragStartAnchorY = 0.0f;
    float resizeStartScale = 1.0f;
    POINT prevDragCursor{};
    ULONGLONG prevDragTick = 0;
    ULONGLONG dragStartTick = 0;
    int dragSecondsCounted = 0;
    float lastDragVx = 0.0f;
    float lastDragVy = 0.0f;

    // Prank mode runtime state (never persisted as permanent scale/pos)
    int prankClickCount = 0;
    bool prankMegaActive = false;
    ULONGLONG prankMegaEndTick = 0;
    float prankSavedScale = 1.0f;
    float prankSavedAnchorX = 120.0f;
    float prankSavedAnchorY = 120.0f;
    WidgetShape prankSavedShape = WidgetShape::Card;
    bool prankExitActive = false;
    int prankExitStep = 0;
    ULONGLONG prankExitNextTick = 0;
    std::mt19937 rng{ (unsigned int)(GetTickCount64() ^ 0x5F3759DFu) };

    float mouseLocalX = 0.0f;
    float mouseLocalY = 0.0f;
    bool trackingLeave = false;

    DockEdge dockEdge = DockEdge::None;
    ULONGLONG hoverLeaveTick = 0;
    bool isTucked = false;

    void UpdateDpi() {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        auto fn = (GetDpiForWindowFn)GetProcAddress(u32, "GetDpiForWindow");
        UINT d = fn ? fn(hwnd) : 96;
        dpi = std::max(1.0f, d / 96.0f);
    }

    RECT GetCurrentMonitorWorkArea() const {
        POINT pt{ (LONG)anchorX + glassW / 2, (LONG)anchorY + glassH / 2 };
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(MONITORINFO);
        GetMonitorInfoW(mon, &mi);
        return mi.rcWork;
    }

    void ClampAnchorToWorkArea() {
        RECT wa = GetCurrentMonitorWorkArea();
        float minX = (float)wa.left;
        float maxX = std::max(minX, (float)(wa.right - glassW));
        float minY = (float)wa.top;
        float maxY = std::max(minY, (float)(wa.bottom - glassH));
        anchorX = std::clamp(anchorX, minX, maxX);
        anchorY = std::clamp(anchorY, minY, maxY);
    }

    void DetectDockEdge() {
        if (cfg.clampToScreen) {
            ClampAnchorToWorkArea();
            dockEdge = DockEdge::None;
            isTucked = false;
            phys.hideTarget = 0.0f;
            return;
        }
        if (!cfg.edgeAutoHide) {
            dockEdge = DockEdge::None;
            isTucked = false;
            phys.hideTarget = 0.0f;
            return;
        }
        RECT wa = GetCurrentMonitorWorkArea();
        int snapDist = (int)(26 * dpi);
        if (anchorX <= wa.left + snapDist) {
            dockEdge = DockEdge::Left;
            anchorX = (float)wa.left;
        } else if (anchorX + glassW >= wa.right - snapDist) {
            dockEdge = DockEdge::Right;
            anchorX = (float)(wa.right - glassW);
        } else if (anchorY <= wa.top + snapDist) {
            dockEdge = DockEdge::Top;
            anchorY = (float)wa.top;
        } else {
            dockEdge = DockEdge::None;
            isTucked = false;
            phys.hideTarget = 0.0f;
        }
    }

    void JumpToRandomPosition() {
        RECT wa = GetCurrentMonitorWorkArea();
        int maxX = std::max((int)wa.left, (int)wa.right - glassW);
        int maxY = std::max((int)wa.top, (int)wa.bottom - glassH);
        std::uniform_int_distribution<int> distX((int)wa.left, maxX);
        std::uniform_int_distribution<int> distY((int)wa.top, maxY);

        float newX = anchorX;
        float newY = anchorY;
        for (int i = 0; i < 6; ++i) {
            float candX = (float)distX(rng);
            float candY = (float)distY(rng);
            float dx = candX - anchorX;
            float dy = candY - anchorY;
            if (std::sqrt(dx * dx + dy * dy) >= 120.0f * dpi || i == 5) {
                newX = candX;
                newY = candY;
                break;
            }
        }
        anchorX = newX;
        anchorY = newY;
        dockEdge = DockEdge::None;
        isTucked = false;
        phys.hideTarget = 0.0f;
        phys.TriggerMorphPop();
        ApplyWindowLayout(true);
    }

    void TriggerMegaGrow(ULONGLONG durationMs = 2000ULL) {
        if (prankMegaActive) return;
        prankSavedScale = cfg.scale;
        prankSavedAnchorX = anchorX;
        prankSavedAnchorY = anchorY;
        prankSavedShape = cfg.shape;

        dragging = false;
        resizing = false;
        clickPending = false;
        ReleaseCapture();

        if (cfg.prankUseCard) {
            cfg.shape = WidgetShape::Card;
        }

        auto snap = metrics.GetSnapshot();
        AppConfig baseCfg = cfg;
        baseCfg.scale = 1.0f;
        int baseW = 234, baseH = 180;
        renderer.ComputeGlassLogicalSize(baseCfg, snap, baseW, baseH);
        float pxBaseW = std::max(1.0f, baseW * dpi);
        float pxBaseH = std::max(1.0f, baseH * dpi);

        RECT wa = GetCurrentMonitorWorkArea();
        float availW = std::max(200.0f, (float)(wa.right - wa.left));
        float availH = std::max(200.0f, (float)(wa.bottom - wa.top));

        // Grow until touching either top/bottom or left/right edges of the work area
        float megaScale = std::min(availW / pxBaseW, availH / pxBaseH);
        megaScale = std::clamp(megaScale, 1.5f, 10.0f);

        cfg.scale = megaScale;
        dockEdge = DockEdge::None;
        isTucked = false;
        phys.hideTarget = 0.0f;
        prankMegaActive = true;
        prankMegaEndTick = GetTickCount64() + durationMs;

        int megaW = (int)std::round(baseW * megaScale * dpi);
        int megaH = (int)std::round(baseH * megaScale * dpi);
        anchorX = wa.left + (availW - megaW) * 0.5f;
        anchorY = wa.top + (availH - megaH) * 0.5f;

        phys.TriggerMorphPop();
        ApplyWindowLayout(true);
    }

    void EndMegaGrowIfDue() {
        if (!prankMegaActive || prankExitActive) return;
        if (GetTickCount64() < prankMegaEndTick) return;
        prankMegaActive = false;
        cfg.scale = prankSavedScale;
        cfg.shape = prankSavedShape;
        anchorX = prankSavedAnchorX;
        anchorY = prankSavedAnchorY;
        if (cfg.clampToScreen) ClampAnchorToWorkArea();
        phys.TriggerMorphPop();
        ApplyWindowLayout(true);
    }

    void RequestExit() {
        if (!cfg.prankExitShow || !cfg.showOverlay) {
            PostQuitMessage(0);
            return;
        }
        if (prankExitActive) return;

        dragging = false;
        resizing = false;
        clickPending = false;
        ReleaseCapture();

        prankExitActive = true;
        prankExitStep = 0;
        prankExitNextTick = GetTickCount64();
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }

    void StepPrankExit() {
        if (!prankExitActive) return;
        ULONGLONG now = GetTickCount64();
        if (now < prankExitNextTick) return;

        if (prankExitStep < 5) {
            // Every 0.5s: cycle to next shape and jump to a random spot on screen
            cfg.shape = (WidgetShape)(prankExitStep % 5);
            JumpToRandomPosition();
            prankExitStep++;
            prankExitNextTick = now + 500ULL;
        } else if (prankExitStep == 5) {
            // Finale: mega-grow centered on screen for 1 second
            prankMegaActive = false;
            TriggerMegaGrow(1000ULL);
            prankExitStep = 6;
            prankExitNextTick = now + 1000ULL;
        } else {
            prankExitActive = false;
            PostQuitMessage(0);
        }
    }

    void TriggerPrankClick(bool allowJump) {
        if (prankMegaActive || prankExitActive) return;
        if (cfg.prankMegaGrow) {
            prankClickCount++;
            if (prankClickCount >= 5) {
                prankClickCount = 0;
                TriggerMegaGrow(2000ULL);
                return;
            }
        }
        if (allowJump && cfg.prankRandomJump) {
            JumpToRandomPosition();
        }
    }

    void ApplyOverlayVisibility() {
        ShowWindow(hwnd, cfg.showOverlay ? SW_SHOWNOACTIVATE : SW_HIDE);
    }

    void ApplyWindowLayout(bool forceResize = false) {
        auto snap = metrics.GetSnapshot();
        int logW = 234, logH = 180;
        renderer.ComputeGlassLogicalSize(cfg, snap, logW, logH);

        int newGlassW = (int)std::round(logW * dpi);
        int newGlassH = (int)std::round(logH * dpi);
        int pad = (int)std::round(GlassRenderer::PAD_LOGICAL * dpi);
        int newWinW = newGlassW + pad * 2;
        int newWinH = newGlassH + pad * 2;

        bool sizeChanged = (newWinW != winW || newWinH != winH || forceResize);
        glassW = newGlassW;
        glassH = newGlassH;
        winW = newWinW;
        winH = newWinH;

        float effX = anchorX;
        float effY = anchorY;
        float peek = 13.0f * dpi;
        if (dockEdge == DockEdge::Left) {
            effX = anchorX - (glassW - peek) * phys.hideProgress;
        } else if (dockEdge == DockEdge::Right) {
            effX = anchorX + (glassW - peek) * phys.hideProgress;
        } else if (dockEdge == DockEdge::Top) {
            effY = anchorY - (glassH - peek) * phys.hideProgress;
        }

        int newWinX = (int)std::round(effX) - pad;
        int newWinY = (int)std::round(effY) - pad;
        bool posChanged = (newWinX != curWinX || newWinY != curWinY);
        curWinX = newWinX;
        curWinY = newWinY;

        if (posChanged || sizeChanged) {
            UINT swpFlags = SWP_NOACTIVATE | SWP_NOZORDER;
            if (!sizeChanged) swpFlags |= SWP_NOSIZE;
            if (!posChanged) swpFlags |= SWP_NOMOVE;
            SetWindowPos(hwnd, nullptr, curWinX, curWinY, winW, winH, swpFlags);
        }
        if (sizeChanged) {
            renderer.Resize(winW, winH);
        }
    }

    void ApplyTopmostAndClickThrough() {
        LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if (cfg.clickThrough) ex |= WS_EX_TRANSPARENT;
        else ex &= ~WS_EX_TRANSPARENT;
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex);

        SetWindowPos(hwnd, cfg.alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
            0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    void OpenDashboard() {
        dashboard.Show(hInst, &cfg, &metrics,
            [this](bool shapeChanged) {
                metrics.UpdateConfig(cfg);
                ApplyOverlayVisibility();
                ApplyTopmostAndClickThrough();
                DetectDockEdge();
                if (shapeChanged) phys.TriggerMorphPop();
                ApplyWindowLayout(true);
            },
            [this]() {
                RequestExit();
            }
        );
    }

    void ShowContextMenu(POINT screenPt) {
        HMENU menu = CreatePopupMenu();
        HMENU shapeMenu = CreatePopupMenu();
        AppendMenuW(shapeMenu, MF_STRING | (cfg.shape == WidgetShape::Card ? MF_CHECKED : 0), CMD_SHAPE_CARD, L"圆角卡片");
        AppendMenuW(shapeMenu, MF_STRING | (cfg.shape == WidgetShape::Capsule ? MF_CHECKED : 0), CMD_SHAPE_CAPSULE, L"横向胶囊");
        AppendMenuW(shapeMenu, MF_STRING | (cfg.shape == WidgetShape::VerticalCapsule ? MF_CHECKED : 0), CMD_SHAPE_VCAPSULE, L"竖向胶囊 (侧边专用)");
        AppendMenuW(shapeMenu, MF_STRING | (cfg.shape == WidgetShape::Orb ? MF_CHECKED : 0), CMD_SHAPE_ORB, L"悬浮圆球");
        AppendMenuW(shapeMenu, MF_STRING | (cfg.shape == WidgetShape::Tile ? MF_CHECKED : 0), CMD_SHAPE_TILE, L"紧凑方砖");

        AppendMenuW(menu, MF_STRING, CMD_DASHBOARD, L"打开硬件中心与设置面板...");
        AppendMenuW(menu, MF_STRING | (cfg.showOverlay ? MF_CHECKED : 0), CMD_TOGGLE_OVERLAY, L"显示桌面悬浮窗");
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)shapeMenu, L"切换悬浮形态");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | (cfg.textOutline ? MF_CHECKED : 0), CMD_OUTLINE, L"文字反色描边 (黑字白边/白字黑边)");
        AppendMenuW(menu, MF_STRING | (cfg.edgeAutoHide ? MF_CHECKED : 0), CMD_AUTOHIDE, L"靠边自动隐藏");
        AppendMenuW(menu, MF_STRING | (cfg.clampToScreen ? MF_CHECKED : 0), CMD_CLAMP_SCREEN, L"禁止拖出屏幕边缘");
        AppendMenuW(menu, MF_STRING | (cfg.lockPosition ? MF_CHECKED : 0), CMD_LOCK_POS, L"锁定位置");
        AppendMenuW(menu, MF_STRING | (cfg.alwaysOnTop ? MF_CHECKED : 0), CMD_TOPMOST, L"始终置顶");
        AppendMenuW(menu, MF_STRING | (cfg.clickThrough ? MF_CHECKED : 0), CMD_CLICKTHROUGH, L"鼠标穿透");
        AppendMenuW(menu, MF_STRING | (cfg.autoStart ? MF_CHECKED : 0), CMD_AUTOSTART, L"开机自启动");
        AppendMenuW(menu, MF_STRING, CMD_RESET_POS, L"重置位置与大小");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, CMD_EXIT, L"退出程序");

        SetForegroundWindow(hwnd);
        int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, hwnd, nullptr);
        DestroyMenu(menu);

        switch (cmd) {
            case CMD_DASHBOARD: OpenDashboard(); break;
            case CMD_TOGGLE_OVERLAY:
                cfg.showOverlay = !cfg.showOverlay;
                ApplyOverlayVisibility();
                cfg.Save();
                break;
            case CMD_SHAPE_CARD:     cfg.shape = WidgetShape::Card;            phys.TriggerMorphPop(); cfg.Save(); ApplyWindowLayout(true); break;
            case CMD_SHAPE_CAPSULE:  cfg.shape = WidgetShape::Capsule;         phys.TriggerMorphPop(); cfg.Save(); ApplyWindowLayout(true); break;
            case CMD_SHAPE_VCAPSULE: cfg.shape = WidgetShape::VerticalCapsule; phys.TriggerMorphPop(); cfg.Save(); ApplyWindowLayout(true); break;
            case CMD_SHAPE_ORB:      cfg.shape = WidgetShape::Orb;             phys.TriggerMorphPop(); cfg.Save(); ApplyWindowLayout(true); break;
            case CMD_SHAPE_TILE:     cfg.shape = WidgetShape::Tile;            phys.TriggerMorphPop(); cfg.Save(); ApplyWindowLayout(true); break;
            case CMD_OUTLINE:
                cfg.textOutline = !cfg.textOutline;
                cfg.Save();
                break;
            case CMD_AUTOHIDE:
                cfg.edgeAutoHide = !cfg.edgeAutoHide;
                DetectDockEdge();
                cfg.Save();
                break;
            case CMD_CLAMP_SCREEN:
                cfg.clampToScreen = !cfg.clampToScreen;
                if (cfg.clampToScreen) {
                    ClampAnchorToWorkArea();
                    dockEdge = DockEdge::None;
                    isTucked = false;
                    phys.hideTarget = 0.0f;
                    ApplyWindowLayout(true);
                }
                cfg.Save();
                break;
            case CMD_LOCK_POS:
                cfg.lockPosition = !cfg.lockPosition;
                cfg.Save();
                break;
            case CMD_TOPMOST:
                cfg.alwaysOnTop = !cfg.alwaysOnTop;
                ApplyTopmostAndClickThrough();
                cfg.Save();
                break;
            case CMD_CLICKTHROUGH:
                cfg.clickThrough = !cfg.clickThrough;
                ApplyTopmostAndClickThrough();
                break;
            case CMD_AUTOSTART:
                cfg.autoStart = !cfg.autoStart;
                AppConfig::ApplyAutoStart(cfg.autoStart);
                cfg.Save();
                break;
            case CMD_RESET_POS:
                anchorX = 120.0f; anchorY = 120.0f;
                cfg.posX = 120; cfg.posY = 120; cfg.scale = 1.0f;
                dockEdge = DockEdge::None; isTucked = false; phys.hideTarget = 0.0f;
                phys.TriggerMorphPop();
                cfg.Save();
                ApplyWindowLayout(true);
                break;
            case CMD_EXIT:
                RequestExit();
                break;
        }
    }

    bool IsPointInResizeGrip(int clientX, int clientY) const {
        if (cfg.shape != WidgetShape::Card) return false;
        int pad = (int)std::round(GlassRenderer::PAD_LOGICAL * dpi);
        int lx = clientX - pad;
        int ly = clientY - pad;
        int grip = (int)(22 * dpi);
        return (lx >= glassW - grip && lx <= glassW + 4 && ly >= glassH - grip && ly <= glassH + 4);
    }

    bool IsPointInsideGlass(int clientX, int clientY) const {
        int pad = (int)std::round(GlassRenderer::PAD_LOGICAL * dpi);
        int lx = clientX - pad;
        int ly = clientY - pad;
        return (lx >= -4 && lx <= glassW + 4 && ly >= -4 && ly <= glassH + 4);
    }
};

static AppState g_app;

static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCHITTEST: {
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd, &pt);
            if (!g_app.dragging && !g_app.resizing && !g_app.IsPointInsideGlass(pt.x, pt.y)) {
                return HTTRANSPARENT;
            }
            return HTCLIENT;
        }
        case WM_SETCURSOR: {
            if (LOWORD(lp) == HTCLIENT) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                if (g_app.resizing || g_app.IsPointInResizeGrip(pt.x, pt.y)) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZENWSE));
                } else {
                    SetCursor(LoadCursorW(nullptr, g_app.dragging ? IDC_SIZEALL : IDC_HAND));
                }
                return TRUE;
            }
            break;
        }
        case WM_MOUSEMOVE: {
            int cx = GET_X_LPARAM(lp);
            int cy = GET_Y_LPARAM(lp);
            int pad = (int)std::round(GlassRenderer::PAD_LOGICAL * g_app.dpi);
            g_app.mouseLocalX = (float)(cx - pad);
            g_app.mouseLocalY = (float)(cy - pad);

            if (!g_app.trackingLeave) {
                TRACKMOUSEEVENT tme{ sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                g_app.trackingLeave = true;
            }
            g_app.phys.SetHovered(true);

            if (g_app.isTucked) {
                g_app.isTucked = false;
                g_app.phys.hideTarget = 0.0f;
                g_app.phys.TriggerMorphPop();
            }

            if (g_app.resizing) {
                POINT cur{};
                GetCursorPos(&cur);
                float dx = (float)(cur.x - g_app.dragStartCursor.x);
                float dy = (float)(cur.y - g_app.dragStartCursor.y);
                float delta = (dx + dy) * 0.5f / (220.0f * g_app.dpi);
                g_app.cfg.scale = std::clamp(g_app.resizeStartScale + delta, 0.65f, 2.0f);
                g_app.ApplyWindowLayout(true);
            } else if (g_app.dragging) {
                POINT cur{};
                GetCursorPos(&cur);
                ULONGLONG now = GetTickCount64();
                float dt = std::max(0.008f, (now - g_app.prevDragTick) / 1000.0f);
                float vx = (cur.x - g_app.prevDragCursor.x) / dt;
                float vy = (cur.y - g_app.prevDragCursor.y) / dt;
                g_app.lastDragVx = g_app.lastDragVx * 0.5f + vx * 0.5f;
                g_app.lastDragVy = g_app.lastDragVy * 0.5f + vy * 0.5f;
                g_app.prevDragCursor = cur;
                g_app.prevDragTick = now;

                g_app.anchorX = g_app.dragStartAnchorX + (cur.x - g_app.dragStartCursor.x);
                g_app.anchorY = g_app.dragStartAnchorY + (cur.y - g_app.dragStartCursor.y);
                if (g_app.cfg.clampToScreen) {
                    g_app.ClampAnchorToWorkArea();
                }
                g_app.dockEdge = DockEdge::None;
                g_app.phys.hideTarget = 0.0f;
                g_app.phys.FeedDragVelocity(g_app.lastDragVx / g_app.dpi, g_app.lastDragVy / g_app.dpi);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            g_app.trackingLeave = false;
            g_app.phys.SetHovered(false);
            g_app.hoverLeaveTick = GetTickCount64();
            return 0;

        case WM_LBUTTONDOWN: {
            if (g_app.prankMegaActive || g_app.prankExitActive) return 0;

            int cx = GET_X_LPARAM(lp);
            int cy = GET_Y_LPARAM(lp);
            int pad = (int)std::round(GlassRenderer::PAD_LOGICAL * g_app.dpi);
            float lx = (float)(cx - pad);
            float ly = (float)(cy - pad);

            SetCapture(hwnd);
            GetCursorPos(&g_app.dragStartCursor);
            g_app.prevDragCursor = g_app.dragStartCursor;
            g_app.prevDragTick = GetTickCount64();
            g_app.dragStartTick = g_app.prevDragTick;
            g_app.dragSecondsCounted = 0;
            g_app.lastDragVx = g_app.lastDragVy = 0.0f;
            g_app.clickPending = true;

            if (g_app.IsPointInResizeGrip(cx, cy)) {
                g_app.clickPending = false;
                g_app.resizing = true;
                g_app.resizeStartScale = g_app.cfg.scale;
                g_app.phys.TriggerRipple(lx, ly);
            } else if (!g_app.cfg.lockPosition) {
                g_app.dragging = true;
                g_app.dragStartAnchorX = g_app.anchorX;
                g_app.dragStartAnchorY = g_app.anchorY;
                float normX = (lx - g_app.glassW * 0.5f) / std::max(1.0f, g_app.glassW * 0.5f);
                g_app.phys.BeginDrag(normX, lx, ly);
            } else {
                // Locked position: visual ripple only, still tracks prank click
                g_app.phys.TriggerRipple(lx, ly);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            POINT cur{};
            GetCursorPos(&cur);
            double dx = (double)(cur.x - g_app.dragStartCursor.x);
            double dy = (double)(cur.y - g_app.dragStartCursor.y);
            bool wasClick = g_app.clickPending && (dx * dx + dy * dy < 36.0) && (g_app.dragSecondsCounted == 0);
            g_app.clickPending = false;

            if (g_app.resizing) {
                g_app.resizing = false;
                ReleaseCapture();
                if (!g_app.prankMegaActive) g_app.cfg.Save();
            } else if (g_app.dragging) {
                g_app.dragging = false;
                ReleaseCapture();
                g_app.phys.EndDrag(g_app.lastDragVx / g_app.dpi, g_app.lastDragVy / g_app.dpi);
                if (!g_app.prankMegaActive) {
                    g_app.DetectDockEdge();
                    g_app.cfg.posX = (int)std::round(g_app.anchorX);
                    g_app.cfg.posY = (int)std::round(g_app.anchorY);
                    g_app.cfg.Save();
                }
            } else {
                ReleaseCapture();
            }

            if (wasClick && !g_app.prankMegaActive) {
                if (g_app.cfg.clickCycleShape) {
                    int next = ((int)g_app.cfg.shape + 1) % 5;
                    g_app.cfg.shape = (WidgetShape)next;
                    g_app.phys.TriggerMorphPop();
                    g_app.ApplyWindowLayout(true);
                    if (g_app.cfg.clampToScreen) {
                        g_app.ClampAnchorToWorkArea();
                        g_app.ApplyWindowLayout(false);
                    }
                    g_app.cfg.Save();
                }
                g_app.TriggerPrankClick(true);
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            if (g_app.cfg.shape == WidgetShape::Orb) {
                g_app.cfg.orbMetricIndex = (g_app.cfg.orbMetricIndex + 1) % 4;
                g_app.phys.TriggerMorphPop();
                g_app.cfg.Save();
            } else {
                g_app.OpenDashboard();
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            POINT pt{};
            GetCursorPos(&pt);
            g_app.ShowContextMenu(pt);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
                int delta = GET_WHEEL_DELTA_WPARAM(wp);
                g_app.cfg.scale = std::clamp(g_app.cfg.scale + (delta > 0 ? 0.08f : -0.08f), 0.65f, 2.0f);
                g_app.phys.TriggerMorphPop();
                g_app.cfg.Save();
                g_app.ApplyWindowLayout(true);
            } else if (g_app.cfg.shape == WidgetShape::Orb) {
                int delta = GET_WHEEL_DELTA_WPARAM(wp);
                g_app.cfg.orbMetricIndex = (g_app.cfg.orbMetricIndex + (delta > 0 ? 1 : 3)) % 4;
                g_app.phys.TriggerMorphPop();
                g_app.cfg.Save();
            }
            return 0;
        }
        case WM_TRAYICON: {
            if (lp == WM_RBUTTONUP) {
                POINT pt{};
                GetCursorPos(&pt);
                g_app.ShowContextMenu(pt);
            } else if (lp == WM_LBUTTONDBLCLK || lp == WM_LBUTTONUP) {
                g_app.OpenDashboard();
            }
            return 0;
        }
        case WM_DPICHANGED: {
            g_app.UpdateDpi();
            g_app.ApplyWindowLayout(true);
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\LiquidGlassMonitor_SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (hMutex) CloseHandle(hMutex);
        CoUninitialize();
        return 0;
    }

    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    using SetDpiCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    auto setDpi = (SetDpiCtxFn)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
    if (setDpi) setDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    INITCOMMONCONTROLSEX icc{ sizeof(INITCOMMONCONTROLSEX), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    g_app.hInst = hInst;
    g_app.cfg.Load();
    g_app.anchorX = (float)g_app.cfg.posX;
    g_app.anchorY = (float)g_app.cfg.posY;

    HICON appIconBig = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR);
    if (!appIconBig) appIconBig = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    if (!appIconBig) appIconBig = LoadIconW(nullptr, IDI_APPLICATION);
    HICON appIconSm = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
    if (!appIconSm) appIconSm = appIconBig;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInst;
    wc.hIcon = appIconBig;
    wc.hIconSm = appIconSm;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"LiquidGlassMonitorWnd";
    RegisterClassExW(&wc);

    DWORD exStyle = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | (g_app.cfg.alwaysOnTop ? WS_EX_TOPMOST : 0);
    g_app.hwnd = CreateWindowExW(
        exStyle, L"LiquidGlassMonitorWnd", L"LiquidGlass Monitor",
        WS_POPUP, 100, 100, 300, 260, nullptr, nullptr, hInst, nullptr
    );
    if (!g_app.hwnd) { CoUninitialize(); return 1; }

    SetWindowDisplayAffinity(g_app.hwnd, WDA_EXCLUDEFROMCAPTURE);

    g_app.UpdateDpi();
    if (!g_app.renderer.Init(g_app.hwnd, 300, 260)) {
        MessageBoxW(nullptr, L"初始化 Direct3D 11 / DirectComposition 失败，请确认系统为 Windows 10/11。", L"LiquidGlass Monitor", MB_ICONERROR);
        CoUninitialize();
        return 1;
    }

    g_app.nid.cbSize = sizeof(NOTIFYICONDATAW);
    g_app.nid.hWnd = g_app.hwnd;
    g_app.nid.uID = 1;
    g_app.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_app.nid.uCallbackMessage = WM_TRAYICON;
    g_app.nid.hIcon = appIconSm;
    wcscpy_s(g_app.nid.szTip, L"LiquidGlass Monitor (点击打开硬件中心 / 右键菜单)");
    Shell_NotifyIconW(NIM_ADD, &g_app.nid);

    g_app.metrics.Start(g_app.cfg);
    g_app.DetectDockEdge();
    g_app.ApplyWindowLayout(true);
    g_app.ApplyOverlayVisibility();
    // Show the sleek Hardware & Settings Dashboard on launch if enabled (closes to tray!)
    if (g_app.cfg.showDashboardOnStart) {
        g_app.OpenDashboard();
    }

    auto startTime = std::chrono::steady_clock::now();
    auto prevFrame = startTime;
    ULONGLONG lastDashRefresh = 0;

    MSG msg{};
    bool running = true;
    while (running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;

        auto now = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(now - prevFrame).count();
        float timeSec = std::chrono::duration<float>(now - startTime).count();
        prevFrame = now;

        g_app.EndMegaGrowIfDue();
        g_app.StepPrankExit();

        if (g_app.dragging && !g_app.prankMegaActive && (g_app.cfg.prankRandomJump || g_app.cfg.prankMegaGrow)) {
            int secsHeld = (int)((GetTickCount64() - g_app.dragStartTick) / 1000ULL);
            while (g_app.dragSecondsCounted < secsHeld && !g_app.prankMegaActive) {
                g_app.dragSecondsCounted++;
                g_app.TriggerPrankClick(false);
            }
        }

        if (g_app.cfg.edgeAutoHide && g_app.dockEdge != DockEdge::None &&
            !g_app.dragging && !g_app.resizing && !g_app.phys.isHovered && !g_app.isTucked) {
            if (GetTickCount64() - g_app.hoverLeaveTick > 650) {
                g_app.isTucked = true;
                g_app.phys.hideTarget = 1.0f;
            }
        }

        if (g_app.cfg.showOverlay) {
            if (g_app.cfg.renderFps > 0) {
                double targetMs = 1000.0 / (double)std::clamp(g_app.cfg.renderFps, 10, 144);
                double elapsedMs = dt * 1000.0;
                if (elapsedMs < targetMs) {
                    DWORD waitMs = (DWORD)std::clamp(targetMs - elapsedMs, 1.0, 100.0);
                    MsgWaitForMultipleObjects(0, nullptr, FALSE, waitMs, QS_ALLINPUT);
                    prevFrame = now - std::chrono::microseconds((long long)(elapsedMs * 1000.0));
                    continue;
                }
            }

            g_app.phys.Step(dt);
            g_app.ApplyWindowLayout(false);

            auto snap = g_app.metrics.GetSnapshot();
            g_app.renderer.Render(
                g_app.cfg, snap, g_app.phys,
                g_app.curWinX, g_app.curWinY,
                g_app.glassW, g_app.glassH,
                g_app.dpi,
                g_app.mouseLocalX, g_app.mouseLocalY,
                timeSec,
                g_app.isTucked,
                g_app.dockEdge
            );
        } else {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 30, QS_ALLINPUT);
        }

        ULONGLONG tick = GetTickCount64();
        ULONGLONG dashInterval = (ULONGLONG)std::clamp(g_app.cfg.sampleIntervalMs, 250, 3000);
        if (tick - lastDashRefresh >= dashInterval) {
            lastDashRefresh = tick;
            g_app.dashboard.TickRefresh();
        }
    }

    Shell_NotifyIconW(NIM_DELETE, &g_app.nid);
    g_app.dashboard.CloseDestroy();
    g_app.metrics.Stop();
    g_app.renderer.Shutdown();
    if (hMutex) CloseHandle(hMutex);
    CoUninitialize();
    return 0;
}
