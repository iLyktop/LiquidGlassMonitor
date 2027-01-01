import SwiftUI

struct OverviewView: View {
    @EnvironmentObject private var monitor: HardwareMonitor
    @EnvironmentObject private var pip: PiPMonitorController

    var body: some View {
        ScrollView {
            VStack(spacing: 12) {
                // Hero Device Card
                VStack(alignment: .leading, spacing: 10) {
                    HStack(alignment: .center, spacing: 10) {
                        VStack(alignment: .leading, spacing: 4) {
                            Text(monitor.marketingName.isEmpty ? "读取设备中..." : monitor.marketingName)
                                .font(.system(size: 21, weight: .bold))
                                .foregroundStyle(GlassPalette.textPrimary)
                            Text("\(monitor.chipName)  ·  \(monitor.cpuCores) 核 \(monitor.cpuArch)")
                                .font(.system(size: 13, weight: .semibold))
                                .foregroundStyle(GlassPalette.cyan)
                        }
                        Spacer()
                        Text(monitor.osVersion)
                            .font(.system(size: 11.5, weight: .bold))
                            .foregroundStyle(GlassPalette.cyan)
                            .padding(.horizontal, 10)
                            .padding(.vertical, 5)
                            .background(GlassPalette.cyan.opacity(0.16), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                    }
                    Text("\(monitor.modelIdentifier)  ·  \(monitor.screenMaxHz)Hz  ·  已运行 \(monitor.uptimeText)")
                        .font(.system(size: 11.5))
                        .foregroundStyle(GlassPalette.textSecondary)
                }
                .padding(18)
                .frame(maxWidth: .infinity, alignment: .leading)
                .background(
                    RoundedRectangle(cornerRadius: 22, style: .continuous)
                        .fill(
                            LinearGradient(
                                colors: [Color(red: 0.075, green: 0.149, blue: 0.27), Color(red: 0.094, green: 0.114, blue: 0.227), Color(red: 0.055, green: 0.094, blue: 0.169)],
                                startPoint: .topLeading,
                                endPoint: .bottomTrailing
                            )
                        )
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 22, style: .continuous)
                        .stroke(GlassPalette.cyan.opacity(0.45), lineWidth: 1)
                )

                // Interactive PiP Floating Overlay Card (No Jailbreak!)
                GlassCard(borderColor: pip.isActive ? GlassPalette.emerald.opacity(0.65) : GlassPalette.cyan.opacity(0.4)) {
                    HStack(alignment: .center, spacing: 10) {
                        VStack(alignment: .leading, spacing: 3) {
                            HStack(spacing: 6) {
                                Circle()
                                    .fill(pip.isActive ? GlassPalette.emerald : GlassPalette.cyan)
                                    .frame(width: 7, height: 7)
                                Text(pip.isActive ? "画中画悬浮窗运行中" : "画中画悬浮窗（免越狱）")
                                    .font(.system(size: 14.5, weight: .bold))
                                    .foregroundStyle(pip.isActive ? GlassPalette.emerald : GlassPalette.textPrimary)
                            }
                            Text(pip.statusHint)
                                .font(.system(size: 11.5))
                                .foregroundStyle(GlassPalette.textSecondary)
                                .lineLimit(2)
                        }
                        Spacer()
                        Button {
                            pip.toggle()
                        } label: {
                            Text(pip.isActive ? "关闭" : "开启画中画")
                                .font(.system(size: 12.5, weight: .bold))
                                .foregroundStyle(Color(red: 0.02, green: 0.06, blue: 0.11))
                                .padding(.horizontal, 14)
                                .padding(.vertical, 8)
                                .background(pip.isActive ? GlassPalette.rose : GlassPalette.cyan, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                        }
                        .buttonStyle(.plain)
                    }

                    // Style Picker
                    Picker("样式", selection: $pip.style) {
                        ForEach(PiPStyle.allCases) { st in
                            Text(st.rawValue).tag(st)
                        }
                    }
                    .pickerStyle(.segmented)
                    .padding(.top, 2)

                    // Metric chips for PiP
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(spacing: 6) {
                            PiPChip(title: "CPU", isOn: $pip.showCpu, color: GlassPalette.cyan)
                            PiPChip(title: "RAM", isOn: $pip.showRam, color: GlassPalette.emerald)
                            PiPChip(title: "↓网速", isOn: $pip.showNet, color: GlassPalette.violet)
                            PiPChip(title: "电量", isOn: $pip.showBattery, color: GlassPalette.amber)
                            PiPChip(title: "时间", isOn: $pip.showClock, color: GlassPalette.textPrimary)
                        }
                    }
                }

                // 4 Live Circular Ring Gauges (always equal-width perfect circles)
                GlassCard {
                    SectionHeader(title: "实时核心状态", accent: GlassPalette.cyan)
                    HStack(spacing: 8) {
                        RingGauge(
                            progress: monitor.cpuUsagePct / 100.0,
                            color: GlassPalette.cyan,
                            centerText: String(format: "%.0f%%", monitor.cpuUsagePct),
                            subText: "CPU"
                        )
                        RingGauge(
                            progress: monitor.memUsedPct / 100.0,
                            color: GlassPalette.emerald,
                            centerText: String(format: "%.0f%%", monitor.memUsedPct),
                            subText: String(format: "%.1f/%.0fG", monitor.memUsedGB, monitor.memTotalGB)
                        )
                        RingGauge(
                            progress: monitor.storageUsedPct / 100.0,
                            color: GlassPalette.violet,
                            centerText: String(format: "%.0f%%", monitor.storageUsedPct),
                            subText: "存储"
                        )
                        RingGauge(
                            progress: monitor.batteryPct >= 0 ? Double(monitor.batteryPct) / 100.0 : 0.05,
                            color: (0...20).contains(monitor.batteryPct) ? GlassPalette.rose : GlassPalette.amber,
                            centerText: monitor.batteryPct >= 0 ? "\(monitor.batteryPct)%" : "--",
                            subText: monitor.batteryStateText
                        )
                    }
                    .padding(.top, 2)
                }

                // Live Network & Speed Sparkline
                GlassCard {
                    SectionHeader(title: "实时网络与波形", accent: GlassPalette.emerald, trailing: monitor.netInterface)
                    HStack(spacing: 16) {
                        VStack(alignment: .leading, spacing: 2) {
                            Text("下行 ↓")
                                .font(.system(size: 11))
                                .foregroundStyle(GlassPalette.textSecondary)
                            Text(HardwareMonitor.formatSpeed(monitor.netDownKBps))
                                .font(.system(size: 16, weight: .bold, design: .monospaced))
                                .foregroundStyle(GlassPalette.emerald)
                        }
                        VStack(alignment: .leading, spacing: 2) {
                            Text("上行 ↑")
                                .font(.system(size: 11))
                                .foregroundStyle(GlassPalette.textSecondary)
                            Text(HardwareMonitor.formatSpeed(monitor.netUpKBps))
                                .font(.system(size: 16, weight: .bold, design: .monospaced))
                                .foregroundStyle(GlassPalette.cyan)
                        }
                        Spacer()
                        if monitor.vpnActive {
                            Text("VPN")
                                .font(.system(size: 11, weight: .bold))
                                .foregroundStyle(GlassPalette.violet)
                                .padding(.horizontal, 8)
                                .padding(.vertical, 3)
                                .background(GlassPalette.violet.opacity(0.18), in: Capsule())
                        }
                    }
                    SparklineView(values: monitor.downHistory, color: GlassPalette.emerald)
                        .frame(height: 52)
                        .padding(.top, 4)
                    KeyValueRow(label: "局域网 IPv4", value: monitor.ipv4Address)
                }

                // CPU Trend & Thermal Card
                GlassCard {
                    let thermalColor: Color = switch monitor.thermalLevel {
                    case 0: GlassPalette.emerald
                    case 1: GlassPalette.amber
                    default: GlassPalette.rose
                    }
                    SectionHeader(title: "CPU 负载曲线 · 温控", accent: GlassPalette.violet, trailing: monitor.thermalStateText)
                    SparklineView(values: monitor.cpuHistory, color: GlassPalette.violet)
                        .frame(height: 46)
                    KeyValueRow(label: "GPU / Metal", value: monitor.gpuName, valueColor: GlassPalette.cyan)
                    KeyValueRow(label: "系统热状态", value: monitor.thermalStateText, valueColor: thermalColor)
                    KeyValueRow(label: "低电量模式", value: monitor.lowPowerMode ? "已开启" : "未开启")
                }
            }
            .padding(.horizontal, 16)
            .padding(.top, 12)
            .padding(.bottom, 98)
        }
        .background(GlassPalette.bgDark.ignoresSafeArea())
    }
}

private struct PiPChip: View {
    let title: String
    @Binding var isOn: Bool
    let color: Color

    var body: some View {
        Button {
            isOn.toggle()
        } label: {
            Text(title)
                .font(.system(size: 11.5, weight: isOn ? .bold : .medium))
                .foregroundStyle(isOn ? color : GlassPalette.textMuted)
                .padding(.horizontal, 10)
                .padding(.vertical, 5)
                .background(isOn ? color.opacity(0.16) : Color.white.opacity(0.05), in: Capsule())
                .overlay(Capsule().stroke(isOn ? color.opacity(0.55) : Color.white.opacity(0.12), lineWidth: 1))
        }
        .buttonStyle(.plain)
    }
}
