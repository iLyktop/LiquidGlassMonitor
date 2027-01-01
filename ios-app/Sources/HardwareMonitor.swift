import Foundation
import UIKit
import Metal
import CoreMotion
import Darwin
import Combine

@MainActor
final class HardwareMonitor: ObservableObject {
    // User configurable sampling rate (seconds)
    @Published var refreshInterval: Double = UserDefaults.standard.object(forKey: "refreshInterval") as? Double ?? 1.0 {
        didSet {
            let clamped = min(max(refreshInterval, 0.5), 5.0)
            if clamped != refreshInterval { refreshInterval = clamped; return }
            UserDefaults.standard.set(clamped, forKey: "refreshInterval")
            restartTimer()
        }
    }

    // Static hardware info
    @Published private(set) var modelIdentifier: String = ""
    @Published private(set) var marketingName: String = ""
    @Published private(set) var chipName: String = ""
    @Published private(set) var osVersion: String = ""
    @Published private(set) var osBuild: String = ""
    @Published private(set) var kernelVersion: String = ""
    @Published private(set) var cpuArch: String = "arm64e"
    @Published private(set) var cpuCores: Int = 0
    @Published private(set) var activeCores: Int = 0
    @Published private(set) var deviceName: String = ""

    // Display
    @Published private(set) var screenLogical: String = ""
    @Published private(set) var screenPhysical: String = ""
    @Published private(set) var screenScale: String = ""
    @Published private(set) var screenMaxHz: Int = 60
    @Published private(set) var colorGamut: String = "sRGB"
    @Published private(set) var brightnessPct: Int = 0

    // GPU / Metal
    @Published private(set) var gpuName: String = "Apple GPU"
    @Published private(set) var gpuFamily: String = ""
    @Published private(set) var gpuUnifiedMemory: String = "是"
    @Published private(set) var gpuRecommendedMemGB: Double = 0
    @Published private(set) var gpuSupportsRayTracing: Bool = false

    // Live telemetry
    @Published private(set) var cpuUsagePct: Double = 0
    @Published private(set) var memTotalGB: Double = 0
    @Published private(set) var memUsedGB: Double = 0
    @Published private(set) var memActiveGB: Double = 0
    @Published private(set) var memWiredGB: Double = 0
    @Published private(set) var memCompressedGB: Double = 0
    @Published private(set) var memFreeGB: Double = 0
    @Published private(set) var memUsedPct: Double = 0

    @Published private(set) var storageTotalGB: Double = 0
    @Published private(set) var storageFreeGB: Double = 0
    @Published private(set) var storageUsedPct: Double = 0

    @Published private(set) var batteryPct: Int = -1
    @Published private(set) var batteryStateText: String = "未知"
    @Published private(set) var lowPowerMode: Bool = false
    @Published private(set) var thermalStateText: String = "正常"
    @Published private(set) var thermalLevel: Int = 0
    @Published private(set) var uptimeText: String = "--"

    @Published private(set) var netDownKBps: Double = 0
    @Published private(set) var netUpKBps: Double = 0
    @Published private(set) var netInterface: String = "离线"
    @Published private(set) var ipv4Address: String = "--"
    @Published private(set) var vpnActive: Bool = false
    @Published private(set) var downHistory: [Double] = Array(repeating: 0, count: 28)
    @Published private(set) var cpuHistory: [Double] = Array(repeating: 0, count: 28)

    // Sensors (CoreMotion)
    @Published private(set) var accel: (x: Double, y: Double, z: Double) = (0, 0, 0)
    @Published private(set) var gyro: (x: Double, y: Double, z: Double) = (0, 0, 0)
    @Published private(set) var mag: (x: Double, y: Double, z: Double) = (0, 0, 0)
    @Published private(set) var attitude: (pitch: Double, roll: Double, yaw: Double) = (0, 0, 0)
    @Published private(set) var pressureHPa: Double? = nil
    @Published private(set) var relativeAltM: Double? = nil
    @Published private(set) var hasGyro: Bool = false
    @Published private(set) var hasBarometer: Bool = false

    private var timer: Timer?
    private let motionManager = CMMotionManager()
    private let altimeter = CMAltimeter()
    private var prevCpuInfo: [Int32]?
    private var prevNetBytes: (rx: UInt64, tx: UInt64, ts: TimeInterval)?
    private var sensorsRunning = false

    init() {
        UIDevice.current.isBatteryMonitoringEnabled = true
        readStaticHardware()
        sampleLive()
        restartTimer()
    }

