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
#include <iphlpapi.h>
#include <icmpapi.h>
#include <netioapi.h>
#include <pdh.h>
#include <pdhmsg.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <string>
#include <vector>
#include <cmath>
#include <cstdio>
#include "config.h"

struct WinMutex {
    CRITICAL_SECTION cs;
    WinMutex() { InitializeCriticalSection(&cs); }
    ~WinMutex() { DeleteCriticalSection(&cs); }
    void lock() { EnterCriticalSection(&cs); }
    void unlock() { LeaveCriticalSection(&cs); }
};

struct WinLockGuard {
    WinMutex& m;
    explicit WinLockGuard(WinMutex& mtx) : m(mtx) { m.lock(); }
    ~WinLockGuard() { m.unlock(); }
};

struct MetricsSnapshot {
    float cpuPercent = 0.0f;
    float gpuPercent = 0.0f;
    bool gpuAvailable = false;
    float ramPercent = 0.0f;
    float ramUsedGB = 0.0f;
    float ramTotalGB = 0.0f;
    float diskPercent = 0.0f;
    double netDownBps = 0.0;
    double netUpBps = 0.0;
    int batteryPercent = -1; // -1 = desktop / no battery
    bool batteryCharging = false;
    int pingMs = -1;
    std::wstring clockStr = L"00:00:00";

    std::vector<float> cpuHistory;
    std::vector<float> gpuHistory;
    std::vector<float> netHistory; // normalized 0..1

    struct CustomValue {
        std::wstring name;
        std::wstring value;
        std::wstring unit;
    };
    std::vector<CustomValue> customValues;
};

class SystemMetrics {
public:
    static constexpr size_t HISTORY_LEN = 32;

    SystemMetrics() = default;
    ~SystemMetrics() { Stop(); }

    void Start(const AppConfig& cfg) {
        UpdateConfig(cfg);
        running_ = true;
        workerThread_ = CreateThread(nullptr, 0, WorkerEntry, this, 0, nullptr);
    }

    void Stop() {
        running_ = false;
        if (workerThread_) {
            WaitForSingleObject(workerThread_, 3000);
            CloseHandle(workerThread_);
            workerThread_ = nullptr;
        }
    }

    void UpdateConfig(const AppConfig& cfg) {
        WinLockGuard lk(cfgMtx_);
        showPing_ = cfg.showPing;
        pingHost_ = cfg.pingHost;
        customModules_ = cfg.customModules;
        customLastRun_.assign(customModules_.size(), 0);
        customCachedVals_.assign(customModules_.size(), L"...");
        sampleIntervalMs_.store(std::clamp(cfg.sampleIntervalMs, 200, 3000), std::memory_order_relaxed);
    }

    MetricsSnapshot GetSnapshot() const {
        WinLockGuard lk(snapMtx_);
        return snap_;
    }

    static std::wstring FormatSpeed(double bps) {
        wchar_t buf[64];
        if (bps < 1024.0) {
            swprintf_s(buf, L"%.0f B/s", bps);
        } else if (bps < 1024.0 * 1024.0) {
            swprintf_s(buf, L"%.1f KB/s", bps / 1024.0);
        } else if (bps < 1024.0 * 1024.0 * 1024.0) {
            swprintf_s(buf, L"%.2f MB/s", bps / (1024.0 * 1024.0));
        } else {
            swprintf_s(buf, L"%.2f GB/s", bps / (1024.0 * 1024.0 * 1024.0));
        }
        return buf;
    }

private:
    std::atomic<bool> running_{false};
    std::atomic<int> sampleIntervalMs_{900};
    HANDLE workerThread_ = nullptr;
    mutable WinMutex snapMtx_;
    MetricsSnapshot snap_;

    WinMutex cfgMtx_;
    bool showPing_ = false;
    std::wstring pingHost_ = L"223.5.5.5";
    std::vector<CustomModule> customModules_;
    std::vector<ULONGLONG> customLastRun_;
    std::vector<std::wstring> customCachedVals_;

    static DWORD WINAPI WorkerEntry(LPVOID param) {
        ((SystemMetrics*)param)->WorkerLoop();
        return 0;
    }

    static uint64_t FileTimeToU64(const FILETIME& ft) {
        return ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    }

