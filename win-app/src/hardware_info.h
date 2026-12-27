#pragma once
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <dxgi1_2.h>
#include <iphlpapi.h>
#include <cpuid.h>

#include <string>
#include <vector>
#include <sstream>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdint>

struct HardwareKV {
    std::wstring key;
    std::wstring value;
};

struct StorageVolumeInfo {
    std::wstring root;
    std::wstring label;
    std::wstring fs;
    double totalGB = 0.0;
    double usedGB = 0.0;
    double freeGB = 0.0;
    float usedRatio = 0.0f;
};

struct MemorySlotInfo {
    std::wstring locator;
    std::wstring type;
    std::wstring manufacturer;
    std::wstring partNumber;
    uint32_t sizeMB = 0;
    uint32_t speedMTs = 0;
};

struct GpuAdapterInfo {
    std::wstring name;
    std::wstring vendor;
    double vramGB = 0.0;
    double sharedGB = 0.0;
    int tempC = -1;
    int powerW = -1;
    int fanPct = -1;
    int gpuClockMHz = -1;
    int memClockMHz = -1;
    double nvVramUsedGB = -1.0;
};

struct MonitorDisplayInfo {
    std::wstring name;
    int width = 0;
    int height = 0;
    int refreshHz = 0;
    int bpp = 0;
    bool primary = false;
};

struct NetAdapterInfo {
    std::wstring name;
    std::wstring desc;
    std::wstring ipv4;
    std::wstring mac;
    std::wstring linkSpeed;
};

struct PcHardwareReport {
    // Summary / Hero
    std::wstring computerName;
    std::wstring userName;
    std::wstring osName;
    std::wstring osBuild;
    std::wstring uptimeStr;

    // CPU
    std::wstring cpuBrand;
    std::wstring cpuVendor;
    int physicalCores = 0;
    int logicalThreads = 0;
    int baseMHz = 0;
    int l1CacheKB = 0;
    int l2CacheKB = 0;
    int l3CacheKB = 0;
    std::wstring isaFeatures;

    // Motherboard & BIOS (SMBIOS)
    std::wstring sysManufacturer;
    std::wstring sysProduct;
    std::wstring boardManufacturer;
    std::wstring boardProduct;
    std::wstring boardVersion;
    std::wstring biosVendor;
    std::wstring biosVersion;
    std::wstring biosDate;

    // Memory
    double ramTotalGB = 0.0;
    double ramUsedGB = 0.0;
    double ramAvailGB = 0.0;
    double pageTotalGB = 0.0;
    int ramLoadPct = 0;
    std::vector<MemorySlotInfo> memSlots;

    // GPU & Monitors
    std::vector<GpuAdapterInfo> gpus;
    std::vector<MonitorDisplayInfo> monitors;

    // Storage
    std::vector<StorageVolumeInfo> volumes;
    std::vector<std::wstring> physicalDisks;

    // Network
    std::vector<NetAdapterInfo> networks;

    // Battery / Power
    int batteryPct = -1;
    bool batteryCharging = false;
    std::wstring powerSummary;

