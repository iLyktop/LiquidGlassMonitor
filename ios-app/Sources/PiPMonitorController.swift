import Foundation
import UIKit
import SwiftUI
import AVFoundation
import AVKit
import CoreMedia
import CoreVideo
import CoreGraphics
import Combine

enum PiPStyle: String, CaseIterable, Identifiable {
    case card = "数据卡片"
    case pill = "横条胶囊"
    var id: String { rawValue }
}

/// Hidden host view that owns the AVSampleBufferDisplayLayer required by iOS PiP.
final class PiPDisplayHostView: UIView {
    override class var layerClass: AnyClass {
        AVSampleBufferDisplayLayer.self
    }

    var sampleBufferLayer: AVSampleBufferDisplayLayer {
        layer as! AVSampleBufferDisplayLayer
    }

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = .clear
        isUserInteractionEnabled = false
        sampleBufferLayer.videoGravity = .resizeAspect
        configureRunningTimebase()
    }

    func configureRunningTimebase() {
        var tb: CMTimebase?
        let status = CMTimebaseCreateWithSourceClock(
            allocator: kCFAllocatorDefault,
            sourceClock: CMClockGetHostTimeClock(),
            timebaseOut: &tb
        )
        if status == noErr, let timebase = tb {
            CMTimebaseSetTime(timebase, time: CMClockGetTime(CMClockGetHostTimeClock()))
            CMTimebaseSetRate(timebase, rate: 1.0)
            sampleBufferLayer.controlTimebase = timebase
        }
    }

    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }
}

@MainActor
final class PiPMonitorController: NSObject, ObservableObject {
    @Published private(set) var isSupported: Bool = AVPictureInPictureController.isPictureInPictureSupported()
    @Published private(set) var isActive: Bool = false
    @Published var style: PiPStyle = PiPStyle(rawValue: UserDefaults.standard.string(forKey: "pipStyle") ?? "") ?? .pill {
        didSet {
            UserDefaults.standard.set(style.rawValue, forKey: "pipStyle")
            if isActive { pushCurrentFrame() }
        }
    }
    @Published var showCpu: Bool = UserDefaults.standard.object(forKey: "pipShowCpu") as? Bool ?? true {
        didSet { UserDefaults.standard.set(showCpu, forKey: "pipShowCpu"); if isActive { pushCurrentFrame() } }
    }
    @Published var showRam: Bool = UserDefaults.standard.object(forKey: "pipShowRam") as? Bool ?? true {
        didSet { UserDefaults.standard.set(showRam, forKey: "pipShowRam"); if isActive { pushCurrentFrame() } }
    }
    @Published var showNet: Bool = UserDefaults.standard.object(forKey: "pipShowNet") as? Bool ?? true {
        didSet { UserDefaults.standard.set(showNet, forKey: "pipShowNet"); if isActive { pushCurrentFrame() } }
    }
    @Published var showBattery: Bool = UserDefaults.standard.object(forKey: "pipShowBattery") as? Bool ?? true {
        didSet { UserDefaults.standard.set(showBattery, forKey: "pipShowBattery"); if isActive { pushCurrentFrame() } }
    }
    @Published var showClock: Bool = UserDefaults.standard.object(forKey: "pipShowClock") as? Bool ?? false {
        didSet { UserDefaults.standard.set(showClock, forKey: "pipShowClock"); if isActive { pushCurrentFrame() } }
    }
    @Published var statusHint: String = "可将实时数据以画中画小窗悬浮在桌面与其他 App 上方"

    private weak var hostView: PiPDisplayHostView?
    private weak var monitor: HardwareMonitor?
    private var pipController: AVPictureInPictureController?
    private var frameTimer: DispatchSourceTimer?
    private var silentPlayer: AVAudioPlayer?
    private var interruptionObserver: NSObjectProtocol?
    private var backgroundObserver: NSObjectProtocol?
    private var clockFormatter: DateFormatter = {
        let df = DateFormatter()
        df.dateFormat = "HH:mm:ss"
        return df
    }()

