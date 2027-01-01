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
    private var frameTimer: Timer?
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

        let source = AVPictureInPictureController.ContentSource(
            sampleBufferDisplayLayer: hostView.sampleBufferLayer,
            playbackDelegate: self
        )
        let pip = AVPictureInPictureController(contentSource: source)
        pip.delegate = self
        pip.canStartPictureInPictureAutomaticallyFromInline = true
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

        configureAudioSession()
        pushCurrentFrame()
        startFrameTimer()

        if !pip.isPictureInPictureActive {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.08) { [weak self] in
                guard let self, let pip = self.pipController else { return }
                pip.startPictureInPicture()
                self.statusHint = "画中画已请求启动（可退回桌面自由拖动/缩放）"
            }
        }
    }

    func stop() {
        pipController?.stopPictureInPicture()
        stopFrameTimer()
        isActive = false
        statusHint = "画中画悬浮窗已关闭"
    }

    private func configureAudioSession() {
        let session = AVAudioSession.sharedInstance()
        try? session.setCategory(.playback, mode: .moviePlayback, options: [.mixWithOthers])
        try? session.setActive(true)
    }

    private func startFrameTimer() {
        stopFrameTimer()
        let interval = max(0.5, monitor?.refreshInterval ?? 1.0)
        frameTimer = Timer.scheduledTimer(withTimeInterval: interval, repeats: true) { [weak self] _ in
            Task { @MainActor in
                self?.pushCurrentFrame()
            }
        }
    }

    private func stopFrameTimer() {
        frameTimer?.invalidate()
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
        if layer.status == .failed {
            layer.flush()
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

        var timing = CMSampleTimingInfo(
            duration: CMTime.invalid,
            presentationTimeStamp: CMClockGetTime(CMClockGetHostTimeClock()),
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
            self.statusHint = "画中画运行中 · 可退回桌面任意拖动/捏合缩放"
            self.startFrameTimer()
        }
    }

    nonisolated func pictureInPictureControllerDidStopPictureInPicture(_ pictureInPictureController: AVPictureInPictureController) {
        Task { @MainActor in
            self.isActive = false
            self.stopFrameTimer()
            self.statusHint = "画中画悬浮窗已关闭"
        }
    }

    nonisolated func pictureInPictureController(_ pictureInPictureController: AVPictureInPictureController, failedToStartPictureInPictureWithError error: Error) {
        Task { @MainActor in
            self.isActive = false
            self.stopFrameTimer()
            self.statusHint = "启动失败：\(error.localizedDescription)"
        }
    }
}

extension PiPMonitorController: AVPictureInPictureSampleBufferPlaybackDelegate {
    nonisolated func pictureInPictureController(_ pictureInPictureController: AVPictureInPictureController, setPlaying playing: Bool) {
        Task { @MainActor in
            if playing {
                self.pushCurrentFrame()
                self.startFrameTimer()
            } else {
                self.stopFrameTimer()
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
