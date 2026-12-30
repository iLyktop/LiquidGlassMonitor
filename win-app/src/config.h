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
#include <string>
#include <vector>
#include <algorithm>
#include <cstdio>

enum class WidgetShape : int {
    Card = 0,            // 圆角卡片
    Capsule = 1,         // 极简胶囊 (横向)
    Orb = 2,             // 悬浮圆球
    Tile = 3,            // 紧凑方砖
    VerticalCapsule = 4  // 竖向胶囊 (侧边专用)
};

enum class ThemeMode : int {
    Auto = 0,     // 自适应背景亮度
    LightBg = 1,  // 浅色背景模式 (深色文字)
    DarkBg = 2    // 深色背景模式 (浅色文字)
};

enum class DockEdge : int {
    None = 0,
    Left = 1,
    Right = 2,
    Top = 3
};

struct CustomModule {
    std::wstring name;
    std::wstring command;
    std::wstring unit;
    int intervalSec = 5;
    bool enabled = true;
};

struct AppConfig {
    int posX = 120;
    int posY = 120;
    float scale = 1.0f;
    float fontScale = 1.0f;        // 独立字体大小缩放 (0.70..1.60)

    WidgetShape shape = WidgetShape::Card;
    ThemeMode themeMode = ThemeMode::Auto;
    float transparency = 0.72f;
    float refraction = 58.0f;
    bool textOutline = true;       // 黑字包白边 / 白字包黑边
    bool showOverlay = true;
    bool alwaysOnTop = true;
    bool edgeAutoHide = true;
    bool clampToScreen = false;    // 禁止拖出屏幕边缘（仅贴边不越界）
    bool lockPosition = false;     // 右键锁定位置（禁止拖动）
    bool clickCycleShape = false;  // 每点击一次悬浮窗循环切换形态
    bool prankRandomJump = false;  // 恶搞：点击随机闪现位置（默认关闭）
    bool prankMegaGrow = false;    // 恶搞：连击5次变巨无霸展示2秒（默认关闭）
    bool prankUseCard = false;     // 恶搞：变巨无霸时采用圆角卡片展示（默认关闭）
    bool prankExitShow = false;    // 恶搞：退出时乱闪变形态最后巨无霸1秒退出（默认关闭）
    bool clickThrough = false;
    bool closeToTray = true;       // 关闭主窗口时隐藏到任务栏托盘
    bool showDashboardOnStart = true; // 每次启动时显示主界面（默认打开）
    bool autoStart = false;
    int orbMetricIndex = 0;
    int renderFps = 0;             // 0 = 跟随屏幕刷新率 (Vsync 默认), 其他值 = 15..144 FPS 上限
    int sampleIntervalMs = 900;    // 硬件数据采样间隔 (毫秒), 默认 900ms

    bool showCpu = true;
    bool showGpu = true;
    bool showNetDown = true;
    bool showNetUp = true;
    bool showRam = true;
    bool showDisk = false;
    bool showBattery = false;
    bool showClock = false;
    bool showPing = false;
    std::wstring pingHost = L"223.5.5.5";

    std::vector<CustomModule> customModules;

    static std::wstring GetExeDir() {
        wchar_t path[MAX_PATH] = {0};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        std::wstring s(path);
        size_t pos = s.find_last_of(L"\\/");
        return (pos == std::wstring::npos) ? L"." : s.substr(0, pos);
    }

    static std::wstring GetConfigPath() {
        return GetExeDir() + L"\\settings.ini";
    }