    func attach(hostView: PiPDisplayHostView, monitor: HardwareMonitor) {
        self.monitor = monitor
        guard self.hostView !== hostView else { return }
        self.hostView = hostView

        configureAudioSession()
        installObservers()

        let source = AVPictureInPictureController.ContentSource(
            sampleBufferDisplayLayer: hostView.sampleBufferLayer,
            playbackDelegate: self
        )
        let pip = AVPictureInPictureController(contentSource: source)
        pip.delegate = self
        pip.canStartPictureInPictureAutomaticallyFromInline = true
        pip.requiresLinearPlayback = true
        // Hide ±10s skip, play/pause, and scrubber while keeping top-left close & top-right restore buttons
        if pip.responds(to: NSSelectorFromString("setControlsStyle:")) {
            pip.setValue(1, forKey: "controlsStyle")
        }
        self.pipController = pip

        // Seed an initial frame so AVSampleBufferDisplayLayer has valid dimensions before PiP starts.
        pushCurrentFrame()
    }

    func toggle() {
        if isActive {
            stop()
        } else {
            start()
        }
    }

    func start() {
        guard isSupported else {
            statusHint = "当前设备不支持画中画"
            return
        }
        guard let pip = pipController else {
            statusHint = "画中画层尚未就绪，请稍后再试"
            return
        }

        hostView?.configureRunningTimebase()
        configureAudioSession()
        startSilentKeepAlive()
        monitor?.sampleLive()
        pushCurrentFrame()
        startFrameTimer()

        if !pip.isPictureInPictureActive {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.08) { [weak self] in
                guard let self, let pip = self.pipController else { return }
                pip.requiresLinearPlayback = true
                if pip.responds(to: NSSelectorFromString("setControlsStyle:")) {
                    pip.setValue(1, forKey: "controlsStyle")
                }
                pip.startPictureInPicture()
                pip.invalidatePlaybackState()
                self.statusHint = "画中画已请求启动（可退回桌面自由拖动/缩放）"
            }
        }
    }

    func stop() {
        pipController?.stopPictureInPicture()
        stopFrameTimer()
        stopSilentKeepAlive()
        isActive = false
        statusHint = "画中画悬浮窗已关闭"
    }

    private func configureAudioSession() {
        let session = AVAudioSession.sharedInstance()
        try? session.setCategory(.playback, mode: .default, options: [.mixWithOthers])
        try? session.setActive(true)
    }

    private func installObservers() {
        if interruptionObserver == nil {
            interruptionObserver = NotificationCenter.default.addObserver(
                forName: AVAudioSession.interruptionNotification,
                object: nil,
                queue: .main
            ) { [weak self] note in
                guard let self,
                      let info = note.userInfo,
                      let rawType = info[AVAudioSessionInterruptionTypeKey] as? UInt,
                      let type = AVAudioSession.InterruptionType(rawValue: rawType) else { return }
                Task { @MainActor in
                    if type == .ended && self.isActive {
                        self.configureAudioSession()
                        self.startSilentKeepAlive()
                        self.monitor?.sampleLive()
                        self.pushCurrentFrame()
                    }
                }
            }
        }
        if backgroundObserver == nil {
            backgroundObserver = NotificationCenter.default.addObserver(
                forName: UIApplication.didEnterBackgroundNotification,
                object: nil,
                queue: .main
            ) { [weak self] _ in
                Task { @MainActor in
                    guard let self, self.isActive else { return }
                    self.configureAudioSession()
                    self.startSilentKeepAlive()
                    self.monitor?.sampleLive()
                    self.pushCurrentFrame()
                }
            }
        }
    }

    /// Plays an in-memory ultra-quiet (-90 dBFS, ±1 LSB, completely inaudible) PCM loop
    /// at non-zero volume (0.01) ONLY while PiP is active. Non-zero volume + non-zero LSB
    /// prevents iOS mediaserverd from treating the session as idle and suspending the app
    /// after ~30 seconds. Uses .mixWithOthers so music, videos, and games are unaffected.
    private func startSilentKeepAlive() {
        if let player = silentPlayer, player.isPlaying { return }
        if silentPlayer == nil {
            let wavData = Self.makeInaudibleWavData(sampleRate: 44100, durationSeconds: 1)
            if let player = try? AVAudioPlayer(data: wavData) {
                player.numberOfLoops = -1
                player.volume = 0.01
                player.prepareToPlay()
                silentPlayer = player
            }
        }
        silentPlayer?.play()
    }

    private func stopSilentKeepAlive() {
        silentPlayer?.stop()
        try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
    }

    private static func makeInaudibleWavData(sampleRate: UInt32, durationSeconds: UInt32) -> Data {
        let numChannels: UInt16 = 1
        let bitsPerSample: UInt16 = 16
        let byteRate = sampleRate * UInt32(numChannels) * UInt32(bitsPerSample / 8)
        let blockAlign = numChannels * (bitsPerSample / 8)
        let sampleCount = Int(sampleRate * durationSeconds)
        let dataSize = UInt32(sampleCount * 2)
        let chunkSize = 36 + dataSize

        var data = Data(capacity: Int(44 + dataSize))
        func appendLE<T: FixedWidthInteger>(_ value: T) {
            var v = value.littleEndian
            withUnsafeBytes(of: &v) { data.append(contentsOf: $0) }
        }
        data.append(contentsOf: [0x52, 0x49, 0x46, 0x46]) // "RIFF"
        appendLE(chunkSize)
        data.append(contentsOf: [0x57, 0x41, 0x56, 0x45]) // "WAVE"
        data.append(contentsOf: [0x66, 0x6D, 0x74, 0x20]) // "fmt "
        appendLE(UInt32(16))
        appendLE(UInt16(1)) // PCM
        appendLE(numChannels)
        appendLE(sampleRate)
        appendLE(byteRate)
        appendLE(blockAlign)
        appendLE(bitsPerSample)
        data.append(contentsOf: [0x64, 0x61, 0x74, 0x61]) // "data"
        appendLE(dataSize)

        // Fill with ±1 LSB (~ -90 dBFS) alternating dither so mediaserverd sees a live non-zero stream
        var pcm = Data(count: Int(dataSize))
        pcm.withUnsafeMutableBytes { rawBuf in
            let samples = rawBuf.bindMemory(to: Int16.self)
            for i in 0..<sampleCount {
                samples[i] = (i & 1) == 0 ? 1 : -1
            }
        }
        data.append(pcm)
        return data
    }

    private func startFrameTimer() {
        stopFrameTimer()
        let interval = max(0.5, monitor?.refreshInterval ?? 1.0)
        let timer = DispatchSource.makeTimerSource(queue: .main)
        timer.schedule(deadline: .now() + interval, repeating: interval, leeway: .milliseconds(50))
        timer.setEventHandler { [weak self] in
            Task { @MainActor in
                guard let self else { return }
                if self.isActive {
                    // Re-verify keep-alive player is running in background
                    if self.silentPlayer?.isPlaying != true {
                        self.configureAudioSession()
                        self.startSilentKeepAlive()
                    }
                }
                self.monitor?.sampleLive()
                self.pushCurrentFrame()
            }
        }
        timer.resume()
        frameTimer = timer
    }

    private func stopFrameTimer() {
        frameTimer?.cancel()
        frameTimer = nil
    }

    private func targetFrameSize() -> (width: Int, height: Int) {
        switch style {
        case .pill:
            return (640, 176)
        case .card:
            return (540, 340)
        }
    }

    func pushCurrentFrame() {
        guard let layer = hostView?.sampleBufferLayer, let m = monitor else { return }

        // Always flush stale queued frames before pushing the fresh telemetry frame
        // so the display queue never backs up or stalls on iOS 17-26.
        if layer.status == .failed {
            layer.flush()
            hostView?.configureRunningTimebase()
        } else {
            layer.flush()
        }
        if let tb = layer.controlTimebase {
            CMTimebaseSetTime(tb, time: CMClockGetTime(CMClockGetHostTimeClock()))
            CMTimebaseSetRate(tb, rate: 1.0)
        }

        let sz = targetFrameSize()
        guard let pixelBuffer = renderTelemetryBuffer(width: sz.width, height: sz.height, monitor: m) else { return }

        var formatDesc: CMVideoFormatDescription?
        let fmtStatus = CMVideoFormatDescriptionCreateForImageBuffer(
            allocator: kCFAllocatorDefault,
            imageBuffer: pixelBuffer,
            formatDescriptionOut: &formatDesc
        )
        guard fmtStatus == noErr, let desc = formatDesc else { return }

        let nowPts = layer.controlTimebase.map { CMTimebaseGetTime($0) } ?? CMClockGetTime(CMClockGetHostTimeClock())
        var timing = CMSampleTimingInfo(
            duration: CMTime(seconds: max(0.5, m.refreshInterval), preferredTimescale: 600),
            presentationTimeStamp: nowPts,
            decodeTimeStamp: CMTime.invalid
        )

        var sampleBuffer: CMSampleBuffer?
        let bufStatus = CMSampleBufferCreateReadyWithImageBuffer(
            allocator: kCFAllocatorDefault,
            imageBuffer: pixelBuffer,
            formatDescription: desc,
            sampleTiming: &timing,
            sampleBufferOut: &sampleBuffer
        )
        guard bufStatus == noErr, let sb = sampleBuffer else { return }

        if let attachments = CMSampleBufferGetSampleAttachmentsArray(sb, createIfNecessary: true) {
            let dict = unsafeBitCast(CFArrayGetValueAtIndex(attachments, 0), to: CFMutableDictionary.self)
            CFDictionarySetValue(
                dict,
                Unmanaged.passUnretained(kCMSampleAttachmentKey_DisplayImmediately).toOpaque(),
                Unmanaged.passUnretained(kCFBooleanTrue).toOpaque()
            )
        }

        layer.enqueue(sb)
    }

    private func renderTelemetryBuffer(width: Int, height: Int, monitor m: HardwareMonitor) -> CVPixelBuffer? {
        let attrs: [CFString: Any] = [
            kCVPixelBufferCGImageCompatibilityKey: true,
            kCVPixelBufferCGBitmapContextCompatibilityKey: true,
            kCVPixelBufferIOSurfacePropertiesKey: [:]
        ]
        var pbOut: CVPixelBuffer?
        let status = CVPixelBufferCreate(
            kCFAllocatorDefault,
            width,
            height,
            kCVPixelFormatType_32BGRA,
            attrs as CFDictionary,
            &pbOut
        )
        guard status == kCVReturnSuccess, let pb = pbOut else { return nil }

        CVPixelBufferLockBaseAddress(pb, [])
        defer { CVPixelBufferUnlockBaseAddress(pb, []) }

        guard let base = CVPixelBufferGetBaseAddress(pb) else { return nil }
        let bytesPerRow = CVPixelBufferGetBytesPerRow(pb)
        let colorSpace = CGColorSpaceCreateDeviceRGB()

        guard let ctx = CGContext(
            data: base,
            width: width,
            height: height,
            bitsPerComponent: 8,
            bytesPerRow: bytesPerRow,
            space: colorSpace,
            bitmapInfo: CGBitmapInfo.byteOrder32Little.rawValue | CGImageAlphaInfo.premultipliedFirst.rawValue
        ) else { return nil }

        // Flip to top-left UIKit coordinates for crisp text drawing
        ctx.translateBy(x: 0, y: CGFloat(height))
        ctx.scaleBy(x: 1, y: -1)

        UIGraphicsPushContext(ctx)
        defer { UIGraphicsPopContext() }

        let rect = CGRect(x: 0, y: 0, width: width, height: height)

        // Deep Liquid Glass gradient background
        let bgColors = [
            UIColor(red: 0.055, green: 0.086, blue: 0.165, alpha: 1.0).cgColor,
            UIColor(red: 0.095, green: 0.125, blue: 0.235, alpha: 1.0).cgColor,
            UIColor(red: 0.035, green: 0.055, blue: 0.115, alpha: 1.0).cgColor
        ]
        if let grad = CGGradient(colorsSpace: colorSpace, colors: bgColors as CFArray, locations: [0, 0.48, 1]) {
            ctx.drawLinearGradient(grad, start: .zero, end: CGPoint(x: width, y: height), options: [])
        }

        // Specular glow blob
        let glowColors = [
            UIColor(red: 0.22, green: 0.74, blue: 0.97, alpha: 0.24).cgColor,
            UIColor(red: 0.22, green: 0.74, blue: 0.97, alpha: 0.0).cgColor
        ]
        if let glow = CGGradient(colorsSpace: colorSpace, colors: glowColors as CFArray, locations: [0, 1]) {
            ctx.drawRadialGradient(
                glow,
                startCenter: CGPoint(x: CGFloat(width) * 0.18, y: CGFloat(height) * 0.15),
                startRadius: 8,
                endCenter: CGPoint(x: CGFloat(width) * 0.18, y: CGFloat(height) * 0.15),
                endRadius: CGFloat(max(width, height)) * 0.55,
                options: []
            )
        }

        // Subtle glass inner border
        let borderRect = rect.insetBy(dx: 4, dy: 4)
        let borderPath = UIBezierPath(roundedRect: borderRect, cornerRadius: style == .pill ? 42 : 28)
        UIColor(red: 0.55, green: 0.85, blue: 1.0, alpha: 0.35).setStroke()
        borderPath.lineWidth = 2.0
        borderPath.stroke()

        // Build active metric entries
        var items: [(label: String, value: String, color: UIColor)] = []
        if showCpu {
            items.append(("CPU", String(format: "%.0f%%", m.cpuUsagePct), UIColor(red: 0.22, green: 0.74, blue: 0.97, alpha: 1)))
        }
        if showRam {
            items.append(("RAM", String(format: "%.0f%%", m.memUsedPct), UIColor(red: 0.20, green: 0.83, blue: 0.60, alpha: 1)))
        }
        if showNet {
            let downShort = formatCompactSpeed(m.netDownKBps)
            items.append(("↓网速", downShort, UIColor(red: 0.65, green: 0.55, blue: 0.98, alpha: 1)))
        }
        if showBattery {
            let batStr = m.batteryPct >= 0 ? "\(m.batteryPct)%" : "--"
            let c = (0...20).contains(m.batteryPct)
                ? UIColor(red: 0.98, green: 0.44, blue: 0.52, alpha: 1)
                : UIColor(red: 0.98, green: 0.75, blue: 0.14, alpha: 1)
            items.append(("电量", batStr, c))
        }
        if showClock {
            items.append(("时间", clockFormatter.string(from: Date()), UIColor(red: 0.90, green: 0.95, blue: 1.0, alpha: 1)))
        }
        if items.isEmpty {
            items.append(("iLyk", "监控中", UIColor(red: 0.22, green: 0.74, blue: 0.97, alpha: 1)))
        }

        if style == .pill {
            drawPillLayout(width: CGFloat(width), height: CGFloat(height), items: items)
        } else {
            drawCardLayout(width: CGFloat(width), height: CGFloat(height), items: items, monitor: m)
        }

        return pb
    }

    private func drawPillLayout(width: CGFloat, height: CGFloat, items: [(label: String, value: String, color: UIColor)]) {
        let count = CGFloat(items.count)
        let padX: CGFloat = 22
        let colW = (width - padX * 2) / count

        for (i, item) in items.enumerated() {
            let cx = padX + colW * CGFloat(i)

            if i > 0 {
                let div = UIBezierPath()
                div.move(to: CGPoint(x: cx, y: 34))
                div.addLine(to: CGPoint(x: cx, y: height - 34))
                UIColor.white.withAlphaComponent(0.16).setStroke()
                div.lineWidth = 1.5
                div.stroke()
            }

            // Dot + label
            let dotRect = CGRect(x: cx + colW * 0.5 - 42, y: 38, width: 12, height: 12)
            item.color.setFill()
            UIBezierPath(ovalIn: dotRect).fill()

            let labelAttrs: [NSAttributedString.Key: Any] = [
                .font: UIFont.systemFont(ofSize: 22, weight: .semibold),
                .foregroundColor: UIColor(white: 0.85, alpha: 0.9)
            ]
            let labelNS = item.label as NSString
            let labelSize = labelNS.size(withAttributes: labelAttrs)
            labelNS.draw(
                at: CGPoint(x: cx + colW * 0.5 - labelSize.width * 0.5 + 8, y: 30),
                withAttributes: labelAttrs
            )

            // Big value
            let valFontSize: CGFloat = item.value.count >= 8 ? 26 : (item.value.count >= 6 ? 32 : 40)
            let valAttrs: [NSAttributedString.Key: Any] = [
                .font: UIFont.monospacedDigitSystemFont(ofSize: valFontSize, weight: .bold),
                .foregroundColor: UIColor.white
            ]
            let valNS = item.value as NSString
            let valSize = valNS.size(withAttributes: valAttrs)
            valNS.draw(
                at: CGPoint(x: cx + (colW - valSize.width) * 0.5, y: 80 + (48 - valSize.height) * 0.5),
                withAttributes: valAttrs
            )
        }
    }

    private func drawCardLayout(width: CGFloat, height: CGFloat, items: [(label: String, value: String, color: UIColor)], monitor m: HardwareMonitor) {
        // Header bar
        let titleAttrs: [NSAttributedString.Key: Any] = [
            .font: UIFont.systemFont(ofSize: 22, weight: .bold),
            .foregroundColor: UIColor(red: 0.22, green: 0.74, blue: 0.97, alpha: 1)
        ]
        ("iLyk 硬件悬浮" as NSString).draw(at: CGPoint(x: 28, y: 22), withAttributes: titleAttrs)

        let thermalAttrs: [NSAttributedString.Key: Any] = [
            .font: UIFont.systemFont(ofSize: 19, weight: .semibold),
            .foregroundColor: UIColor(white: 0.80, alpha: 0.9)
        ]
        let tStr = "\(m.netInterface) · \(m.thermalStateText)" as NSString
        let tSz = tStr.size(withAttributes: thermalAttrs)
        tStr.draw(at: CGPoint(x: width - 28 - tSz.width, y: 24), withAttributes: thermalAttrs)

        // Metric rows
        let rowStartY: CGFloat = 68
        let rowH: CGFloat = min(40, (height - 140) / CGFloat(max(items.count, 1)))
        for (i, item) in items.enumerated() {
            let y = rowStartY + CGFloat(i) * rowH
            item.color.setFill()
            UIBezierPath(ovalIn: CGRect(x: 30, y: y + 10, width: 10, height: 10)).fill()

            let lAttrs: [NSAttributedString.Key: Any] = [
                .font: UIFont.systemFont(ofSize: 22, weight: .medium),
                .foregroundColor: UIColor(white: 0.82, alpha: 0.95)
            ]
            (item.label as NSString).draw(at: CGPoint(x: 50, y: y + 1), withAttributes: lAttrs)

            let vAttrs: [NSAttributedString.Key: Any] = [
                .font: UIFont.monospacedDigitSystemFont(ofSize: 24, weight: .bold),
                .foregroundColor: UIColor.white
            ]
            let vNS = item.value as NSString
            let vSz = vNS.size(withAttributes: vAttrs)
            vNS.draw(at: CGPoint(x: width - 30 - vSz.width, y: y), withAttributes: vAttrs)
        }

        // Bottom CPU sparkline
        let vals = m.cpuHistory
        if vals.count > 1 {
            let chartX: CGFloat = 28
            let chartY: CGFloat = height - 66
            let chartW: CGFloat = width - 56
            let chartH: CGFloat = 44

            UIColor.white.withAlphaComponent(0.08).setFill()
            UIBezierPath(roundedRect: CGRect(x: chartX, y: chartY, width: chartW, height: chartH), cornerRadius: 8).fill()

            let line = UIBezierPath()
            let maxV = max(vals.max() ?? 100.0, 20.0)
            let stepX = chartW / CGFloat(vals.count - 1)
            for (idx, v) in vals.enumerated() {
                let x = chartX + CGFloat(idx) * stepX
                let y = chartY + chartH - CGFloat(v / maxV) * (chartH - 8) - 4
                if idx == 0 { line.move(to: CGPoint(x: x, y: y)) }
                else { line.addLine(to: CGPoint(x: x, y: y)) }
            }
            UIColor(red: 0.22, green: 0.74, blue: 0.97, alpha: 1).setStroke()
            line.lineWidth = 3.0
            line.lineCapStyle = .round
            line.lineJoinStyle = .round
            line.stroke()
        }
    }

    private func formatCompactSpeed(_ kbps: Double) -> String {
        if kbps >= 1024.0 {
            return String(format: "%.1fM", kbps / 1024.0)
        }
        return String(format: "%.0fK", kbps)
    }
}