    func restartTimer() {
        timer?.invalidate()
        timer = Timer.scheduledTimer(withTimeInterval: refreshInterval, repeats: true) { [weak self] _ in
            Task { @MainActor in
                self?.sampleLive()
            }
        }
    }

    func startSensors() {
        guard !sensorsRunning else { return }
        sensorsRunning = true
        hasGyro = motionManager.isGyroAvailable
        hasBarometer = CMAltimeter.isRelativeAltitudeAvailable()

        let interval = 0.15
        if motionManager.isAccelerometerAvailable {
            motionManager.accelerometerUpdateInterval = interval
            motionManager.startAccelerometerUpdates(to: .main) { [weak self] data, _ in
                guard let a = data?.acceleration else { return }
                self?.accel = (a.x, a.y, a.z)
            }
        }
        if motionManager.isGyroAvailable {
            motionManager.gyroUpdateInterval = interval
            motionManager.startGyroUpdates(to: .main) { [weak self] data, _ in
                guard let g = data?.rotationRate else { return }
                self?.gyro = (g.x, g.y, g.z)
            }
        }
        if motionManager.isMagnetometerAvailable {
            motionManager.magnetometerUpdateInterval = interval
            motionManager.startMagnetometerUpdates(to: .main) { [weak self] data, _ in
                guard let m = data?.magneticField else { return }
                self?.mag = (m.x, m.y, m.z)
            }
        }
        if motionManager.isDeviceMotionAvailable {
            motionManager.deviceMotionUpdateInterval = interval
            motionManager.startDeviceMotionUpdates(to: .main) { [weak self] motion, _ in
                guard let att = motion?.attitude else { return }
                self?.attitude = (att.pitch * 180 / .pi, att.roll * 180 / .pi, att.yaw * 180 / .pi)
            }
        }
        if hasBarometer {
            altimeter.startRelativeAltitudeUpdates(to: .main) { [weak self] data, _ in
                guard let d = data else { return }
                self?.pressureHPa = d.pressure.doubleValue * 10.0
                self?.relativeAltM = d.relativeAltitude.doubleValue
            }
        }
    }

    func stopSensors() {
        guard sensorsRunning else { return }
        sensorsRunning = false
        motionManager.stopAccelerometerUpdates()
        motionManager.stopGyroUpdates()
        motionManager.stopMagnetometerUpdates()
        motionManager.stopDeviceMotionUpdates()
        altimeter.stopRelativeAltitudeUpdates()
    }

