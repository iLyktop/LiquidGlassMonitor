#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <chrono>
#include <cmath>
#include <algorithm>
#include <cwchar>

#include "config.h"
#include "physics.h"
#include "metrics.h"
#include "renderer.h"
#include "dashboard_ui.h"

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

static constexpr UINT WM_TRAYICON = WM_APP + 101;
static constexpr UINT IDI_APPICON = 101;

enum MenuCmd {
    CMD_DASHBOARD_HW = 2001,
    CMD_DASHBOARD_OVERLAY,
    CMD_TOGGLE_OVERLAY,
    CMD_SHAPE_CARD,
    CMD_SHAPE_CAPSULE,
    CMD_SHAPE_ORB,
    CMD_SHAPE_TILE,
    CMD_SHAPE_VERTICAL,
    CMD_OUTLINE_AUTO,
    CMD_OUTLINE_OFF,
    CMD_OUTLINE_WHITE_BLACK,
    CMD_OUTLINE_BLACK_WHITE,
    CMD_SHADOW_TOGGLE,
    CMD_AUTOHIDE,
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
    bool shownTrayTip = false;

    float dpi = 1.0f;
    int glassW = 234;
    int glassH = 180;
    int winW = 310;
    int winH = 256;

    float anchorX = 120.0f;
    float anchorY = 120.0f;
    int curWinX = 82;
    int curWinY = 82;

    bool dragging = false;
    bool resizing = false;
    POINT dragStartCursor{};
    float dragStartAnchorX = 0.0f;
    float dragStartAnchorY = 0.0f;
    float resizeStartScale = 1.0f;
    POINT prevDragCursor{};
    ULONGLONG prevDragTick = 0;
    float lastDragVx = 0.0f;
    float lastDragVy = 0.0f;

    float mouseLocalX = 0.0f;
    float mouseLocalY = 0.0f;
    bool trackingLeave = false;

    DockEdge dockEdge = DockEdge::None;
    ULONGLONG hoverLeaveTick = 0;
    bool isTucked = false;

    MetricsSnapshot cachedSnap;
    uint64_t cachedSnapVer = ~0ULL;
    bool needsImmediateRedraw = true;

