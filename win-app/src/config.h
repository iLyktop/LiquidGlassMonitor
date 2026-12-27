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
    Card = 0,     // 圆角卡片
    Capsule = 1,  // 极简胶囊
    Orb = 2,      // 悬浮圆球
    Tile = 3,     // 紧凑方砖
    Vertical = 4  // 竖向侧边条
};

enum class ThemeMode : int {
    Auto = 0,     // 自适应背景亮度
    LightBg = 1,  // 浅色背景模式 (深色文字)
    DarkBg = 2    // 深色背景模式 (浅色文字)
};

enum class TextOutlineMode : int {
    Auto = 0,                  // 自动反色描边 (暗底白字包黑边 / 亮底黑字包白边)
    Off = 1,                   // 关闭描边
    WhiteTextBlackOutline = 2, // 始终白字包黑边
    BlackTextWhiteOutline = 3  // 始终黑字包白边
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
    // Window position & scale
    int posX = 120;
    int posY = 120;
    float scale = 1.0f; // 0.65 - 2.0

    // Visual & behavior
    WidgetShape shape = WidgetShape::Card;
    ThemeMode themeMode = ThemeMode::Auto;
    TextOutlineMode textOutlineMode = TextOutlineMode::Auto;
    float transparency = 0.72f;  // 0.0 (frosted) - 1.0 (crystal clear)
    float refraction = 58.0f;    // 0.0 - 120.0
    bool enableShadow = false;   // Default OFF: zero murky background shadow sheet!
    bool alwaysOnTop = true;
    bool edgeAutoHide = true;
    bool clickThrough = false;
    bool autoStart = false;
    bool closeToTray = true;     // Hide main panel to system tray on close
    bool showOverlay = true;
    int orbMetricIndex = 0;      // 0=CPU, 1=GPU, 2=RAM, 3=NET

    // Built-in modules enabled flags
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

    // User custom modules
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
        writeInt(L"Visual", L"Shape", (int)shape);
        writeInt(L"Visual", L"ThemeMode", (int)themeMode);
        writeInt(L"Visual", L"TextOutlineMode", (int)textOutlineMode);
        writeFloat(L"Visual", L"Transparency", transparency);
        writeFloat(L"Visual", L"Refraction", refraction);
        writeInt(L"Visual", L"EnableShadow", enableShadow ? 1 : 0);
        writeInt(L"Behavior", L"AlwaysOnTop", alwaysOnTop ? 1 : 0);
        writeInt(L"Behavior", L"EdgeAutoHide", edgeAutoHide ? 1 : 0);
        writeInt(L"Behavior", L"AutoStart", autoStart ? 1 : 0);
        writeInt(L"Behavior", L"CloseToTray", closeToTray ? 1 : 0);
        writeInt(L"Behavior", L"ShowOverlay", showOverlay ? 1 : 0);
        writeInt(L"Behavior", L"OrbMetricIndex", orbMetricIndex);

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
        shape = (WidgetShape)std::clamp(readInt(L"Visual", L"Shape", 0), 0, 4);
        themeMode = (ThemeMode)std::clamp(readInt(L"Visual", L"ThemeMode", 0), 0, 2);
        textOutlineMode = (TextOutlineMode)std::clamp(readInt(L"Visual", L"TextOutlineMode", 0), 0, 3);
        transparency = std::clamp(readFloat(L"Visual", L"Transparency", 0.72f), 0.0f, 1.0f);
        refraction = std::clamp(readFloat(L"Visual", L"Refraction", 58.0f), 0.0f, 120.0f);
        enableShadow = readInt(L"Visual", L"EnableShadow", 0) != 0;
        alwaysOnTop = readInt(L"Behavior", L"AlwaysOnTop", 1) != 0;
        edgeAutoHide = readInt(L"Behavior", L"EdgeAutoHide", 1) != 0;
        autoStart = IsAutoStartRegistered() || (readInt(L"Behavior", L"AutoStart", 0) != 0);
        closeToTray = readInt(L"Behavior", L"CloseToTray", 1) != 0;
        showOverlay = readInt(L"Behavior", L"ShowOverlay", 1) != 0;
        orbMetricIndex = std::clamp(readInt(L"Behavior", L"OrbMetricIndex", 0), 0, 3);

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

    static bool IsAutoStartRegistered() {
        HKEY hKey = nullptr;
        bool exists = false;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            DWORD type = 0, sz = 0;
            if (RegQueryValueExW(hKey, L"LiquidGlassMonitor", nullptr, &type, nullptr, &sz) == ERROR_SUCCESS && sz > 2) {
                exists = true;
            }
            RegCloseKey(hKey);
        }
        return exists;
    }

    static void ApplyAutoStart(bool enable) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
            if (enable) {
                wchar_t exePath[MAX_PATH] = {0};
                GetModuleFileNameW(nullptr, exePath, MAX_PATH);
                std::wstring val = L"\"" + std::wstring(exePath) + L"\" --minimized";
                RegSetValueExW(hKey, L"LiquidGlassMonitor", 0, REG_SZ,
                    (const BYTE*)val.c_str(), (DWORD)((val.size() + 1) * sizeof(wchar_t)));
            } else {
                RegDeleteValueW(hKey, L"LiquidGlassMonitor");
            }
            RegCloseKey(hKey);
        }
    }
};