    std::wstring FormatClipboardReport() const {
        std::wostringstream ss;
        ss << L"========== LiquidGlass Monitor 硬件配置报告 ==========\r\n";
        ss << L"计算机名: " << computerName << L" (" << userName << L")\r\n";
        ss << L"操作系统: " << osName << L" (" << osBuild << L")\r\n";
        ss << L"开机时长: " << uptimeStr << L"\r\n\r\n";

        ss << L"[处理器 CPU]\r\n";
        ss << L"  型号: " << cpuBrand << L"\r\n";
        ss << L"  规格: " << physicalCores << L" 核 " << logicalThreads << L" 线程  基准 " << baseMHz << L" MHz\r\n";
        ss << L"  缓存: L1 " << l1CacheKB << L" KB / L2 " << l2CacheKB << L" KB / L3 " << (l3CacheKB / 1024) << L" MB\r\n";
        ss << L"  指令集: " << isaFeatures << L"\r\n\r\n";

        ss << L"[主板与 BIOS]\r\n";
        if (!sysProduct.empty()) ss << L"  整机: " << sysManufacturer << L" " << sysProduct << L"\r\n";
        ss << L"  主板: " << boardManufacturer << L" " << boardProduct << L"\r\n";
        ss << L"  BIOS: " << biosVendor << L" " << biosVersion << L" (" << biosDate << L")\r\n\r\n";

        ss << L"[显卡与显示器]\r\n";
        for (const auto& g : gpus) {
            wchar_t b[256];
            swprintf_s(b, L"  GPU: %s (显存 %.1f GB, 共享 %.1f GB)", g.name.c_str(), g.vramGB, g.sharedGB);
            ss << b;
            if (g.tempC >= 0) {
                swprintf_s(b, L" | %d°C", g.tempC);
                ss << b;
            }
            if (g.powerW >= 0) {
                swprintf_s(b, L" | %dW", g.powerW);
                ss << b;
            }
            ss << L"\r\n";
        }
        for (const auto& m : monitors) {
            wchar_t b[160];
            swprintf_s(b, L"  显示器: %dx%d @%dHz%s\r\n", m.width, m.height, m.refreshHz, m.primary ? L" (主屏)" : L"");
            ss << b;
        }
        ss << L"\r\n";

        ss << L"[内存 RAM]\r\n";
        {
            wchar_t b[160];
            swprintf_s(b, L"  总容量: %.1f GB (已用 %.1f GB / %d%%)\r\n", ramTotalGB, ramUsedGB, ramLoadPct);
            ss << b;
        }
        for (const auto& sl : memSlots) {
            wchar_t b[200];
            swprintf_s(b, L"  插槽 %s: %.0f GB %s %u MT/s %s\r\n",
                sl.locator.c_str(), sl.sizeMB / 1024.0, sl.type.c_str(), sl.speedMTs, sl.manufacturer.c_str());
            ss << b;
        }
        ss << L"\r\n";

        ss << L"[存储磁盘]\r\n";
        for (const auto& d : physicalDisks) {
            ss << L"  物理盘: " << d << L"\r\n";
        }
        for (const auto& v : volumes) {
            wchar_t b[200];
            swprintf_s(b, L"  分区 %s (%s %s): 已用 %.1f GB / 总计 %.1f GB (剩余 %.1f GB)\r\n",
                v.root.c_str(), v.label.c_str(), v.fs.c_str(), v.usedGB, v.totalGB, v.freeGB);
            ss << b;
        }
        ss << L"\r\n";

        ss << L"[网络适配器]\r\n";
        for (const auto& n : networks) {
            ss << L"  " << n.name << L" (" << n.desc << L") | IP: " << n.ipv4 << L" | MAC: " << n.mac << L" | " << n.linkSpeed << L"\r\n";
        }
        ss << L"\r\n[电源] " << powerSummary << L"\r\n";
        return ss.str();
    }
};