extension PiPMonitorController: AVPictureInPictureControllerDelegate {
    nonisolated func pictureInPictureControllerDidStartPictureInPicture(_ pictureInPictureController: AVPictureInPictureController) {
        Task { @MainActor in
            self.isActive = true
            self.statusHint = "画中画运行中 · 后台持续刷新，可任意拖动/缩放"
            pictureInPictureController.requiresLinearPlayback = true
            if pictureInPictureController.responds(to: NSSelectorFromString("setControlsStyle:")) {
                pictureInPictureController.setValue(1, forKey: "controlsStyle")
            }
            pictureInPictureController.invalidatePlaybackState()
            self.configureAudioSession()
            self.startSilentKeepAlive()
            self.startFrameTimer()
        }
    }

    nonisolated func pictureInPictureControllerDidStopPictureInPicture(_ pictureInPictureController: AVPictureInPictureController) {
        Task { @MainActor in
            self.isActive = false
            self.stopFrameTimer()
            self.stopSilentKeepAlive()
            self.statusHint = "画中画悬浮窗已关闭"
        }
    }

    nonisolated func pictureInPictureController(_ pictureInPictureController: AVPictureInPictureController, failedToStartPictureInPictureWithError error: Error) {
        Task { @MainActor in
            self.isActive = false
            self.stopFrameTimer()
            self.stopSilentKeepAlive()
            self.statusHint = "启动失败：\(error.localizedDescription)"
        }
    }
}

