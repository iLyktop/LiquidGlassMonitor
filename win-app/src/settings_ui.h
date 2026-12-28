#pragma once
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <functional>
#include "config.h"

class SettingsWindow {
public:
    using OnChangedCb = std::function<void(bool shapeChanged)>;

    void Show(HINSTANCE hInst, HWND owner, AppConfig* cfg, OnChangedCb cb) {
        cfg_ = cfg;
        onChanged_ = cb;
        if (hwnd_ && IsWindow(hwnd_)) {
            SetForegroundWindow(hwnd_);
            SyncFromConfig();
            return;
        }

        static bool registered = false;
        if (!registered) {
            WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
            wc.lpfnWndProc = WndProc;
            wc.hInstance = hInst;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
            wc.lpszClassName = L"LiquidGlassSettingsWnd";
            RegisterClassExW(&wc);
            registered = true;
        }

        int w = 470, h = 610;
        int sx = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
        int sy = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;

        hwnd_ = CreateWindowExW(
            WS_EX_TOPMOST, L"LiquidGlassSettingsWnd", L"LiquidGlass Monitor 设置与模块管理",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
            sx, sy, w, h, owner, nullptr, hInst, this
        );
        ShowWindow(hwnd_, SW_SHOW);
        UpdateWindow(hwnd_);
    }

    void Close() {
        if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }

private:
    enum CtrlId {
        ID_SHAPE_COMBO = 101,
        ID_THEME_COMBO,
        ID_SLIDER_SCALE,
        ID_SLIDER_TRANS,
        ID_SLIDER_REFRACT,
        ID_CHK_TOPMOST,
        ID_CHK_AUTOHIDE,
        ID_CHK_AUTOSTART,
        ID_CHK_CPU, ID_CHK_GPU, ID_CHK_RAM, ID_CHK_DOWN, ID_CHK_UP, ID_CHK_DISK, ID_CHK_BAT, ID_CHK_CLOCK, ID_CHK_PING,
        ID_EDIT_PINGHOST,
        ID_LIST_CUSTOM,
        ID_EDIT_CNAME,
        ID_EDIT_CCMD,
        ID_EDIT_CUNIT,
        ID_BTN_ADD_CUSTOM,
        ID_BTN_DEL_CUSTOM,
        ID_BTN_CLOSE
    };

    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    AppConfig* cfg_ = nullptr;
    OnChangedCb onChanged_;
    bool syncing_ = false;

    HWND hShape_{}, hTheme_{};
    HWND hScale_{}, hTrans_{}, hRefract_{};
    HWND hScaleLbl_{}, hTransLbl_{}, hRefractLbl_{};
    HWND hTopmost_{}, hAutoHide_{}, hAutoStart_{};
    HWND hCpu_{}, hGpu_{}, hRam_{}, hDown_{}, hUp_{}, hDisk_{}, hBat_{}, hClock_{}, hPing_{};
    HWND hPingHost_{};
    HWND hListCustom_{}, hCName_{}, hCCmd_{}, hCUnit_{};