    bool RefreshCachedSnapshot() {
        uint64_t ver = metrics.GetVersion();
        if (ver != cachedSnapVer) {
            cachedSnap = metrics.GetSnapshot();
            cachedSnapVer = ver;
            return true;
        }
        return false;
    }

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
        MONITORINFO mi{ sizeof(MONITORINFO) };
        GetMonitorInfoW(mon, &mi);
        return mi.rcWork;
    }

    void DetectDockEdge() {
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

    void ApplyOverlayVisibility() {
        ShowWindow(hwnd, cfg.showOverlay ? SW_SHOWNOACTIVATE : SW_HIDE);
        needsImmediateRedraw = true;
    }

    void ApplyWindowLayout(bool forceResize = false) {
        RefreshCachedSnapshot();
        int logW = 234, logH = 180;
        renderer.ComputeGlassLogicalSize(cfg, cachedSnap, logW, logH);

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
            needsImmediateRedraw = true;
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

    void ResetPosition() {
        anchorX = 120.0f; anchorY = 120.0f;
        cfg.posX = 120; cfg.posY = 120; cfg.scale = 1.0f;
        cfg.showOverlay = true;
        dockEdge = DockEdge::None; isTucked = false; phys.hideTarget = 0.0f;
        phys.TriggerMorphPop();
        cfg.Save();
        ApplyOverlayVisibility();
        ApplyWindowLayout(true);
    }

    void NotifyMinimizedToTray() {
        if (shownTrayTip) return;
        shownTrayTip = true;
        nid.uFlags = NIF_INFO;
        wcscpy_s(nid.szInfoTitle, L"LiquidGlass Monitor 已最小化到托盘");
        wcscpy_s(nid.szInfo, L"悬浮窗继续在桌面运行。双击托盘图标可重新打开硬件面板，右键可退出程序。");
        nid.dwInfoFlags = NIIF_INFO;
        Shell_NotifyIconW(NIM_MODIFY, &nid);
        nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    }

    void OpenDashboard(int tab) {
        dashboard.Show(
            hInst, hwnd, &cfg, &metrics,
            [this](bool shapeChanged) {
                metrics.UpdateConfig(cfg);
                ApplyOverlayVisibility();
                ApplyTopmostAndClickThrough();
                DetectDockEdge();
                if (shapeChanged) phys.TriggerMorphPop();
                ApplyWindowLayout(true);
            },
            [this]() { ResetPosition(); },
            [this]() { NotifyMinimizedToTray(); },
            []() { PostQuitMessage(0); },
            tab
        );
    }

    void ShowContextMenu(POINT screenPt) {
        HMENU menu = CreatePopupMenu();

        HMENU shapeMenu = CreatePopupMenu();
        AppendMenuW(shapeMenu, MF_STRING | (cfg.shape == WidgetShape::Card ? MF_CHECKED : 0), CMD_SHAPE_CARD, L"圆角卡片");
        AppendMenuW(shapeMenu, MF_STRING | (cfg.shape == WidgetShape::Capsule ? MF_CHECKED : 0), CMD_SHAPE_CAPSULE, L"极简胶囊");
        AppendMenuW(shapeMenu, MF_STRING | (cfg.shape == WidgetShape::Orb ? MF_CHECKED : 0), CMD_SHAPE_ORB, L"悬浮圆球");
        AppendMenuW(shapeMenu, MF_STRING | (cfg.shape == WidgetShape::Tile ? MF_CHECKED : 0), CMD_SHAPE_TILE, L"紧凑方砖");
        AppendMenuW(shapeMenu, MF_STRING | (cfg.shape == WidgetShape::Vertical ? MF_CHECKED : 0), CMD_SHAPE_VERTICAL, L"竖向侧边条");

        HMENU outlineMenu = CreatePopupMenu();
        AppendMenuW(outlineMenu, MF_STRING | (cfg.textOutlineMode == TextOutlineMode::Auto ? MF_CHECKED : 0), CMD_OUTLINE_AUTO, L"自动反色描边 (推荐)");
        AppendMenuW(outlineMenu, MF_STRING | (cfg.textOutlineMode == TextOutlineMode::WhiteTextBlackOutline ? MF_CHECKED : 0), CMD_OUTLINE_WHITE_BLACK, L"白字包黑边");
        AppendMenuW(outlineMenu, MF_STRING | (cfg.textOutlineMode == TextOutlineMode::BlackTextWhiteOutline ? MF_CHECKED : 0), CMD_OUTLINE_BLACK_WHITE, L"黑字包白边");
        AppendMenuW(outlineMenu, MF_STRING | (cfg.textOutlineMode == TextOutlineMode::Off ? MF_CHECKED : 0), CMD_OUTLINE_OFF, L"关闭文字描边");

        AppendMenuW(menu, MF_STRING, CMD_DASHBOARD_HW, L"打开电脑硬件信息面板...");
        AppendMenuW(menu, MF_STRING, CMD_DASHBOARD_OVERLAY, L"悬浮窗定制与设置...");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | (cfg.showOverlay ? MF_CHECKED : 0), CMD_TOGGLE_OVERLAY, L"显示桌面悬浮窗");
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)shapeMenu, L"切换悬浮形态");
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)outlineMenu, L"文字描边模式");
        AppendMenuW(menu, MF_STRING | (cfg.enableShadow ? MF_CHECKED : 0), CMD_SHADOW_TOGGLE, L"悬浮窗微接触阴影");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | (cfg.edgeAutoHide ? MF_CHECKED : 0), CMD_AUTOHIDE, L"靠边自动隐藏");
        AppendMenuW(menu, MF_STRING | (cfg.alwaysOnTop ? MF_CHECKED : 0), CMD_TOPMOST, L"始终置顶");
        AppendMenuW(menu, MF_STRING | (cfg.clickThrough ? MF_CHECKED : 0), CMD_CLICKTHROUGH, L"鼠标穿透 (托盘可取消)");
        AppendMenuW(menu, MF_STRING | (cfg.autoStart ? MF_CHECKED : 0), CMD_AUTOSTART, L"开机自动启动");
        AppendMenuW(menu, MF_STRING, CMD_RESET_POS, L"重置位置与大小");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, CMD_EXIT, L"退出 LiquidGlass Monitor");

        SetForegroundWindow(hwnd);
        int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, hwnd, nullptr);
        DestroyMenu(menu);

        switch (cmd) {
            case CMD_DASHBOARD_HW: OpenDashboard(0); break;
            case CMD_DASHBOARD_OVERLAY: OpenDashboard(1); break;
            case CMD_TOGGLE_OVERLAY:
                cfg.showOverlay = !cfg.showOverlay;
                cfg.Save();
                ApplyOverlayVisibility();
                dashboard.RefreshIfVisible();
                break;
            case CMD_SHAPE_CARD:     cfg.shape = WidgetShape::Card;     phys.TriggerMorphPop(); cfg.Save(); ApplyWindowLayout(true); break;
            case CMD_SHAPE_CAPSULE:  cfg.shape = WidgetShape::Capsule;  phys.TriggerMorphPop(); cfg.Save(); ApplyWindowLayout(true); break;
            case CMD_SHAPE_ORB:      cfg.shape = WidgetShape::Orb;      phys.TriggerMorphPop(); cfg.Save(); ApplyWindowLayout(true); break;
            case CMD_SHAPE_TILE:     cfg.shape = WidgetShape::Tile;     phys.TriggerMorphPop(); cfg.Save(); ApplyWindowLayout(true); break;
            case CMD_SHAPE_VERTICAL: cfg.shape = WidgetShape::Vertical; phys.TriggerMorphPop(); cfg.Save(); ApplyWindowLayout(true); break;
            case CMD_OUTLINE_AUTO:        cfg.textOutlineMode = TextOutlineMode::Auto; cfg.Save(); break;
            case CMD_OUTLINE_OFF:         cfg.textOutlineMode = TextOutlineMode::Off; cfg.Save(); break;
            case CMD_OUTLINE_WHITE_BLACK: cfg.textOutlineMode = TextOutlineMode::WhiteTextBlackOutline; cfg.Save(); break;
            case CMD_OUTLINE_BLACK_WHITE: cfg.textOutlineMode = TextOutlineMode::BlackTextWhiteOutline; cfg.Save(); break;
            case CMD_SHADOW_TOGGLE:       cfg.enableShadow = !cfg.enableShadow; cfg.Save(); break;
            case CMD_AUTOHIDE:
                cfg.edgeAutoHide = !cfg.edgeAutoHide;
                DetectDockEdge();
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
                ResetPosition();
                break;
            case CMD_EXIT:
                PostQuitMessage(0);
                break;
        }
        if (cmd != 0) needsImmediateRedraw = true;
        dashboard.RefreshIfVisible();
    }

    bool IsPointInResizeGrip(int clientX, int clientY) const {
        if (cfg.shape != WidgetShape::Card && cfg.shape != WidgetShape::Vertical) return false;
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
            g_app.needsImmediateRedraw = true;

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
            g_app.needsImmediateRedraw = true;
            return 0;

        case WM_LBUTTONDOWN: {
            int cx = GET_X_LPARAM(lp);
            int cy = GET_Y_LPARAM(lp);
            int pad = (int)std::round(GlassRenderer::PAD_LOGICAL * g_app.dpi);
            float lx = (float)(cx - pad);
            float ly = (float)(cy - pad);

            SetCapture(hwnd);
            GetCursorPos(&g_app.dragStartCursor);
            g_app.prevDragCursor = g_app.dragStartCursor;
            g_app.prevDragTick = GetTickCount64();
            g_app.lastDragVx = g_app.lastDragVy = 0.0f;

            if (g_app.IsPointInResizeGrip(cx, cy)) {
                g_app.resizing = true;
                g_app.resizeStartScale = g_app.cfg.scale;
                g_app.phys.TriggerRipple(lx, ly);
            } else {
                g_app.dragging = true;
                g_app.dragStartAnchorX = g_app.anchorX;
                g_app.dragStartAnchorY = g_app.anchorY;
                float normX = (lx - g_app.glassW * 0.5f) / std::max(1.0f, g_app.glassW * 0.5f);
                g_app.phys.BeginDrag(normX, lx, ly);
            }
            g_app.needsImmediateRedraw = true;
            return 0;
        }
        case WM_LBUTTONUP: {
            if (g_app.resizing) {
                g_app.resizing = false;
                ReleaseCapture();
                g_app.cfg.Save();
            } else if (g_app.dragging) {
                g_app.dragging = false;
                ReleaseCapture();
                g_app.phys.EndDrag(g_app.lastDragVx / g_app.dpi, g_app.lastDragVy / g_app.dpi);
                g_app.DetectDockEdge();
                g_app.cfg.posX = (int)std::round(g_app.anchorX);
                g_app.cfg.posY = (int)std::round(g_app.anchorY);
                g_app.cfg.Save();
            }
            g_app.needsImmediateRedraw = true;
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            if (g_app.cfg.shape == WidgetShape::Orb) {
                g_app.cfg.orbMetricIndex = (g_app.cfg.orbMetricIndex + 1) % 4;
                g_app.phys.TriggerMorphPop();
                g_app.cfg.Save();
                g_app.needsImmediateRedraw = true;
            } else {
                g_app.OpenDashboard(0);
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
                g_app.needsImmediateRedraw = true;
            }
            return 0;
        }
        case WM_TRAYICON: {
            if (lp == WM_RBUTTONUP) {
                POINT pt{};
                GetCursorPos(&pt);
                g_app.ShowContextMenu(pt);
            } else if (lp == WM_LBUTTONDBLCLK || lp == WM_LBUTTONUP) {
                if (lp == WM_LBUTTONDBLCLK) g_app.OpenDashboard(0);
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

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR cmdLine, int) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\LiquidGlassMonitor_SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    using SetDpiCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    auto setDpi = (SetDpiCtxFn)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
    if (setDpi) setDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    INITCOMMONCONTROLSEX icc{ sizeof(INITCOMMONCONTROLSEX), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    bool startMinimized = (cmdLine && wcsstr(cmdLine, L"--minimized") != nullptr);

    g_app.hInst = hInst;
    g_app.cfg.Load();
    g_app.anchorX = (float)g_app.cfg.posX;
    g_app.anchorY = (float)g_app.cfg.posY;

    WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APPICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"LiquidGlassMonitorWnd";
    RegisterClassExW(&wc);

    DWORD exStyle = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | (g_app.cfg.alwaysOnTop ? WS_EX_TOPMOST : 0);
    g_app.hwnd = CreateWindowExW(
        exStyle, L"LiquidGlassMonitorWnd", L"LiquidGlass Monitor",
        WS_POPUP, 100, 100, 310, 260, nullptr, nullptr, hInst, nullptr
    );
    if (!g_app.hwnd) return 1;

    SetWindowDisplayAffinity(g_app.hwnd, WDA_EXCLUDEFROMCAPTURE);

    g_app.UpdateDpi();
    if (!g_app.renderer.Init(g_app.hwnd, 310, 260)) {
        MessageBoxW(nullptr, L"初始化 Direct3D 11 / DirectComposition 失败，请确认系统为 Windows 10/11。", L"LiquidGlass Monitor", MB_ICONERROR);
        return 1;
    }

    // System tray icon with custom orb icon
    g_app.nid.cbSize = sizeof(NOTIFYICONDATAW);
    g_app.nid.hWnd = g_app.hwnd;
    g_app.nid.uID = 1;
    g_app.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_app.nid.uCallbackMessage = WM_TRAYICON;
    g_app.nid.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APPICON));
    if (!g_app.nid.hIcon) g_app.nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(g_app.nid.szTip, L"LiquidGlass Monitor (双击打开硬件面板 / 右键菜单退出)");
    Shell_NotifyIconW(NIM_ADD, &g_app.nid);

    g_app.metrics.Start(g_app.cfg);
    g_app.DetectDockEdge();
    g_app.ApplyWindowLayout(true);
    g_app.ApplyOverlayVisibility();

    // Open the sleek Hardware Info & Settings Dashboard on normal launch (skip if --minimized autostart)
    if (!startMinimized) {
        g_app.OpenDashboard(0);
    }

    auto startTime = std::chrono::steady_clock::now();
    auto prevFrame = startTime;
    bool lastBackdropChanged = false;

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

        if (!g_app.cfg.showOverlay) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 250, QS_ALLINPUT);
            prevFrame = std::chrono::steady_clock::now();
            continue;
        }

        if (g_app.RefreshCachedSnapshot()) {
            g_app.needsImmediateRedraw = true;
        }

        if (g_app.cfg.edgeAutoHide && g_app.dockEdge != DockEdge::None &&
            !g_app.dragging && !g_app.resizing && !g_app.phys.isHovered && !g_app.isTucked) {
            if (GetTickCount64() - g_app.hoverLeaveTick > 650) {
                g_app.isTucked = true;
                g_app.phys.hideTarget = 1.0f;
                g_app.needsImmediateRedraw = true;
            }
        }

        auto now = std::chrono::steady_clock::now();
        double elapsedMs = std::chrono::duration<double, std::milli>(now - prevFrame).count();

        bool isMoving = g_app.dragging || g_app.resizing || (std::fabs(g_app.phys.hideVel) > 0.01f);
        bool isActive = g_app.dragging || g_app.resizing || g_app.phys.IsAnimating() || g_app.renderer.IsColorAdapting();

        // Adaptive frame pacing:
        // - 60 FPS (16ms) while dragging, resizing, hovering, or jelly-bouncing
        // - 30 FPS (33ms) while content behind the glass is actively changing
        // - 15 FPS (66ms) when idle on static desktop (gentle shimmer, <0.3% CPU/GPU)
        // -  4 FPS (250ms) when tucked at screen edge
        double targetMs = isActive ? 16.0 : (g_app.isTucked ? 250.0 : (lastBackdropChanged ? 33.0 : 66.0));
        // Even on rapid 1000Hz mouse input, cap at 120Hz (8ms) so we never flood DWM
        double minCapMs = g_app.needsImmediateRedraw ? 8.0 : targetMs;

        if (elapsedMs < minCapMs) {
            DWORD waitMs = (DWORD)std::clamp(minCapMs - elapsedMs, 1.0, 250.0);
            MsgWaitForMultipleObjects(0, nullptr, FALSE, waitMs, QS_ALLINPUT);
            continue;
        }

        float dt = (float)std::clamp(elapsedMs / 1000.0, 0.001, 0.05);
        float timeSec = std::chrono::duration<float>(now - startTime).count();
        prevFrame = now;
        g_app.needsImmediateRedraw = false;

        g_app.phys.Step(dt);
        g_app.ApplyWindowLayout(false);

        lastBackdropChanged = g_app.renderer.Render(
            g_app.cfg, g_app.cachedSnap, g_app.phys,
            g_app.curWinX, g_app.curWinY,
            g_app.glassW, g_app.glassH,
            g_app.dpi,
            g_app.mouseLocalX, g_app.mouseLocalY,
            timeSec,
            g_app.isTucked,
            g_app.dockEdge,
            isMoving
        );
    }

    Shell_NotifyIconW(NIM_DELETE, &g_app.nid);
    g_app.dashboard.CloseDestroy();
    g_app.metrics.Stop();
    g_app.renderer.Shutdown();
    if (hMutex) CloseHandle(hMutex);
    CoUninitialize();
    return 0;
}
