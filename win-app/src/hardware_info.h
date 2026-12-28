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
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <dxgi.h>
#include <iphlpapi.h>
#include <string>
#include <vector>
#include <sstream>
#include <cstdio>
#include <algorithm>

struct GpuInfo {
    std::wstring name;
    double vramGB = 0.0;
    double sharedGB = 0.0;
};

struct DiskVolumeInfo {
    std::wstring root;
    std::wstring label;
    std::wstring fs;
    double totalGB = 0.0;
    double freeGB = 0.0;
};

struct NetAdapterInfo {
    std::wstring name;
    std::wstring ipv4;
    double linkMbps = 0.0;
};

struct DisplayInfo {
    std::wstring name;
    int width = 0;
    int height = 0;
    int refreshHz = 0;
};

struct WindowsHardwareInventory {
    std::wstring cpuName;
    int cpuLogicalCores = 0;
    int cpuBaseMhz = 0;
    std::wstring cpuArch;

    double ramTotalGB = 0.0;
    std::wstring motherboardVendor;
    std::wstring motherboardProduct;
    std::wstring biosVersion;
    std::wstring biosDate;

    std::wstring osProductName;
    std::wstring osBuild;
    std::wstring computerName;
    std::wstring uptimeStr;

    std::vector<GpuInfo> gpus;
    std::vector<DiskVolumeInfo> disks;
    std::vector<NetAdapterInfo> nets;
    std::vector<DisplayInfo> displays;

    static std::wstring ReadRegStr(HKEY root, const wchar_t* subkey, const wchar_t* valueName) {
        HKEY hk = nullptr;
        if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return L"";
        wchar_t buf[512] = {0};
        DWORD sz = sizeof(buf);
        DWORD type = 0;
        std::wstring res;
        if (RegQueryValueExW(hk, valueName, nullptr, &type, (LPBYTE)buf, &sz) == ERROR_SUCCESS &&
            (type == REG_SZ || type == REG_EXPAND_SZ)) {
            res = buf;
            while (!res.empty() && (res.back() == L' ' || res.back() == L'\t')) res.pop_back();
            size_t st = res.find_first_not_of(L" \t");
            if (st != std::wstring::npos && st > 0) res = res.substr(st);
        }
        RegCloseKey(hk);
        return res;
    }

    static DWORD ReadRegDword(HKEY root, const wchar_t* subkey, const wchar_t* valueName) {
        HKEY hk = nullptr;
        if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return 0;
        DWORD val = 0, sz = sizeof(val), type = 0;
        if (RegQueryValueExW(hk, valueName, nullptr, &type, (LPBYTE)&val, &sz) != ERROR_SUCCESS || type != REG_DWORD) {
            val = 0;
        }
        RegCloseKey(hk);
        return val;
    }