    void Save() const {
        std::wstring path = GetConfigPath();
        auto writeInt = [&](const wchar_t* sec, const wchar_t* key, int val) {
            WritePrivateProfileStringW(sec, key, std::to_wstring(val).c_str(), path.c_str());
        };
        auto writeFloat = [&](const wchar_t* sec, const wchar_t* key, float val) {
            wchar_t buf[64];
            swprintf_s(buf, L"%.3f", val);
            WritePrivateProfileStringW(sec, key, buf, path.c_str());
        };

        writeInt(L"Window", L"PosX", posX);
        writeInt(L"Window", L"PosY", posY);
        writeFloat(L"Window", L"Scale", scale);
        writeFloat(L"Window", L"FontScale", fontScale);
        writeInt(L"Visual", L"Shape", (int)shape);
        writeInt(L"Visual", L"ThemeMode", (int)themeMode);
        writeFloat(L"Visual", L"Transparency", transparency);
        writeFloat(L"Visual", L"Refraction", refraction);
        writeInt(L"Visual", L"TextOutline", textOutline ? 1 : 0);
        writeInt(L"Behavior", L"ShowOverlay", showOverlay ? 1 : 0);
        writeInt(L"Behavior", L"AlwaysOnTop", alwaysOnTop ? 1 : 0);
        writeInt(L"Behavior", L"EdgeAutoHide", edgeAutoHide ? 1 : 0);
        writeInt(L"Behavior", L"ClampToScreen", clampToScreen ? 1 : 0);
        writeInt(L"Behavior", L"LockPosition", lockPosition ? 1 : 0);
        writeInt(L"Behavior", L"ClickCycleShape", clickCycleShape ? 1 : 0);
        writeInt(L"Behavior", L"CloseToTray", closeToTray ? 1 : 0);
        writeInt(L"Behavior", L"ShowDashboardOnStart", showDashboardOnStart ? 1 : 0);
        writeInt(L"Behavior", L"AutoStart", autoStart ? 1 : 0);
        writeInt(L"Behavior", L"OrbMetricIndex", orbMetricIndex);
        writeInt(L"Prank", L"RandomJump", prankRandomJump ? 1 : 0);
        writeInt(L"Prank", L"MegaGrow", prankMegaGrow ? 1 : 0);
        writeInt(L"Prank", L"UseCard", prankUseCard ? 1 : 0);
        writeInt(L"Prank", L"ExitShow", prankExitShow ? 1 : 0);
        writeInt(L"Performance", L"RenderFps", renderFps);
        writeInt(L"Performance", L"SampleIntervalMs", sampleIntervalMs);

        writeInt(L"Modules", L"CPU", showCpu ? 1 : 0);
        writeInt(L"Modules", L"GPU", showGpu ? 1 : 0);
        writeInt(L"Modules", L"NetDown", showNetDown ? 1 : 0);
        writeInt(L"Modules", L"NetUp", showNetUp ? 1 : 0);
        writeInt(L"Modules", L"RAM", showRam ? 1 : 0);
        writeInt(L"Modules", L"Disk", showDisk ? 1 : 0);
        writeInt(L"Modules", L"Battery", showBattery ? 1 : 0);
        writeInt(L"Modules", L"Clock", showClock ? 1 : 0);
        writeInt(L"Modules", L"Ping", showPing ? 1 : 0);
        WritePrivateProfileStringW(L"Modules", L"PingHost", pingHost.c_str(), path.c_str());

        writeInt(L"Custom", L"Count", (int)customModules.size());
        for (size_t i = 0; i < customModules.size(); ++i) {
            std::wstring sec = L"Custom_" + std::to_wstring(i);
            WritePrivateProfileStringW(sec.c_str(), L"Name", customModules[i].name.c_str(), path.c_str());
            WritePrivateProfileStringW(sec.c_str(), L"Command", customModules[i].command.c_str(), path.c_str());
            WritePrivateProfileStringW(sec.c_str(), L"Unit", customModules[i].unit.c_str(), path.c_str());
            writeInt(sec.c_str(), L"Interval", customModules[i].intervalSec);
            writeInt(sec.c_str(), L"Enabled", customModules[i].enabled ? 1 : 0);
        }
    }