    func readStaticHardware() {
        var uts = utsname()
        uname(&uts)
        let machine = withUnsafePointer(to: &uts.machine) {
            $0.withMemoryRebound(to: CChar.self, capacity: 1) { String(cString: $0) }
        }
        modelIdentifier = machine
        marketingName = Self.mapModelName(machine)
        chipName = Self.mapChipName(machine)

        let dev = UIDevice.current
        deviceName = dev.name
        osVersion = "\(dev.systemName) \(dev.systemVersion)"
        osBuild = Self.sysctlString("kern.osversion") ?? "--"
        kernelVersion = Self.sysctlString("kern.osrelease") ?? "--"
        cpuCores = ProcessInfo.processInfo.processorCount
        activeCores = ProcessInfo.processInfo.activeProcessorCount

        let arch = Self.sysctlString("hw.machine") ?? ""
        cpuArch = arch.contains("x86") ? "x86_64" : "arm64e"

        memTotalGB = Double(ProcessInfo.processInfo.physicalMemory) / 1_073_741_824.0

        // Display
        let screen = UIScreen.main
        let bounds = screen.bounds
        let native = screen.nativeBounds
        screenLogical = "\(Int(bounds.width)) × \(Int(bounds.height)) pt"
        screenPhysical = "\(Int(native.width)) × \(Int(native.height)) px"
        screenScale = String(format: "@%.0fx", screen.scale)
        screenMaxHz = screen.maximumFramesPerSecond
        colorGamut = screen.traitCollection.displayGamut == .P3 ? "Display P3 广色域" : "sRGB"

        // GPU / Metal
        if let mtl = MTLCreateSystemDefaultDevice() {
            gpuName = mtl.name
            gpuUnifiedMemory = mtl.hasUnifiedMemory ? "是 (Unified)" : "否"
            gpuRecommendedMemGB = Double(mtl.recommendedMaxWorkingSetSize) / 1_073_741_824.0
            gpuSupportsRayTracing = mtl.supportsRaytracing
            if #available(iOS 17.0, *), mtl.supportsFamily(.apple9) {
                gpuFamily = "Apple GPU Family 9 (Metal 3)"
            } else if mtl.supportsFamily(.apple8) {
                gpuFamily = "Apple GPU Family 8 (Metal 3)"
            } else if mtl.supportsFamily(.apple7) {
                gpuFamily = "Apple GPU Family 7"
            } else if mtl.supportsFamily(.apple6) {
                gpuFamily = "Apple GPU Family 6"
            } else {
                gpuFamily = "Apple Metal GPU"
            }
        }
    }

    func sampleLive() {
        updateCpuUsage()
        updateMemory()
        updateStorage()
        updateBatteryAndThermal()
        updateUptime()
        updateNetwork()
        brightnessPct = Int((UIScreen.main.brightness * 100).rounded())
    }

    private func updateCpuUsage() {
        var numCPUs: natural_t = 0
        var cpuInfo: processor_info_array_t?
        var numCPUInfo: mach_msg_type_number_t = 0

        let kr = host_processor_info(mach_host_self(), PROCESSOR_CPU_LOAD_INFO, &numCPUs, &cpuInfo, &numCPUInfo)
        guard kr == KERN_SUCCESS, let info = cpuInfo else { return }
        defer {
            let size = vm_size_t(numCPUInfo) * vm_size_t(MemoryLayout<integer_t>.stride)
            vm_deallocate(mach_task_self_, vm_address_t(bitPattern: info), size)
        }

        let current = Array(UnsafeBufferPointer(start: info, count: Int(numCPUInfo)))
        if let prev = prevCpuInfo, prev.count == current.count {
            var usedDiff: Double = 0
            var totalDiff: Double = 0
            for i in 0..<Int(numCPUs) {
                let base = Int(CPU_STATE_MAX) * i
                let user = Double(current[base + Int(CPU_STATE_USER)] &- prev[base + Int(CPU_STATE_USER)])
                let sys = Double(current[base + Int(CPU_STATE_SYSTEM)] &- prev[base + Int(CPU_STATE_SYSTEM)])
                let nice = Double(current[base + Int(CPU_STATE_NICE)] &- prev[base + Int(CPU_STATE_NICE)])
                let idle = Double(current[base + Int(CPU_STATE_IDLE)] &- prev[base + Int(CPU_STATE_IDLE)])
                usedDiff += max(0, user + sys + nice)
                totalDiff += max(0, user + sys + nice + idle)
            }
            if totalDiff > 0 {
                let pct = (usedDiff / totalDiff) * 100.0
                cpuUsagePct = min(max(pct, 0), 100)
                cpuHistory.removeFirst()
                cpuHistory.append(cpuUsagePct)
            }
        }
        prevCpuInfo = current
    }

    private func updateMemory() {
        var stats = vm_statistics64()
        var count = mach_msg_type_number_t(MemoryLayout<vm_statistics64_data_t>.size / MemoryLayout<integer_t>.size)
        let kr = withUnsafeMutablePointer(to: &stats) {
            $0.withMemoryRebound(to: integer_t.self, capacity: Int(count)) {
                host_statistics64(mach_host_self(), HOST_VM_INFO64, $0, &count)
            }
        }
        guard kr == KERN_SUCCESS else { return }
        let page = Double(vm_kernel_page_size)
        let active = Double(stats.active_count) * page
        let wired = Double(stats.wire_count) * page
        let compressed = Double(stats.compressor_page_count) * page
        let free = Double(stats.free_count + stats.inactive_count) * page
        let used = active + wired + compressed
        let total = max(1, Double(ProcessInfo.processInfo.physicalMemory))

        memActiveGB = active / 1_073_741_824.0
        memWiredGB = wired / 1_073_741_824.0
        memCompressedGB = compressed / 1_073_741_824.0
        memFreeGB = max(0, total - used) / 1_073_741_824.0
        memUsedGB = min(used, total) / 1_073_741_824.0
        memUsedPct = min(max((used / total) * 100.0, 0), 100)
    }

    private func updateStorage() {
        let home = URL(fileURLWithPath: NSHomeDirectory())
        if let vals = try? home.resourceValues(forKeys: [.volumeTotalCapacityKey, .volumeAvailableCapacityForImportantUsageKey]) {
            let total = Double(vals.volumeTotalCapacity ?? 0)
            let avail = Double(vals.volumeAvailableCapacityForImportantUsage ?? 0)
            if total > 0 {
                storageTotalGB = total / 1_000_000_000.0
                storageFreeGB = max(0, avail) / 1_000_000_000.0
                storageUsedPct = min(max(((total - avail) / total) * 100.0, 0), 100)
            }
        }
    }

    private func updateBatteryAndThermal() {
        let dev = UIDevice.current
        let lvl = dev.batteryLevel
        batteryPct = lvl >= 0 ? Int((lvl * 100).rounded()) : -1
        switch dev.batteryState {
        case .charging: batteryStateText = "充电中"
        case .full: batteryStateText = "已充满"
        case .unplugged: batteryStateText = "未充电"
        default: batteryStateText = "未知"
        }
        let pi = ProcessInfo.processInfo
        lowPowerMode = pi.isLowPowerModeEnabled
        switch pi.thermalState {
        case .nominal: thermalStateText = "正常"; thermalLevel = 0
        case .fair: thermalStateText = "微温"; thermalLevel = 1
        case .serious: thermalStateText = "较热"; thermalLevel = 2
        case .critical: thermalStateText = "严重过热"; thermalLevel = 3
        @unknown default: thermalStateText = "未知"; thermalLevel = 0
        }
    }

    private func updateUptime() {
        let secs = Int(ProcessInfo.processInfo.systemUptime)
        let d = secs / 86400
        let h = (secs % 86400) / 3600
        let m = (secs % 3600) / 60
        uptimeText = d > 0 ? "\(d)天 \(h)小时 \(m)分" : "\(h)小时 \(m)分"
    }

    private func updateNetwork() {
        var ifaddr: UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&ifaddr) == 0, let first = ifaddr else { return }
        defer { freeifaddrs(ifaddr) }

        var rx: UInt64 = 0
        var tx: UInt64 = 0
        var ip: String?
        var iface = "离线"
        var vpn = false

        var ptr: UnsafeMutablePointer<ifaddrs>? = first
        while let cur = ptr {
            let name = String(cString: cur.pointee.ifa_name)
            let flags = Int32(cur.pointee.ifa_flags)
            let isUp = (flags & IFF_UP) != 0 && (flags & IFF_RUNNING) != 0 && (flags & IFF_LOOPBACK) == 0

            if isUp {
                if name.hasPrefix("utun") || name.hasPrefix("ipsec") || name.hasPrefix("ppp") {
                    vpn = true
                }
                if let addr = cur.pointee.ifa_addr {
                    if addr.pointee.sa_family == UInt8(AF_LINK),
                       (name.hasPrefix("en") || name.hasPrefix("pdp_ip")) {
                        if let data = cur.pointee.ifa_data?.assumingMemoryBound(to: if_data.self) {
                            rx &+= UInt64(data.pointee.ifi_ibytes)
                            tx &+= UInt64(data.pointee.ifi_obytes)
                        }
                    } else if addr.pointee.sa_family == UInt8(AF_INET) {
                        var hostname = [CChar](repeating: 0, count: Int(NI_MAXHOST))
                        if getnameinfo(addr, socklen_t(addr.pointee.sa_len), &hostname, socklen_t(hostname.count), nil, 0, NI_NUMERICHOST) == 0 {
                            let host = String(cString: hostname)
                            if name == "en0" {
                                ip = host
                                iface = "Wi-Fi"
                            } else if name.hasPrefix("pdp_ip") && iface == "离线" {
                                ip = host
                                iface = "蜂窝网络"
                            }
                        }
                    }
                }
            }
            ptr = cur.pointee.ifa_next
        }

        let now = Date().timeIntervalSince1970
        if let prev = prevNetBytes {
            let dt = max(0.1, now - prev.ts)
            let dRx = rx >= prev.rx ? Double(rx - prev.rx) : 0
            let dTx = tx >= prev.tx ? Double(tx - prev.tx) : 0
            netDownKBps = (dRx / 1024.0) / dt
            netUpKBps = (dTx / 1024.0) / dt
            downHistory.removeFirst()
            downHistory.append(netDownKBps)
        }
        prevNetBytes = (rx, tx, now)
        netInterface = iface
        ipv4Address = ip ?? "--"
        vpnActive = vpn
    }

    func formattedReport() -> String {
        """
        === iLyk iOS 硬件配置报告 ===
        机型: \(marketingName) (\(modelIdentifier))
        芯片: \(chipName) · \(cpuCores) 核 (\(cpuArch))
        系统: \(osVersion) (Build \(osBuild) / Kernel \(kernelVersion))
        GPU: \(gpuName) · \(gpuFamily)
        屏幕: \(screenPhysical) (\(screenLogical) \(screenScale)) @\(screenMaxHz)Hz · \(colorGamut)
        内存: \(String(format: "%.2f / %.2f GB (%.0f%%)", memUsedGB, memTotalGB, memUsedPct))
        存储: 可用 \(String(format: "%.1f GB / 总计 %.1f GB", storageFreeGB, storageTotalGB))
        电池: \(batteryPct >= 0 ? "\(batteryPct)%" : "--") (\(batteryStateText)) · 热状态: \(thermalStateText)
        网络: \(netInterface) · IP \(ipv4Address)\(vpnActive ? " · VPN 已连接" : "")
        """
    }

    static func formatSpeed(_ kbps: Double) -> String {
        if kbps >= 1024.0 {
            return String(format: "%.2f MB/s", kbps / 1024.0)
        }
        return String(format: "%.1f KB/s", kbps)
    }

    private static func sysctlString(_ name: String) -> String? {
        var size = 0
        sysctlbyname(name, nil, &size, nil, 0)
        guard size > 0 else { return nil }
        var buf = [CChar](repeating: 0, count: size)
        sysctlbyname(name, &buf, &size, nil, 0)
        return String(cString: buf)
    }

    private static func mapModelName(_ id: String) -> String {
        let map: [String: String] = [
            "iPhone12,1": "iPhone 11", "iPhone12,3": "iPhone 11 Pro", "iPhone12,5": "iPhone 11 Pro Max",
            "iPhone12,8": "iPhone SE (2nd)",
            "iPhone13,1": "iPhone 12 mini", "iPhone13,2": "iPhone 12", "iPhone13,3": "iPhone 12 Pro", "iPhone13,4": "iPhone 12 Pro Max",
            "iPhone14,2": "iPhone 13 Pro", "iPhone14,3": "iPhone 13 Pro Max", "iPhone14,4": "iPhone 13 mini", "iPhone14,5": "iPhone 13",
            "iPhone14,6": "iPhone SE (3rd)", "iPhone14,7": "iPhone 14", "iPhone14,8": "iPhone 14 Plus",
            "iPhone15,2": "iPhone 14 Pro", "iPhone15,3": "iPhone 14 Pro Max",
            "iPhone15,4": "iPhone 15", "iPhone15,5": "iPhone 15 Plus",
            "iPhone16,1": "iPhone 15 Pro", "iPhone16,2": "iPhone 15 Pro Max",
            "iPhone17,1": "iPhone 16 Pro", "iPhone17,2": "iPhone 16 Pro Max", "iPhone17,3": "iPhone 16", "iPhone17,4": "iPhone 16 Plus", "iPhone17,5": "iPhone 16e",
            "iPhone18,1": "iPhone 17 Pro", "iPhone18,2": "iPhone 17 Pro Max", "iPhone18,3": "iPhone 17", "iPhone18,4": "iPhone 17 Air",
            "x86_64": "iOS 模拟器 (Intel)", "arm64": "iOS 模拟器 (Apple Silicon)"
        ]
        if let hit = map[id] { return hit }
        if id.hasPrefix("iPad") { return "iPad (\(id))" }
        return id
    }

    private static func mapChipName(_ id: String) -> String {
        if id.hasPrefix("iPhone18,1") || id.hasPrefix("iPhone18,2") { return "Apple A19 Pro" }
        if id.hasPrefix("iPhone18,") { return "Apple A19" }
        if id.hasPrefix("iPhone17,1") || id.hasPrefix("iPhone17,2") { return "Apple A18 Pro" }
        if id.hasPrefix("iPhone17,") { return "Apple A18" }
        if id.hasPrefix("iPhone16,") { return "Apple A17 Pro" }
        if id.hasPrefix("iPhone15,2") || id.hasPrefix("iPhone15,3") || id.hasPrefix("iPhone15,4") || id.hasPrefix("iPhone15,5") { return "Apple A16 Bionic" }
        if id.hasPrefix("iPhone14,") { return "Apple A15 Bionic" }
        if id.hasPrefix("iPhone13,") { return "Apple A14 Bionic" }
        if id.hasPrefix("iPhone12,") { return "Apple A13 Bionic" }
        if id.hasPrefix("iPad16,") { return "Apple M4 / A17 Pro" }
        if id.hasPrefix("iPad14,") { return "Apple M2 / A15" }
        return "Apple Silicon"
    }
}