    static WindowsHardwareInventory Collect() {
        WindowsHardwareInventory inv;

        // 1. CPU
        inv.cpuName = ReadRegStr(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
        if (inv.cpuName.empty()) inv.cpuName = L"Unknown Processor";
        inv.cpuBaseMhz = (int)ReadRegDword(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"~MHz");

        SYSTEM_INFO si{};
        GetNativeSystemInfo(&si);
        inv.cpuLogicalCores = (int)si.dwNumberOfProcessors;
        switch (si.wProcessorArchitecture) {
            case PROCESSOR_ARCHITECTURE_AMD64: inv.cpuArch = L"x86_64 (AMD64)"; break;
            case PROCESSOR_ARCHITECTURE_ARM64: inv.cpuArch = L"ARM64"; break;
            default: inv.cpuArch = L"x86"; break;
        }

        // 2. RAM
        MEMORYSTATUSEX mem{};
        mem.dwLength = sizeof(mem);
        if (GlobalMemoryStatusEx(&mem)) {
            inv.ramTotalGB = (double)mem.ullTotalPhys / (1024.0 * 1024.0 * 1024.0);
        }

        // 3. Motherboard & BIOS
        inv.motherboardVendor = ReadRegStr(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"BaseBoardManufacturer");
        inv.motherboardProduct = ReadRegStr(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"BaseBoardProduct");
        if (inv.motherboardProduct.empty()) {
            inv.motherboardProduct = ReadRegStr(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemProductName");
        }
        inv.biosVersion = ReadRegStr(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"BIOSVersion");
        inv.biosDate = ReadRegStr(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"BIOSReleaseDate");

        // 4. OS & Hostname & Uptime
        inv.osProductName = ReadRegStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductName");
        std::wstring buildStr = ReadRegStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber");
        std::wstring dispVer = ReadRegStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"DisplayVersion");
        int buildNum = 0;
        try { buildNum = std::stoi(buildStr); } catch (...) {}
        if (buildNum >= 22000 && inv.osProductName.find(L"Windows 10") != std::wstring::npos) {
            size_t p = inv.osProductName.find(L"Windows 10");
            inv.osProductName.replace(p, 10, L"Windows 11");
        }
        inv.osBuild = (dispVer.empty() ? L"" : dispVer + L" ") + L"(Build " + buildStr + L")";

        wchar_t compBuf[128] = {0};
        DWORD compLen = 128;
        if (GetComputerNameW(compBuf, &compLen)) inv.computerName = compBuf;

        ULONGLONG upSec = GetTickCount64() / 1000ULL;
        wchar_t upBuf[64];
        swprintf_s(upBuf, L"%llu 天 %llu 时 %llu 分", upSec / 86400ULL, (upSec % 86400ULL) / 3600ULL, (upSec % 3600ULL) / 60ULL);
        inv.uptimeStr = upBuf;

        // 5. GPUs via DXGI
        IDXGIFactory* factory = nullptr;
        if (SUCCEEDED(CreateDXGIFactory(__uuidof(IDXGIFactory), (void**)&factory)) && factory) {
            IDXGIAdapter* adapter = nullptr;
            for (UINT i = 0; factory->EnumAdapters(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
                DXGI_ADAPTER_DESC desc{};
                if (SUCCEEDED(adapter->GetDesc(&desc))) {
                    std::wstring nm(desc.Description);
                    if (nm.find(L"Microsoft Basic Render") == std::wstring::npos) {
                        GpuInfo gi;
                        gi.name = nm;
                        gi.vramGB = (double)desc.DedicatedVideoMemory / (1024.0 * 1024.0 * 1024.0);
                        gi.sharedGB = (double)desc.SharedSystemMemory / (1024.0 * 1024.0 * 1024.0);
                        inv.gpus.push_back(gi);
                    }
                }
                adapter->Release();
            }
            factory->Release();
        }

        // 6. Disks
        wchar_t drives[512] = {0};
        DWORD dlen = GetLogicalDriveStringsW(511, drives);
        for (wchar_t* p = drives; p < drives + dlen && *p; p += wcslen(p) + 1) {
            UINT dt = GetDriveTypeW(p);
            if (dt != DRIVE_FIXED && dt != DRIVE_REMOVABLE) continue;
            ULARGE_INTEGER avail{}, total{}, freeB{};
            if (GetDiskFreeSpaceExW(p, &avail, &total, &freeB) && total.QuadPart > 0) {
                DiskVolumeInfo dv;
                dv.root = p;
                wchar_t volName[128] = {0}, fsName[64] = {0};
                GetVolumeInformationW(p, volName, 128, nullptr, nullptr, nullptr, fsName, 64);
                dv.label = volName;
                dv.fs = fsName;
                dv.totalGB = (double)total.QuadPart / (1024.0 * 1024.0 * 1024.0);
                dv.freeGB = (double)freeB.QuadPart / (1024.0 * 1024.0 * 1024.0);
                inv.disks.push_back(dv);
            }
        }

        // 7. Network Adapters
        ULONG bufSz = 16384;
        std::vector<BYTE> netBuf(bufSz);
        auto* addrs = (PIP_ADAPTER_ADDRESSES)netBuf.data();
        if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                 nullptr, addrs, &bufSz) == ERROR_BUFFER_OVERFLOW) {
            netBuf.resize(bufSz);
            addrs = (PIP_ADAPTER_ADDRESSES)netBuf.data();
        }
        if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                 nullptr, addrs, &bufSz) == NO_ERROR) {
            for (auto* a = addrs; a; a = a->Next) {
                if (a->OperStatus != IfOperStatusUp) continue;
                if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->IfType == IF_TYPE_TUNNEL) continue;
                NetAdapterInfo ni;
                ni.name = a->FriendlyName ? a->FriendlyName : (a->Description ? a->Description : L"网卡");
                ni.linkMbps = (double)a->ReceiveLinkSpeed / 1000000.0;
                for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
                    if (u->Address.lpSockaddr && u->Address.lpSockaddr->sa_family == AF_INET) {
                        char ipStr[64] = {0};
                        auto* sin = (sockaddr_in*)u->Address.lpSockaddr;
                        inet_ntop(AF_INET, &sin->sin_addr, ipStr, sizeof(ipStr));
                        wchar_t wip[64] = {0};
                        MultiByteToWideChar(CP_ACP, 0, ipStr, -1, wip, 64);
                        ni.ipv4 = wip;
                        break;
                    }
                }
                if (!ni.ipv4.empty()) inv.nets.push_back(ni);
            }
        }

        // 8. Displays
        DISPLAY_DEVICEW dd{};
        dd.cb = sizeof(dd);
        for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dd, 0); ++i) {
            if (!(dd.StateFlags & DISPLAY_DEVICE_ACTIVE)) continue;
            DEVMODEW dm{};
            dm.dmSize = sizeof(dm);
            if (EnumDisplaySettingsW(dd.DeviceName, ENUM_CURRENT_SETTINGS, &dm)) {
                DisplayInfo di;
                di.name = L"显示器 " + std::to_wstring(inv.displays.size() + 1);
                di.width = (int)dm.dmPelsWidth;
                di.height = (int)dm.dmPelsHeight;
                di.refreshHz = (int)dm.dmDisplayFrequency;
                inv.displays.push_back(di);
            }
        }

        return inv;
    }

    std::wstring ToSummaryText() const {
        std::wostringstream ss;
        wchar_t buf[128];
        ss << L"=== 电脑硬件配置报告 (LiquidGlass Monitor) ===\r\n";
        ss << L"系统: " << osProductName << L" " << osBuild << L" (" << computerName << L")\r\n";
        ss << L"CPU: " << cpuName << L" (" << cpuLogicalCores << L" 线程, " << cpuBaseMhz << L" MHz, " << cpuArch << L")\r\n";
        swprintf_s(buf, L"%.1f GB", ramTotalGB);
        ss << L"内存: " << buf << L"\r\n";
        if (!motherboardProduct.empty()) {
            ss << L"主板: " << motherboardVendor << L" " << motherboardProduct << L" (BIOS " << biosVersion << L")\r\n";
        }
        for (const auto& g : gpus) {
            swprintf_s(buf, L"%.1f GB 显存", g.vramGB);
            ss << L"显卡: " << g.name << L" (" << buf << L")\r\n";
        }
        for (const auto& d : disks) {
            swprintf_s(buf, L"%.0f GB / %.0f GB 可用", d.freeGB, d.totalGB);
            ss << L"磁盘 " << d.root << L" [" << d.fs << L"]: " << buf << L"\r\n";
        }
        for (const auto& m : displays) {
            ss << m.name << L": " << m.width << L"x" << m.height << L" @ " << m.refreshHz << L"Hz\r\n";
        }
        return ss.str();
    }
};