    HWND MakeCtrl(const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id) {
        HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, hwnd_, (HMENU)(INT_PTR)id, nullptr, nullptr);
        SendMessageW(c, WM_SETFONT, (WPARAM)font_, TRUE);
        return c;
    }

    void BuildUI() {
        font_ = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");

        int y = 14;
        // Section 1: 外观与形态
        MakeCtrl(L"BUTTON", L"外观与液态玻璃效果", BS_GROUPBOX, 14, y, 426, 178, 0);
        y += 24;
        MakeCtrl(L"STATIC", L"悬浮形态：", 0, 28, y + 3, 76, 22, 0);
        hShape_ = MakeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 108, y, 125, 140, ID_SHAPE_COMBO);
        SendMessageW(hShape_, CB_ADDSTRING, 0, (LPARAM)L"圆角卡片");
        SendMessageW(hShape_, CB_ADDSTRING, 0, (LPARAM)L"极简胶囊");
        SendMessageW(hShape_, CB_ADDSTRING, 0, (LPARAM)L"悬浮圆球");
        SendMessageW(hShape_, CB_ADDSTRING, 0, (LPARAM)L"紧凑方砖");

        MakeCtrl(L"STATIC", L"文字配色：", 0, 246, y + 3, 74, 22, 0);
        hTheme_ = MakeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 320, y, 106, 120, ID_THEME_COMBO);
        SendMessageW(hTheme_, CB_ADDSTRING, 0, (LPARAM)L"自动自适应");
        SendMessageW(hTheme_, CB_ADDSTRING, 0, (LPARAM)L"浅色背景(深字)");
        SendMessageW(hTheme_, CB_ADDSTRING, 0, (LPARAM)L"深色背景(浅字)");

        y += 34;
        MakeCtrl(L"STATIC", L"缩放大小：", 0, 28, y + 3, 76, 22, 0);
        hScale_ = MakeCtrl(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS, 106, y, 250, 26, ID_SLIDER_SCALE);
        SendMessageW(hScale_, TBM_SETRANGE, TRUE, MAKELPARAM(65, 200));
        hScaleLbl_ = MakeCtrl(L"STATIC", L"100%", SS_RIGHT, 362, y + 3, 60, 22, 0);

        y += 32;
        MakeCtrl(L"STATIC", L"玻璃通透：", 0, 28, y + 3, 76, 22, 0);
        hTrans_ = MakeCtrl(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS, 106, y, 250, 26, ID_SLIDER_TRANS);
        SendMessageW(hTrans_, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        hTransLbl_ = MakeCtrl(L"STATIC", L"72%", SS_RIGHT, 362, y + 3, 60, 22, 0);

        y += 32;
        MakeCtrl(L"STATIC", L"折射强度：", 0, 28, y + 3, 76, 22, 0);
        hRefract_ = MakeCtrl(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS, 106, y, 250, 26, ID_SLIDER_REFRACT);
        SendMessageW(hRefract_, TBM_SETRANGE, TRUE, MAKELPARAM(0, 120));
        hRefractLbl_ = MakeCtrl(L"STATIC", L"58", SS_RIGHT, 362, y + 3, 60, 22, 0);

        y += 32;
        hTopmost_ = MakeCtrl(L"BUTTON", L"始终置顶", BS_AUTOCHECKBOX, 28, y, 110, 22, ID_CHK_TOPMOST);
        hAutoHide_ = MakeCtrl(L"BUTTON", L"靠边自动隐藏", BS_AUTOCHECKBOX, 152, y, 130, 22, ID_CHK_AUTOHIDE);
        hAutoStart_ = MakeCtrl(L"BUTTON", L"开机自启动", BS_AUTOCHECKBOX, 298, y, 120, 22, ID_CHK_AUTOSTART);

        // Section 2: 内置监控模块
        y += 38;
        MakeCtrl(L"BUTTON", L"内置监控模块（勾选即实时显示）", BS_GROUPBOX, 14, y, 426, 126, 0);
        y += 24;
        hCpu_   = MakeCtrl(L"BUTTON", L"CPU 负载", BS_AUTOCHECKBOX, 28,  y, 115, 22, ID_CHK_CPU);
        hGpu_   = MakeCtrl(L"BUTTON", L"GPU 负载", BS_AUTOCHECKBOX, 160, y, 115, 22, ID_CHK_GPU);
        hRam_   = MakeCtrl(L"BUTTON", L"内存占用", BS_AUTOCHECKBOX, 296, y, 115, 22, ID_CHK_RAM);
        y += 28;
        hDown_  = MakeCtrl(L"BUTTON", L"下载网速", BS_AUTOCHECKBOX, 28,  y, 115, 22, ID_CHK_DOWN);
        hUp_    = MakeCtrl(L"BUTTON", L"上传网速", BS_AUTOCHECKBOX, 160, y, 115, 22, ID_CHK_UP);
        hDisk_  = MakeCtrl(L"BUTTON", L"磁盘活动", BS_AUTOCHECKBOX, 296, y, 115, 22, ID_CHK_DISK);
        y += 28;
        hBat_   = MakeCtrl(L"BUTTON", L"电池电量", BS_AUTOCHECKBOX, 28,  y, 115, 22, ID_CHK_BAT);
        hClock_ = MakeCtrl(L"BUTTON", L"实时时钟", BS_AUTOCHECKBOX, 160, y, 115, 22, ID_CHK_CLOCK);
        hPing_  = MakeCtrl(L"BUTTON", L"Ping 延迟", BS_AUTOCHECKBOX, 296, y, 115, 22, ID_CHK_PING);
        y += 26;
        MakeCtrl(L"STATIC", L"Ping 地址：", 0, 28, y + 2, 76, 20, 0);
        hPingHost_ = MakeCtrl(L"EDIT", L"223.5.5.5", WS_BORDER | ES_AUTOHSCROLL, 108, y, 160, 22, ID_EDIT_PINGHOST);

        // Section 3: 自定义模块
        y += 36;
        MakeCtrl(L"BUTTON", L"自定义模块（执行 CMD/PowerShell 输出首行）", BS_GROUPBOX, 14, y, 426, 178, 0);
        y += 22;
        hListCustom_ = MakeCtrl(L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY, 28, y, 398, 66, ID_LIST_CUSTOM);
        y += 72;
        MakeCtrl(L"STATIC", L"名称：", 0, 28, y + 3, 44, 20, 0);
        hCName_ = MakeCtrl(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 74, y, 110, 22, ID_EDIT_CNAME);
        MakeCtrl(L"STATIC", L"单位：", 0, 194, y + 3, 44, 20, 0);
        hCUnit_ = MakeCtrl(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 240, y, 76, 22, ID_EDIT_CUNIT);
        MakeCtrl(L"BUTTON", L"添加", BS_PUSHBUTTON, 324, y - 1, 48, 24, ID_BTN_ADD_CUSTOM);
        MakeCtrl(L"BUTTON", L"删除", BS_PUSHBUTTON, 378, y - 1, 48, 24, ID_BTN_DEL_CUSTOM);
        y += 30;
        MakeCtrl(L"STATIC", L"命令：", 0, 28, y + 3, 44, 20, 0);
        hCCmd_ = MakeCtrl(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 74, y, 352, 22, ID_EDIT_CCMD);
        SendMessageW(hCName_, EM_SETCUEBANNER, FALSE, (LPARAM)L"如: 显卡温度");
        SendMessageW(hCUnit_, EM_SETCUEBANNER, FALSE, (LPARAM)L"°C");
        SendMessageW(hCCmd_, EM_SETCUEBANNER, FALSE, (LPARAM)L"如: nvidia-smi --query-gpu=temperature.gpu --format=csv,noheader");

        y += 40;
        MakeCtrl(L"STATIC", L"提示：按住 Ctrl + 滚轮也可随时缩放悬浮窗，双击圆球切换主指标。", 0, 18, y + 4, 340, 22, 0);
        MakeCtrl(L"BUTTON", L"完成", BS_DEFPUSHBUTTON, 366, y, 74, 28, ID_BTN_CLOSE);

        SyncFromConfig();
    }

    void SyncFromConfig() {
        if (!cfg_) return;
        syncing_ = true;
        SendMessageW(hShape_, CB_SETCURSEL, (WPARAM)cfg_->shape, 0);
        SendMessageW(hTheme_, CB_SETCURSEL, (WPARAM)cfg_->themeMode, 0);

        int sc = (int)std::round(cfg_->scale * 100.0f);
        int tr = (int)std::round(cfg_->transparency * 100.0f);
        int rf = (int)std::round(cfg_->refraction);
        SendMessageW(hScale_, TBM_SETPOS, TRUE, sc);
        SendMessageW(hTrans_, TBM_SETPOS, TRUE, tr);
        SendMessageW(hRefract_, TBM_SETPOS, TRUE, rf);
        SetWindowTextW(hScaleLbl_, (std::to_wstring(sc) + L"%").c_str());
        SetWindowTextW(hTransLbl_, (std::to_wstring(tr) + L"%").c_str());
        SetWindowTextW(hRefractLbl_, std::to_wstring(rf).c_str());

        auto setChk = [](HWND h, bool v) { SendMessageW(h, BM_SETCHECK, v ? BST_CHECKED : BST_UNCHECKED, 0); };
        setChk(hTopmost_, cfg_->alwaysOnTop);
        setChk(hAutoHide_, cfg_->edgeAutoHide);
        setChk(hAutoStart_, cfg_->autoStart);
        setChk(hCpu_, cfg_->showCpu);
        setChk(hGpu_, cfg_->showGpu);
        setChk(hRam_, cfg_->showRam);
        setChk(hDown_, cfg_->showNetDown);
        setChk(hUp_, cfg_->showNetUp);
        setChk(hDisk_, cfg_->showDisk);
        setChk(hBat_, cfg_->showBattery);
        setChk(hClock_, cfg_->showClock);
        setChk(hPing_, cfg_->showPing);
        SetWindowTextW(hPingHost_, cfg_->pingHost.c_str());

        RefreshCustomList();
        syncing_ = false;
    }

    void RefreshCustomList() {
        SendMessageW(hListCustom_, LB_RESETCONTENT, 0, 0);
        for (const auto& cm : cfg_->customModules) {
            std::wstring row = cm.name + L"  [" + cm.command + L"]";
            if (!cm.unit.empty()) row += L" (" + cm.unit + L")";
            SendMessageW(hListCustom_, LB_ADDSTRING, 0, (LPARAM)row.c_str());
        }
    }

    void ReadToConfig(bool shapeChanged) {
        if (!cfg_ || syncing_) return;
        cfg_->shape = (WidgetShape)SendMessageW(hShape_, CB_GETCURSEL, 0, 0);
        cfg_->themeMode = (ThemeMode)SendMessageW(hTheme_, CB_GETCURSEL, 0, 0);

        int sc = (int)SendMessageW(hScale_, TBM_GETPOS, 0, 0);
        int tr = (int)SendMessageW(hTrans_, TBM_GETPOS, 0, 0);
        int rf = (int)SendMessageW(hRefract_, TBM_GETPOS, 0, 0);
        cfg_->scale = sc / 100.0f;
        cfg_->transparency = tr / 100.0f;
        cfg_->refraction = (float)rf;
        SetWindowTextW(hScaleLbl_, (std::to_wstring(sc) + L"%").c_str());
        SetWindowTextW(hTransLbl_, (std::to_wstring(tr) + L"%").c_str());
        SetWindowTextW(hRefractLbl_, std::to_wstring(rf).c_str());

        auto getChk = [](HWND h) { return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; };
        cfg_->alwaysOnTop = getChk(hTopmost_);
        cfg_->edgeAutoHide = getChk(hAutoHide_);
        bool newAutoStart = getChk(hAutoStart_);
        if (newAutoStart != cfg_->autoStart) {
            cfg_->autoStart = newAutoStart;
            AppConfig::ApplyAutoStart(newAutoStart);
        }
        cfg_->showCpu = getChk(hCpu_);
        cfg_->showGpu = getChk(hGpu_);
        cfg_->showRam = getChk(hRam_);
        cfg_->showNetDown = getChk(hDown_);
        cfg_->showNetUp = getChk(hUp_);
        cfg_->showDisk = getChk(hDisk_);
        cfg_->showBattery = getChk(hBat_);
        cfg_->showClock = getChk(hClock_);
        cfg_->showPing = getChk(hPing_);

        wchar_t buf[128] = {0};
        GetWindowTextW(hPingHost_, buf, 128);
        if (wcslen(buf) > 0) cfg_->pingHost = buf;

        cfg_->Save();
        if (onChanged_) onChanged_(shapeChanged);
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        SettingsWindow* self = (SettingsWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        if (msg == WM_NCCREATE) {
            auto* cs = (CREATESTRUCTW*)lp;
            self = (SettingsWindow*)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
            self->hwnd_ = hwnd;
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
            case WM_CREATE:
                self->BuildUI();
                return 0;
            case WM_HSCROLL:
                self->ReadToConfig(false);
                return 0;
            case WM_COMMAND: {
                int id = LOWORD(wp);
                int code = HIWORD(wp);
                if (id == ID_BTN_CLOSE) {
                    DestroyWindow(hwnd);
                    return 0;
                }
                if (id == ID_BTN_ADD_CUSTOM && code == BN_CLICKED) {
                    wchar_t nBuf[64]{}, cBuf[256]{}, uBuf[32]{};
                    GetWindowTextW(self->hCName_, nBuf, 64);
                    GetWindowTextW(self->hCCmd_, cBuf, 256);
                    GetWindowTextW(self->hCUnit_, uBuf, 32);
                    if (wcslen(nBuf) > 0 && wcslen(cBuf) > 0) {
                        CustomModule cm;
                        cm.name = nBuf;
                        cm.command = cBuf;
                        cm.unit = uBuf;
                        cm.intervalSec = 5;
                        cm.enabled = true;
                        self->cfg_->customModules.push_back(cm);
                        SetWindowTextW(self->hCName_, L"");
                        SetWindowTextW(self->hCCmd_, L"");
                        SetWindowTextW(self->hCUnit_, L"");
                        self->RefreshCustomList();
                        self->ReadToConfig(false);
                    }
                    return 0;
                }
                if (id == ID_BTN_DEL_CUSTOM && code == BN_CLICKED) {
                    int sel = (int)SendMessageW(self->hListCustom_, LB_GETCURSEL, 0, 0);
                    if (sel >= 0 && sel < (int)self->cfg_->customModules.size()) {
                        self->cfg_->customModules.erase(self->cfg_->customModules.begin() + sel);
                        self->RefreshCustomList();
                        self->ReadToConfig(false);
                    }
                    return 0;
                }
                if (id == ID_SHAPE_COMBO && code == CBN_SELCHANGE) {
                    self->ReadToConfig(true);
                    return 0;
                }
                if ((id == ID_THEME_COMBO && code == CBN_SELCHANGE) ||
                    (id >= ID_CHK_TOPMOST && id <= ID_CHK_PING && code == BN_CLICKED) ||
                    (id == ID_EDIT_PINGHOST && code == EN_KILLFOCUS)) {
                    self->ReadToConfig(false);
                    return 0;
                }
                break;
            }
            case WM_DESTROY:
                if (self->font_) { DeleteObject(self->font_); self->font_ = nullptr; }
                self->hwnd_ = nullptr;
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};