extension PiPMonitorController: AVPictureInPictureSampleBufferPlaybackDelegate {
    nonisolated func pictureInPictureController(_ pictureInPictureController: AVPictureInPictureController, setPlaying playing: Bool) {
        Task { @MainActor in
            // Hardware monitor PiP is always live; never allow iOS to pause the refresh timer while PiP is active.
            if self.isActive || playing {
                self.configureAudioSession()
                self.startSilentKeepAlive()
                self.monitor?.sampleLive()
                self.pushCurrentFrame()
                if self.frameTimer == nil {
                    self.startFrameTimer()
                }
                pictureInPictureController.invalidatePlaybackState()
            }
        }
    }

    nonisolated func pictureInPictureControllerTimeRangeForPlayback(_ pictureInPictureController: AVPictureInPictureController) -> CMTimeRange {
        CMTimeRange(start: .zero, duration: .positiveInfinity)
    }

    nonisolated func pictureInPictureControllerIsPlaybackPaused(_ pictureInPictureController: AVPictureInPictureController) -> Bool {
        false
    }

    nonisolated func pictureInPictureController(_ pictureInPictureController: AVPictureInPictureController, didTransitionToRenderSize newRenderSize: CMVideoDimensions) {
        Task { @MainActor in
            self.pushCurrentFrame()
        }
    }

    nonisolated func pictureInPictureController(_ pictureInPictureController: AVPictureInPictureController, skipByInterval skipInterval: CMTime, completion completionHandler: @escaping () -> Void) {
        completionHandler()
    }
}

struct PiPHostViewRepresentable: UIViewRepresentable {
    let controller: PiPMonitorController
    let monitor: HardwareMonitor

    func makeUIView(context: Context) -> PiPDisplayHostView {
        let view = PiPDisplayHostView(frame: CGRect(x: 0, y: 0, width: 16, height: 16))
        DispatchQueue.main.async {
            controller.attach(hostView: view, monitor: monitor)
        }
        return view
    }

    func updateUIView(_ uiView: PiPDisplayHostView, context: Context) {
        // Keep attached
    }
}
