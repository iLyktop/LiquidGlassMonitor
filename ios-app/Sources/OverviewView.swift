import SwiftUI

struct OverviewView: View {
    @EnvironmentObject private var monitor: HardwareMonitor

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

                // Quick Notice about iOS Floating Window
                GlassCard(borderColor: GlassPalette.amber.opacity(0.4)) {
                    HStack(alignment: .top, spacing: 10) {
                        Image(systemName: "info.circle.fill")
                            .foregroundStyle(GlassPalette.amber)
                            .font(.system(size: 16))
                            .padding(.top, 2)
                        VStack(alignment: .leading, spacing: 3) {
                            Text("为什么 iOS 版没有全局桌面悬浮窗？")
                                .font(.system(size: 13, weight: .bold))
                                .foregroundStyle(GlassPalette.textPrimary)
                            Text("未越狱的 iOS 沙盒禁止任何 App 在其他应用之上绘制透明悬浮窗，因此本版本专注于原生硬件查询与实时监测。")
                                .font(.system(size: 11.5))
                                .foregroundStyle(GlassPalette.textSecondary)
                                .fixedSize(horizontal: false, vertical: true)
                        }
                    }
                }
            }
            .padding(.horizontal, 16)
            .padding(.top, 12)
            .padding(.bottom, 98)
        }
        .background(GlassPalette.bgDark.ignoresSafeArea())
    }
}