    static std::wstring RunCommandCapture(const std::wstring& cmd) {
        SECURITY_ATTRIBUTES sa = { sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
        HANDLE hRead = nullptr, hWrite = nullptr;
        if (!CreatePipe(&hRead, &hWrite, &sa, 0)) return L"--";
        SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si{};
        si.cb = sizeof(STARTUPINFOW);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdOutput = hWrite;
        si.hStdError = hWrite;

        PROCESS_INFORMATION pi{};
        std::wstring fullCmd = L"cmd.exe /c " + cmd;
        std::vector<wchar_t> cmdBuf(fullCmd.begin(), fullCmd.end());
        cmdBuf.push_back(L'\0');

        BOOL ok = CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        CloseHandle(hWrite);

        std::string output;
        if (ok) {
            DWORD waitRes = WaitForSingleObject(pi.hProcess, 2500);
            if (waitRes == WAIT_TIMEOUT) {
                TerminateProcess(pi.hProcess, 1);
            }
            char buf[256];
            DWORD bytesRead = 0;
            DWORD avail = 0;
            while (PeekNamedPipe(hRead, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                if (!ReadFile(hRead, buf, sizeof(buf) - 1, &bytesRead, nullptr) || bytesRead == 0) break;
                buf[bytesRead] = '\0';
                output += buf;
                if (output.size() > 512) break;
            }
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
        }
        CloseHandle(hRead);

        size_t start = output.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) return L"--";
        size_t end = output.find_first_of("\r\n", start);
        std::string line = (end == std::string::npos) ? output.substr(start) : output.substr(start, end - start);
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (line.size() > 32) line.resize(32);

        int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, line.c_str(), -1, nullptr, 0);
        UINT cp = CP_UTF8;
        if (wlen <= 0) {
            cp = CP_ACP;
            wlen = MultiByteToWideChar(CP_ACP, 0, line.c_str(), -1, nullptr, 0);
        }
        if (wlen <= 1) return L"--";
        std::wstring ws(wlen - 1, L'\0');
        MultiByteToWideChar(cp, 0, line.c_str(), -1, &ws[0], wlen);
        return ws;
    }

    static int MeasurePing(const std::wstring& host) {
        char hostA[128] = {0};
        WideCharToMultiByte(CP_ACP, 0, host.c_str(), -1, hostA, sizeof(hostA), nullptr, nullptr);
        unsigned long ipaddr = inet_addr(hostA);
        if (ipaddr == INADDR_NONE) {
            addrinfo hints{};
            hints.ai_family = AF_INET;
            addrinfo* res = nullptr;
            if (getaddrinfo(hostA, nullptr, &hints, &res) == 0 && res) {
                ipaddr = ((sockaddr_in*)res->ai_addr)->sin_addr.S_un.S_addr;
                freeaddrinfo(res);
            } else {
                return -1;
            }
        }
        HANDLE hIcmp = IcmpCreateFile();
        if (hIcmp == INVALID_HANDLE_VALUE) return -1;
        char sendData[16] = "LiquidGlassPing";
        BYTE replyBuf[sizeof(ICMP_ECHO_REPLY) + 32] = {0};
        DWORD ret = IcmpSendEcho(hIcmp, ipaddr, sendData, sizeof(sendData), nullptr,
            replyBuf, sizeof(replyBuf), 1000);
        int ms = -1;
        if (ret > 0) {
            auto* reply = (PICMP_ECHO_REPLY)replyBuf;
            if (reply->Status == IP_SUCCESS) {
                ms = (int)reply->RoundTripTime;
            }
        }
        IcmpCloseHandle(hIcmp);
        return ms;
    }

    void WorkerLoop() {
        WSADATA wsa{};
        WSAStartup(MAKEWORD(2, 2), &wsa);

        PDH_HQUERY pdhQuery = nullptr;
        PDH_HCOUNTER gpuCounter = nullptr;
        PDH_HCOUNTER diskCounter = nullptr;
        bool pdhOk = (PdhOpenQueryW(nullptr, 0, &pdhQuery) == ERROR_SUCCESS);
        bool hasGpuCounter = false;
        bool hasDiskCounter = false;
        if (pdhOk) {
            if (PdhAddEnglishCounterW(pdhQuery, L"\\GPU Engine(*)\\Utilization Percentage", 0, &gpuCounter) == ERROR_SUCCESS) {
                hasGpuCounter = true;
            }
            if (PdhAddEnglishCounterW(pdhQuery, L"\\PhysicalDisk(_Total)\\% Disk Time", 0, &diskCounter) == ERROR_SUCCESS) {
                hasDiskCounter = true;
            }
            PdhCollectQueryData(pdhQuery);
        }

        FILETIME prevIdle{}, prevKernel{}, prevUser{};
        GetSystemTimes(&prevIdle, &prevKernel, &prevUser);

        uint64_t prevInBytes = 0, prevOutBytes = 0;
        auto sampleNet = [&](uint64_t& inB, uint64_t& outB) {
            inB = 0; outB = 0;
            PMIB_IF_TABLE2 table = nullptr;
            if (GetIfTable2(&table) == NO_ERROR && table) {
                for (ULONG i = 0; i < table->NumEntries; ++i) {
                    const MIB_IF_ROW2& row = table->Table[i];
                    if (row.OperStatus != IfOperStatusUp) continue;
                    if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK || row.Type == IF_TYPE_TUNNEL) continue;
                    if (row.InterfaceAndOperStatusFlags.FilterInterface) continue;
                    if (!row.InterfaceAndOperStatusFlags.HardwareInterface) continue;
                    inB += row.InOctets;
                    outB += row.OutOctets;
                }
                FreeMibTable(table);
            }
        };
        sampleNet(prevInBytes, prevOutBytes);
        auto prevTime = std::chrono::steady_clock::now();