    void Load() {
        std::wstring path = GetConfigPath();
        auto readInt = [&](const wchar_t* sec, const wchar_t* key, int def) {
            return (int)GetPrivateProfileIntW(sec, key, def, path.c_str());
        };
        auto readFloat = [&](const wchar_t* sec, const wchar_t* key, float def) {
            wchar_t buf[64] = {0};
            wchar_t defBuf[64];
            swprintf_s(defBuf, L"%.3f", def);
            GetPrivateProfileStringW(sec, key, defBuf, buf, 64, path.c_str());
            try { return std::stof(buf); } catch (...) { return def; }
        };
        auto readStr = [&](const wchar_t* sec, const wchar_t* key, const wchar_t* def) {
            wchar_t buf[512] = {0};
            GetPrivateProfileStringW(sec, key, def, buf, 512, path.c_str());
            return std::wstring(buf);
        };

        posX = readInt(L"Window", L"PosX", 120);
        posY = readInt(L"Window", L"PosY", 120);
        scale = std::clamp(readFloat(L"Window", L"Scale", 1.0f), 0.65f, 2.0f);
        fontScale = std::clamp(readFloat(L"Window", L"FontScale", 1.0f), 0.70f, 1.60f);
        shape = (WidgetShape)std::clamp(readInt(L"Visual", L"Shape", 0), 0, 4);
        themeMode = (ThemeMode)std::clamp(readInt(L"Visual", L"ThemeMode", 0), 0, 2);
        transparency = std::clamp(readFloat(L"Visual", L"Transparency", 0.72f), 0.0f, 1.0f);
        refraction = std::clamp(readFloat(L"Visual", L"Refraction", 58.0f), 0.0f, 120.0f);
        textOutline = readInt(L"Visual", L"TextOutline", 1) != 0;
        showOverlay = readInt(L"Behavior", L"ShowOverlay", 1) != 0;
        alwaysOnTop = readInt(L"Behavior", L"AlwaysOnTop", 1) != 0;
        edgeAutoHide = readInt(L"Behavior", L"EdgeAutoHide", 1) != 0;
        clampToScreen = readInt(L"Behavior", L"ClampToScreen", 0) != 0;
        lockPosition = readInt(L"Behavior", L"LockPosition", 0) != 0;
        clickCycleShape = readInt(L"Behavior", L"ClickCycleShape", 0) != 0;
        closeToTray = readInt(L"Behavior", L"CloseToTray", 1) != 0;
        showDashboardOnStart = readInt(L"Behavior", L"ShowDashboardOnStart", 1) != 0;
        autoStart = readInt(L"Behavior", L"AutoStart", 0) != 0;
        orbMetricIndex = std::clamp(readInt(L"Behavior", L"OrbMetricIndex", 0), 0, 3);
        prankRandomJump = readInt(L"Prank", L"RandomJump", 0) != 0;
        prankMegaGrow = readInt(L"Prank", L"MegaGrow", 0) != 0;
        prankUseCard = readInt(L"Prank", L"UseCard", 0) != 0;
        prankExitShow = readInt(L"Prank", L"ExitShow", 0) != 0;
        renderFps = std::clamp(readInt(L"Performance", L"RenderFps", 0), 0, 144);
        sampleIntervalMs = std::clamp(readInt(L"Performance", L"SampleIntervalMs", 900), 200, 3000);

        showCpu = readInt(L"Modules", L"CPU", 1) != 0;
        showGpu = readInt(L"Modules", L"GPU", 1) != 0;
        showNetDown = readInt(L"Modules", L"NetDown", 1) != 0;
        showNetUp = readInt(L"Modules", L"NetUp", 1) != 0;
        showRam = readInt(L"Modules", L"RAM", 1) != 0;
        showDisk = readInt(L"Modules", L"Disk", 0) != 0;
        showBattery = readInt(L"Modules", L"Battery", 0) != 0;
        showClock = readInt(L"Modules", L"Clock", 0) != 0;
        showPing = readInt(L"Modules", L"Ping", 0) != 0;
        pingHost = readStr(L"Modules", L"PingHost", L"223.5.5.5");

        customModules.clear();
        int cnt = std::clamp(readInt(L"Custom", L"Count", 0), 0, 12);
        for (int i = 0; i < cnt; ++i) {
            std::wstring sec = L"Custom_" + std::to_wstring(i);
            CustomModule cm;
            cm.name = readStr(sec.c_str(), L"Name", L"自定义");
            cm.command = readStr(sec.c_str(), L"Command", L"");
            cm.unit = readStr(sec.c_str(), L"Unit", L"");
            cm.intervalSec = std::clamp(readInt(sec.c_str(), L"Interval", 5), 1, 300);
            cm.enabled = readInt(sec.c_str(), L"Enabled", 1) != 0;
            if (!cm.name.empty() && !cm.command.empty()) {
                customModules.push_back(cm);
            }
        }
    }

    static void ApplyAutoStart(bool enable) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
            if (enable) {
                wchar_t exePath[MAX_PATH] = {0};
                GetModuleFileNameW(nullptr, exePath, MAX_PATH);
                std::wstring val = L"\"" + std::wstring(exePath) + L"\"";
                RegSetValueExW(hKey, L"LiquidGlassMonitor", 0, REG_SZ,
                    (const BYTE*)val.c_str(), (DWORD)((val.size() + 1) * sizeof(wchar_t)));
            } else {
                RegDeleteValueW(hKey, L"LiquidGlassMonitor");
            }
            RegCloseKey(hKey);
        }
    }
};