class HardwareInspector {
public:
    static PcHardwareReport ReadAll() {
        PcHardwareReport r;
        ReadOsAndSystem(r);
        ReadCpuInfo(r);
        ReadSmbiosInfo(r);
        ReadMemoryStatus(r);
        ReadGpusAndNvml(r);
        ReadMonitors(r);
        ReadStorage(r);
        ReadNetworks(r);
        ReadPower(r);
        return r;
    }

private:
    static std::wstring NarrowToWide(const std::string& s) {
        if (s.empty()) return L"";
        int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
        if (n <= 0) n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), nullptr, 0);
        if (n <= 0) return L"";
        std::wstring w(n, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
        return TrimW(w);
    }

    static std::wstring TrimW(std::wstring s) {
        while (!s.empty() && (s.front() == L' ' || s.front() == L'\t' || s.front() == L'\r' || s.front() == L'\n' || s.front() == L'\0')) s.erase(s.begin());
        while (!s.empty() && (s.back() == L' ' || s.back() == L'\t' || s.back() == L'\r' || s.back() == L'\n' || s.back() == L'\0')) s.pop_back();
        return s;
    }

    static std::wstring ReadRegString(HKEY root, const wchar_t* subkey, const wchar_t* valName) {
        HKEY hk = nullptr;
        if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return L"";
        wchar_t buf[512] = {0};
        DWORD sz = sizeof(buf);
        DWORD type = 0;
        std::wstring out;
        if (RegQueryValueExW(hk, valName, nullptr, &type, (BYTE*)buf, &sz) == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) {
            out = TrimW(buf);
        }
        RegCloseKey(hk);
        return out;
    }

    static DWORD ReadRegDword(HKEY root, const wchar_t* subkey, const wchar_t* valName, DWORD def = 0) {
        HKEY hk = nullptr;
        if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return def;
        DWORD val = def, sz = sizeof(DWORD), type = 0;
        RegQueryValueExW(hk, valName, nullptr, &type, (BYTE*)&val, &sz);
        RegCloseKey(hk);
        return val;
    }

    static void ReadOsAndSystem(PcHardwareReport& r) {
        wchar_t cbuf[128] = {0}; DWORD csz = 128;
        if (GetComputerNameW(cbuf, &csz)) r.computerName = cbuf;
        wchar_t ubuf[128] = {0}; DWORD usz = 128;
        if (GetUserNameW(ubuf, &usz)) r.userName = ubuf;

        const wchar_t* cvKey = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
        std::wstring prod = ReadRegString(HKEY_LOCAL_MACHINE, cvKey, L"ProductName");
        std::wstring dispVer = ReadRegString(HKEY_LOCAL_MACHINE, cvKey, L"DisplayVersion");
        std::wstring buildStr = ReadRegString(HKEY_LOCAL_MACHINE, cvKey, L"CurrentBuildNumber");
        DWORD ubr = ReadRegDword(HKEY_LOCAL_MACHINE, cvKey, L"UBR", 0);

        int buildNum = 0;
        try { if (!buildStr.empty()) buildNum = std::stoi(buildStr); } catch (...) {}
        if (buildNum >= 22000 && prod.find(L"Windows 10") != std::wstring::npos) {
            size_t p = prod.find(L"Windows 10");
            prod.replace(p, 10, L"Windows 11");
        }
        r.osName = prod.empty() ? L"Windows" : prod;
        if (!dispVer.empty()) r.osName += L" " + dispVer;
        r.osBuild = L"Build " + buildStr + (ubr > 0 ? (L"." + std::to_wstring(ubr)) : L"");

        ULONGLONG ms = GetTickCount64();
        ULONGLONG secs = ms / 1000ULL;
        ULONGLONG days = secs / 86400ULL;
        ULONGLONG hrs = (secs % 86400ULL) / 3600ULL;
        ULONGLONG mins = (secs % 3600ULL) / 60ULL;
        wchar_t up[64];
        if (days > 0) swprintf_s(up, L"%llu 天 %llu 小时 %llu 分", days, hrs, mins);
        else swprintf_s(up, L"%llu 小时 %llu 分", hrs, mins);
        r.uptimeStr = up;
    }

    static void ReadCpuInfo(PcHardwareReport& r) {
        unsigned int eax = 0, ebx = 0, ecx = 0, edx = 0;
        char vendor[13] = {0};
        if (__get_cpuid(0, &eax, &ebx, &ecx, &edx)) {
            memcpy(vendor + 0, &ebx, 4);
            memcpy(vendor + 4, &edx, 4);
            memcpy(vendor + 8, &ecx, 4);
            r.cpuVendor = NarrowToWide(vendor);
        }

        char brand[49] = {0};
        unsigned int maxExt = __get_cpuid_max(0x80000000, nullptr);
        if (maxExt >= 0x80000004) {
            for (unsigned int i = 0; i < 3; ++i) {
                __get_cpuid(0x80000002 + i, &eax, &ebx, &ecx, &edx);
                memcpy(brand + i * 16 + 0, &eax, 4);
                memcpy(brand + i * 16 + 4, &ebx, 4);
                memcpy(brand + i * 16 + 8, &ecx, 4);
                memcpy(brand + i * 16 + 12, &edx, 4);
            }
            r.cpuBrand = NarrowToWide(brand);
        }
        if (r.cpuBrand.empty()) {
            r.cpuBrand = ReadRegString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
        }
        r.baseMHz = (int)ReadRegDword(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"~MHz", 0);

        // ISA features
        std::vector<std::wstring> isa;
        if (__get_cpuid(1, &eax, &ebx, &ecx, &edx)) {
            if (ecx & (1u << 20)) isa.push_back(L"SSE4.2");
            if (ecx & (1u << 25)) isa.push_back(L"AES-NI");
            if (ecx & (1u << 28)) isa.push_back(L"AVX");
            if (ecx & (1u << 12)) isa.push_back(L"FMA3");
        }
        if (__get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx)) {
            if (ebx & (1u << 5)) isa.push_back(L"AVX2");
            if (ebx & (1u << 16)) isa.push_back(L"AVX-512");
            if (ebx & (1u << 29)) isa.push_back(L"SHA");
        }
        for (size_t i = 0; i < isa.size(); ++i) {
            if (i > 0) r.isaFeatures += L" · ";
            r.isaFeatures += isa[i];
        }
        if (r.isaFeatures.empty()) r.isaFeatures = L"x86_64";

        // Cores, threads, caches via GetLogicalProcessorInformationEx
        DWORD len = 0;
        GetLogicalProcessorInformationEx(RelationAll, nullptr, &len);
        if (len > 0) {
            std::vector<BYTE> buf(len);
            if (GetLogicalProcessorInformationEx(RelationAll, (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)buf.data(), &len)) {
                size_t offset = 0;
                while (offset < len) {
                    auto* info = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(buf.data() + offset);
                    if (info->Size == 0) break;
                    if (info->Relationship == RelationProcessorCore) {
                        r.physicalCores++;
                        for (WORD g = 0; g < info->Processor.GroupCount; ++g) {
                            KAFFINITY mask = info->Processor.GroupMask[g].Mask;
                            while (mask) { r.logicalThreads += (int)(mask & 1); mask >>= 1; }
                        }
                    } else if (info->Relationship == RelationCache) {
                        int kb = (int)(info->Cache.CacheSize / 1024);
                        if (info->Cache.Level == 1) r.l1CacheKB += kb;
                        else if (info->Cache.Level == 2) r.l2CacheKB += kb;
                        else if (info->Cache.Level == 3) r.l3CacheKB += kb;
                    }
                    offset += info->Size;
                }
            }
        }
        if (r.logicalThreads <= 0) {
            SYSTEM_INFO si{};
            GetNativeSystemInfo(&si);
            r.logicalThreads = (int)si.dwNumberOfProcessors;
            r.physicalCores = std::max(1, r.logicalThreads / 2);
        }
    }

    static std::wstring GetSmbiosString(const BYTE* tableEnd, const BYTE* strBase, BYTE index) {
        if (index == 0) return L"";
        const BYTE* p = strBase;
        BYTE cur = 1;
        while (p < tableEnd && *p != 0) {
            const char* start = (const char*)p;
            while (p < tableEnd && *p != 0) p++;
            if (cur == index) {
                return NarrowToWide(std::string(start, (const char*)p - start));
            }
            p++; // skip NUL
            cur++;
        }
        return L"";
    }

    static void ReadSmbiosInfo(PcHardwareReport& r) {
        constexpr DWORD RSMB = 0x52534D42; // 'RSMB'
        UINT size = GetSystemFirmwareTable(RSMB, 0, nullptr, 0);
        if (size <= 8 || size > 4 * 1024 * 1024) return;

        std::vector<BYTE> raw(size);
        if (GetSystemFirmwareTable(RSMB, 0, raw.data(), size) != size) return;

        // RawSMBIOSData header is 8 bytes
        const BYTE* p = raw.data() + 8;
        const BYTE* end = raw.data() + size;

        while (p + 4 <= end) {
            BYTE type = p[0];
            BYTE len = p[1];
            if (len < 4 || p + len > end) break;

            const BYTE* strStart = p + len;
            const BYTE* next = strStart;
            while (next + 1 < end && !(next[0] == 0 && next[1] == 0)) next++;
            if (next + 2 > end) break;
            const BYTE* tableEnd = next + 1;

            if (type == 0 && len >= 0x12) { // BIOS Information
                r.biosVendor = GetSmbiosString(tableEnd, strStart, p[4]);
                r.biosVersion = GetSmbiosString(tableEnd, strStart, p[5]);
                r.biosDate = GetSmbiosString(tableEnd, strStart, p[8]);
            } else if (type == 1 && len >= 0x08) { // System Information
                r.sysManufacturer = GetSmbiosString(tableEnd, strStart, p[4]);
                r.sysProduct = GetSmbiosString(tableEnd, strStart, p[5]);
            } else if (type == 2 && len >= 0x08) { // Baseboard Information
                r.boardManufacturer = GetSmbiosString(tableEnd, strStart, p[4]);
                r.boardProduct = GetSmbiosString(tableEnd, strStart, p[5]);
                r.boardVersion = GetSmbiosString(tableEnd, strStart, p[6]);
            } else if (type == 17 && len >= 0x17) { // Memory Device
                uint16_t rawSize = *(const uint16_t*)(p + 0x0C);
                uint32_t sizeMB = 0;
                if (rawSize == 0x7FFF && len >= 0x20) {
                    sizeMB = *(const uint32_t*)(p + 0x1C);
                } else if (rawSize != 0 && rawSize != 0xFFFF) {
                    sizeMB = (rawSize & 0x8000) ? ((rawSize & 0x7FFF) / 1024) : rawSize;
                }
                if (sizeMB > 0) {
                    MemorySlotInfo slot;
                    slot.sizeMB = sizeMB;
                    slot.locator = GetSmbiosString(tableEnd, strStart, p[0x10]);
                    BYTE mtype = p[0x12];
                    slot.type = (mtype == 0x18) ? L"DDR3"
                              : (mtype == 0x1A) ? L"DDR4"
                              : (mtype == 0x22) ? L"DDR5"
                              : (mtype == 0x1E) ? L"LPDDR4"
                              : (mtype == 0x23) ? L"LPDDR5"
                              : L"RAM";
                    if (len >= 0x17) slot.speedMTs = *(const uint16_t*)(p + 0x15);
                    if (len >= 0x19) slot.manufacturer = GetSmbiosString(tableEnd, strStart, p[0x17]);
                    if (len >= 0x1B) slot.partNumber = GetSmbiosString(tableEnd, strStart, p[0x1A]);
                    if (len >= 0x22) {
                        uint16_t confSpeed = *(const uint16_t*)(p + 0x20);
                        if (confSpeed > 0 && confSpeed < 30000) slot.speedMTs = confSpeed;
                    }
                    r.memSlots.push_back(slot);
                }
            } else if (type == 127) {
                break;
            }
            p = next + 2;
        }

        if (r.boardProduct.empty()) {
            const wchar_t* biosKey = L"HARDWARE\\DESCRIPTION\\System\\BIOS";
            r.boardManufacturer = ReadRegString(HKEY_LOCAL_MACHINE, biosKey, L"BaseBoardManufacturer");
            r.boardProduct = ReadRegString(HKEY_LOCAL_MACHINE, biosKey, L"BaseBoardProduct");
            r.biosVendor = ReadRegString(HKEY_LOCAL_MACHINE, biosKey, L"BIOSVendor");
            r.biosVersion = ReadRegString(HKEY_LOCAL_MACHINE, biosKey, L"BIOSVersion");
            r.biosDate = ReadRegString(HKEY_LOCAL_MACHINE, biosKey, L"BIOSReleaseDate");
        }
    }

    static void ReadMemoryStatus(PcHardwareReport& r) {
        MEMORYSTATUSEX ms{ sizeof(MEMORYSTATUSEX) };
        if (GlobalMemoryStatusEx(&ms)) {
            constexpr double GB = 1024.0 * 1024.0 * 1024.0;
            r.ramTotalGB = ms.ullTotalPhys / GB;
            r.ramAvailGB = ms.ullAvailPhys / GB;
            r.ramUsedGB = (ms.ullTotalPhys >= ms.ullAvailPhys ? ms.ullTotalPhys - ms.ullAvailPhys : 0) / GB;
            r.pageTotalGB = ms.ullTotalPageFile / GB;
            r.ramLoadPct = (int)ms.dwMemoryLoad;
        }
    }

    static void ReadGpusAndNvml(PcHardwareReport& r) {
        // Optional live NVIDIA NVML sensors
        struct NvmlSnap {
            bool ok = false;
            std::wstring name;
            int tempC = -1;
            int powerW = -1;
            int fanPct = -1;
            int gpuClk = -1;
            int memClk = -1;
            double usedGB = -1.0;
        } nv;

        HMODULE hNvml = LoadLibraryW(L"nvml.dll");
        if (!hNvml) hNvml = LoadLibraryW(L"C:\\Program Files\\NVIDIA Corporation\\NVSMI\\nvml.dll");
        if (hNvml) {
            using FnInit = int(*)();
            using FnShut = int(*)();
            using FnGetHandle = int(*)(unsigned int, void**);
            using FnGetTemp = int(*)(void*, int, unsigned int*);
            using FnGetPower = int(*)(void*, unsigned int*);
            using FnGetFan = int(*)(void*, unsigned int*);
            using FnGetClk = int(*)(void*, int, unsigned int*);
            struct NvMem { uint64_t total, free, used; };
            using FnGetMem = int(*)(void*, NvMem*);
            using FnGetName = int(*)(void*, char*, unsigned int);

            auto pInit = (FnInit)GetProcAddress(hNvml, "nvmlInit_v2");
            auto pShut = (FnShut)GetProcAddress(hNvml, "nvmlShutdown");
            auto pHdl = (FnGetHandle)GetProcAddress(hNvml, "nvmlDeviceGetHandleByIndex_v2");
            if (pInit && pHdl && pInit() == 0) {
                void* dev = nullptr;
                if (pHdl(0, &dev) == 0 && dev) {
                    nv.ok = true;
                    auto pName = (FnGetName)GetProcAddress(hNvml, "nvmlDeviceGetName");
                    auto pTemp = (FnGetTemp)GetProcAddress(hNvml, "nvmlDeviceGetTemperature");
                    auto pPow = (FnGetPower)GetProcAddress(hNvml, "nvmlDeviceGetPowerUsage");
                    auto pFan = (FnGetFan)GetProcAddress(hNvml, "nvmlDeviceGetFanSpeed");
                    auto pClk = (FnGetClk)GetProcAddress(hNvml, "nvmlDeviceGetClockInfo");
                    auto pMem = (FnGetMem)GetProcAddress(hNvml, "nvmlDeviceGetMemoryInfo");
                    char nb[96] = {0};
                    if (pName && pName(dev, nb, 96) == 0) nv.name = NarrowToWide(nb);
                    unsigned int v = 0;
                    if (pTemp && pTemp(dev, 0, &v) == 0) nv.tempC = (int)v;
                    if (pPow && pPow(dev, &v) == 0) nv.powerW = (int)(v / 1000);
                    if (pFan && pFan(dev, &v) == 0) nv.fanPct = (int)v;
                    if (pClk && pClk(dev, 0, &v) == 0) nv.gpuClk = (int)v;
                    if (pClk && pClk(dev, 2, &v) == 0) nv.memClk = (int)v;
                    NvMem m{};
                    if (pMem && pMem(dev, &m) == 0) nv.usedGB = m.used / (1024.0 * 1024.0 * 1024.0);
                }
                if (pShut) pShut();
            }
            FreeLibrary(hNvml);
        }

        IDXGIFactory1* fac = nullptr;
        if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&fac)) && fac) {
            for (UINT i = 0; i < 8; ++i) {
                IDXGIAdapter1* ad = nullptr;
                if (FAILED(fac->EnumAdapters1(i, &ad)) || !ad) break;
                DXGI_ADAPTER_DESC1 desc{};
                if (SUCCEEDED(ad->GetDesc1(&desc))) {
                    if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0) {
                        GpuAdapterInfo g;
                        g.name = TrimW(desc.Description);
                        g.vendor = (desc.VendorId == 0x10DE) ? L"NVIDIA"
                                 : (desc.VendorId == 0x1002) ? L"AMD"
                                 : (desc.VendorId == 0x8086) ? L"Intel"
                                 : L"GPU";
                        g.vramGB = desc.DedicatedVideoMemory / (1024.0 * 1024.0 * 1024.0);
                        g.sharedGB = desc.SharedSystemMemory / (1024.0 * 1024.0 * 1024.0);
                        if (nv.ok && desc.VendorId == 0x10DE) {
                            g.tempC = nv.tempC;
                            g.powerW = nv.powerW;
                            g.fanPct = nv.fanPct;
                            g.gpuClockMHz = nv.gpuClk;
                            g.memClockMHz = nv.memClk;
                            g.nvVramUsedGB = nv.usedGB;
                        }
                        r.gpus.push_back(g);
                    }
                }
                ad->Release();
            }
            fac->Release();
        }
    }

    static BOOL CALLBACK MonEnumProc(HMONITOR hMon, HDC, LPRECT, LPARAM lp) {
        auto* list = (std::vector<MonitorDisplayInfo>*)lp;
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hMon, &mi)) {
            DEVMODEW dm{};
            dm.dmSize = sizeof(dm);
            if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) {
                MonitorDisplayInfo m;
                m.name = mi.szDevice;
                m.width = (int)dm.dmPelsWidth;
                m.height = (int)dm.dmPelsHeight;
                m.refreshHz = (int)dm.dmDisplayFrequency;
                m.bpp = (int)dm.dmBitsPerPel;
                m.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
                list->push_back(m);
            }
        }
        return TRUE;
    }

    static void ReadMonitors(PcHardwareReport& r) {
        EnumDisplayMonitors(nullptr, nullptr, MonEnumProc, (LPARAM)&r.monitors);
    }

    static void ReadStorage(PcHardwareReport& r) {
        // Physical disk models from Registry disk\Enum
        DWORD diskCount = ReadRegDword(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\disk\\Enum", L"Count", 0);
        for (DWORD i = 0; i < std::min<DWORD>(diskCount, 12); ++i) {
            std::wstring key = std::to_wstring(i);
            std::wstring id = ReadRegString(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\disk\\Enum", key.c_str());
            if (!id.empty()) {
                std::wstring devPath = L"SYSTEM\\CurrentControlSet\\Enum\\" + id;
                std::wstring fname = ReadRegString(HKEY_LOCAL_MACHINE, devPath.c_str(), L"FriendlyName");
                if (!fname.empty()) r.physicalDisks.push_back(fname);
            }
        }

        wchar_t drives[256] = {0};
        DWORD n = GetLogicalDriveStringsW(255, drives);
        const wchar_t* p = drives;
        while (p < drives + n && *p) {
            UINT dt = GetDriveTypeW(p);
            if (dt == DRIVE_FIXED || dt == DRIVE_REMOVABLE) {
                ULARGE_INTEGER freeAvail{}, totalBytes{}, totalFree{};
                if (GetDiskFreeSpaceExW(p, &freeAvail, &totalBytes, &totalFree) && totalBytes.QuadPart > 0) {
                    StorageVolumeInfo v;
                    v.root = std::wstring(p, 2);
                    wchar_t lbl[128] = {0}, fs[64] = {0};
                    GetVolumeInformationW(p, lbl, 127, nullptr, nullptr, nullptr, fs, 63);
                    v.label = wcslen(lbl) > 0 ? lbl : L"本地磁盘";
                    v.fs = fs;
                    constexpr double GB = 1024.0 * 1024.0 * 1024.0;
                    v.totalGB = totalBytes.QuadPart / GB;
                    v.freeGB = freeAvail.QuadPart / GB;
                    v.usedGB = std::max(0.0, v.totalGB - v.freeGB);
                    v.usedRatio = (float)std::clamp(v.usedGB / std::max(0.01, v.totalGB), 0.0, 1.0);
                    r.volumes.push_back(v);
                }
            }
            p += wcslen(p) + 1;
        }
    }

    static void ReadNetworks(PcHardwareReport& r) {
        ULONG sz = 32768;
        std::vector<BYTE> buf(sz);
        auto* addrs = (PIP_ADAPTER_ADDRESSES)buf.data();
        if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, addrs, &sz) == ERROR_BUFFER_OVERFLOW) {
            buf.resize(sz);
            addrs = (PIP_ADAPTER_ADDRESSES)buf.data();
        }
        if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, addrs, &sz) != NO_ERROR) {
            return;
        }
        for (auto* a = addrs; a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp) continue;
            if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->IfType == IF_TYPE_TUNNEL) continue;
            NetAdapterInfo n;
            n.name = a->FriendlyName ? a->FriendlyName : L"网络";
            n.desc = a->Description ? a->Description : L"";
            if (a->PhysicalAddressLength == 6) {
                wchar_t mb[32];
                swprintf_s(mb, L"%02X:%02X:%02X:%02X:%02X:%02X",
                    a->PhysicalAddress[0], a->PhysicalAddress[1], a->PhysicalAddress[2],
                    a->PhysicalAddress[3], a->PhysicalAddress[4], a->PhysicalAddress[5]);
                n.mac = mb;
            }
            for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
                if (u->Address.lpSockaddr && u->Address.lpSockaddr->sa_family == AF_INET) {
                    char ip[64] = {0};
                    auto* sin = (sockaddr_in*)u->Address.lpSockaddr;
                    inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip));
                    n.ipv4 = NarrowToWide(ip);
                    break;
                }
            }
            if (a->TransmitLinkSpeed > 0 && a->TransmitLinkSpeed < 1000000000000ULL) {
                double mbps = a->TransmitLinkSpeed / 1e6;
                wchar_t sb[48];
                if (mbps >= 1000.0) swprintf_s(sb, L"%.1f Gbps", mbps / 1000.0);
                else swprintf_s(sb, L"%.0f Mbps", mbps);
                n.linkSpeed = sb;
            }
            if (!n.ipv4.empty()) r.networks.push_back(n);
        }
    }

    static void ReadPower(PcHardwareReport& r) {
        SYSTEM_POWER_STATUS sps{};
        if (GetSystemPowerStatus(&sps)) {
            if (sps.BatteryFlag != 128 && sps.BatteryLifePercent <= 100) {
                r.batteryPct = (int)sps.BatteryLifePercent;
                r.batteryCharging = (sps.ACLineStatus == 1);
                wchar_t b[96];
                swprintf_s(b, L"电池 %d%% (%s)", r.batteryPct, r.batteryCharging ? L"充电 / 外接电源" : L"电池供电");
                r.powerSummary = b;
            } else {
                r.powerSummary = L"台式机 / 外接交流供电 (AC)";
            }
        }
    }
};