        std::deque<float> cpuHist(HISTORY_LEN, 0.0f);
        std::deque<float> gpuHist(HISTORY_LEN, 0.0f);
        std::deque<float> netHist(HISTORY_LEN, 0.0f);

        ULONGLONG lastPingTick = 0;
        int cachedPing = -1;
        double peakNetBps = 512.0 * 1024.0;

        while (running_) {
            int targetMs = std::clamp(sampleIntervalMs_.load(std::memory_order_relaxed), 200, 3000);
            int slept = 0;
            while (running_ && slept < targetMs) {
                int step = std::min(100, targetMs - slept);
                Sleep((DWORD)step);
                slept += step;
                int latest = std::clamp(sampleIntervalMs_.load(std::memory_order_relaxed), 200, 3000);
                if (latest < targetMs) targetMs = latest;
            }
            if (!running_) break;

            auto now = std::chrono::steady_clock::now();
            double dtSec = std::chrono::duration<double>(now - prevTime).count();
            if (dtSec < 0.1) dtSec = 0.1;
            prevTime = now;

            // 1. CPU
            FILETIME curIdle{}, curKernel{}, curUser{};
            float cpuPct = 0.0f;
            if (GetSystemTimes(&curIdle, &curKernel, &curUser)) {
                uint64_t dIdle = FileTimeToU64(curIdle) - FileTimeToU64(prevIdle);
                uint64_t dKernel = FileTimeToU64(curKernel) - FileTimeToU64(prevKernel);
                uint64_t dUser = FileTimeToU64(curUser) - FileTimeToU64(prevUser);
                uint64_t total = dKernel + dUser;
                if (total > 0) {
                    cpuPct = (float)(100.0 * (double)(total - dIdle) / (double)total);
                    cpuPct = std::clamp(cpuPct, 0.0f, 100.0f);
                }
                prevIdle = curIdle;
                prevKernel = curKernel;
                prevUser = curUser;
            }

            // 2. GPU & Disk via PDH
            float gpuPct = 0.0f;
            float diskPct = 0.0f;
            if (pdhOk && PdhCollectQueryData(pdhQuery) == ERROR_SUCCESS) {
                if (hasGpuCounter) {
                    DWORD bufSize = 0, itemCount = 0;
                    PDH_STATUS st = PdhGetFormattedCounterArrayW(gpuCounter, PDH_FMT_DOUBLE, &bufSize, &itemCount, nullptr);
                    if (st == (PDH_STATUS)PDH_MORE_DATA && bufSize > 0) {
                        std::vector<BYTE> buf(bufSize);
                        auto* items = (PDH_FMT_COUNTERVALUE_ITEM_W*)buf.data();
                        if (PdhGetFormattedCounterArrayW(gpuCounter, PDH_FMT_DOUBLE, &bufSize, &itemCount, items) == ERROR_SUCCESS) {
                            double sum3d = 0.0;
                            double maxEng = 0.0;
                            for (DWORD i = 0; i < itemCount; ++i) {
                                if (items[i].FmtValue.CStatus == ERROR_SUCCESS) {
                                    double v = items[i].FmtValue.doubleValue;
                                    if (items[i].szName && wcsstr(items[i].szName, L"engtype_3D")) {
                                        sum3d += v;
                                    }
                                    if (v > maxEng) maxEng = v;
                                }
                            }
                            gpuPct = (float)std::clamp(std::max(sum3d, maxEng), 0.0, 100.0);
                        }
                    }
                }
                if (hasDiskCounter) {
                    PDH_FMT_COUNTERVALUE val{};
                    if (PdhGetFormattedCounterValue(diskCounter, PDH_FMT_DOUBLE, nullptr, &val) == ERROR_SUCCESS) {
                        diskPct = (float)std::clamp(val.doubleValue, 0.0, 100.0);
                    }
                }
            }

            // 3. RAM
            MEMORYSTATUSEX mem{};
            mem.dwLength = sizeof(MEMORYSTATUSEX);
            float ramPct = 0.0f, ramUsedGB = 0.0f, ramTotalGB = 0.0f;
            if (GlobalMemoryStatusEx(&mem)) {
                ramPct = (float)mem.dwMemoryLoad;
                ramTotalGB = (float)((double)mem.ullTotalPhys / (1024.0 * 1024.0 * 1024.0));
                ramUsedGB = (float)((double)(mem.ullTotalPhys - mem.ullAvailPhys) / (1024.0 * 1024.0 * 1024.0));
            }

            // 4. Network
            uint64_t curIn = 0, curOut = 0;
            sampleNet(curIn, curOut);
            double downBps = (curIn >= prevInBytes) ? (double)(curIn - prevInBytes) / dtSec : 0.0;
            double upBps = (curOut >= prevOutBytes) ? (double)(curOut - prevOutBytes) / dtSec : 0.0;
            prevInBytes = curIn;
            prevOutBytes = curOut;

            // 5. Battery
            SYSTEM_POWER_STATUS sps{};
            int batPct = -1;
            bool batChg = false;
            if (GetSystemPowerStatus(&sps)) {
                if (sps.BatteryFlag != 128 && sps.BatteryLifePercent <= 100) {
                    batPct = (int)sps.BatteryLifePercent;
                    batChg = (sps.ACLineStatus == 1);
                }
            }

            // 6. Clock
            SYSTEMTIME lt{};
            GetLocalTime(&lt);
            wchar_t timeBuf[32];
            swprintf_s(timeBuf, L"%02d:%02d:%02d", lt.wHour, lt.wMinute, lt.wSecond);

            // 7. Ping & Custom modules
            ULONGLONG tick = GetTickCount64();
            bool doPing = false;
            std::wstring pHost;
            std::vector<CustomModule> mods;
            {
                WinLockGuard lk(cfgMtx_);
                doPing = showPing_;
                pHost = pingHost_;
                mods = customModules_;
            }

            if (doPing && (tick - lastPingTick >= 3000 || lastPingTick == 0)) {
                cachedPing = MeasurePing(pHost);
                lastPingTick = tick;
            }

            std::vector<MetricsSnapshot::CustomValue> cVals;
            for (size_t i = 0; i < mods.size(); ++i) {
                if (!mods[i].enabled) continue;
                ULONGLONG lastR = 0;
                std::wstring cached = L"...";
                {
                    WinLockGuard lk(cfgMtx_);
                    if (i < customLastRun_.size()) {
                        lastR = customLastRun_[i];
                        cached = customCachedVals_[i];
                    }
                }
                if (lastR == 0 || tick - lastR >= (ULONGLONG)mods[i].intervalSec * 1000ULL) {
                    cached = RunCommandCapture(mods[i].command);
                    WinLockGuard lk(cfgMtx_);
                    if (i < customLastRun_.size()) {
                        customLastRun_[i] = tick;
                        customCachedVals_[i] = cached;
                    }
                }
                cVals.push_back({ mods[i].name, cached, mods[i].unit });
            }

            cpuHist.pop_front(); cpuHist.push_back(cpuPct / 100.0f);
            gpuHist.pop_front(); gpuHist.push_back(gpuPct / 100.0f);
            double totalNet = downBps + upBps;
            peakNetBps = std::max(peakNetBps * 0.94, std::max(totalNet, 128.0 * 1024.0));
            netHist.pop_front(); netHist.push_back((float)std::clamp(totalNet / peakNetBps, 0.0, 1.0));

            {
                WinLockGuard lk(snapMtx_);
                snap_.cpuPercent = cpuPct;
                snap_.gpuPercent = gpuPct;
                snap_.gpuAvailable = hasGpuCounter;
                snap_.ramPercent = ramPct;
                snap_.ramUsedGB = ramUsedGB;
                snap_.ramTotalGB = ramTotalGB;
                snap_.diskPercent = diskPct;
                snap_.netDownBps = downBps;
                snap_.netUpBps = upBps;
                snap_.batteryPercent = batPct;
                snap_.batteryCharging = batChg;
                snap_.pingMs = cachedPing;
                snap_.clockStr = timeBuf;
                snap_.cpuHistory.assign(cpuHist.begin(), cpuHist.end());
                snap_.gpuHistory.assign(gpuHist.begin(), gpuHist.end());
                snap_.netHistory.assign(netHist.begin(), netHist.end());
                snap_.customValues = std::move(cVals);
            }
        }

        if (pdhOk && pdhQuery) PdhCloseQuery(pdhQuery);
        WSACleanup();
    }
};
