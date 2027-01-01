import SwiftUI

struct HardwareView: View {
    @EnvironmentObject private var monitor: HardwareMonitor
    @State private var selectedCategory = 0
    @State private var copiedToast = false

    private let categories = ["全部", "SoC / CPU", "GPU / 屏幕", "内存 / 存储", "电池 / 网络", "系统详情"]

    var body: some View {
        VStack(spacing: 0) {
            // Top bar with copy report button
            HStack {
                Text("硬件信息大全")
                    .font(.system(size: 20, weight: .bold))
                    .foregroundStyle(GlassPalette.textPrimary)
                Spacer()
                Button {
                    UIPasteboard.general.string = monitor.formattedReport()
                    let gen = UINotificationFeedbackGenerator()
                    gen.notificationOccurred(.success)
                    withAnimation { copiedToast = true }
                    DispatchQueue.main.asyncAfter(deadline: .now() + 1.8) {
                        withAnimation { copiedToast = false }
                    }
                } label: {
                    Label(copiedToast ? "已复制" : "复制报告", systemImage: copiedToast ? "checkmark" : "doc.on.doc")
                        .font(.system(size: 12, weight: .bold))
                        .foregroundStyle(Color(red: 0.02, green: 0.06, blue: 0.11))
                        .padding(.horizontal, 12)
                        .padding(.vertical, 6)
                        .background(copiedToast ? GlassPalette.emerald : GlassPalette.cyan, in: Capsule())
                }
            }
            .padding(.horizontal, 16)
            .padding(.top, 12)
            .padding(.bottom, 8)

            // Category chips
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 8) {
                    ForEach(categories.indices, id: \.self) { idx in
                        let sel = selectedCategory == idx
                        Button {
                            withAnimation(.easeInOut(duration: 0.18)) { selectedCategory = idx }
                        } label: {
                            Text(categories[idx])
                                .font(.system(size: 12, weight: sel ? .bold : .medium))
                                .foregroundStyle(sel ? Color(red: 0.02, green: 0.06, blue: 0.11) : GlassPalette.textSecondary)
                                .padding(.horizontal, 12)
                                .padding(.vertical, 6)
                                .background(sel ? GlassPalette.cyan : GlassPalette.cardTop, in: Capsule())
                                .overlay(Capsule().stroke(sel ? .clear : GlassPalette.cardBorder, lineWidth: 1))
                        }
                        .buttonStyle(.plain)
                    }
                }
                .padding(.horizontal, 16)
                .padding(.vertical, 4)
            }

            ScrollView {
                VStack(spacing: 12) {
                    if selectedCategory == 0 || selectedCategory == 1 {
                        GlassCard {
                            SectionHeader(title: "SoC 与处理器", accent: GlassPalette.cyan)
                            KeyValueRow(label: "商用机型", value: monitor.marketingName)
                            KeyValueRow(label: "硬件标识符", value: monitor.modelIdentifier)
                            KeyValueRow(label: "芯片型号", value: monitor.chipName, valueColor: GlassPalette.cyan)
                            KeyValueRow(label: "指令集架构", value: monitor.cpuArch)
                            KeyValueRow(label: "核心数量", value: "\(monitor.cpuCores) 核（活跃 \(monitor.activeCores) 核）")
                            KeyValueRow(label: "实时占用率", value: String(format: "%.1f%%", monitor.cpuUsagePct), valueColor: GlassPalette.emerald)
                        }
                    }

                    if selectedCategory == 0 || selectedCategory == 2 {
                        GlassCard {
                            SectionHeader(title: "GPU 与屏幕显示", accent: GlassPalette.violet)
                            KeyValueRow(label: "Metal GPU", value: monitor.gpuName, valueColor: GlassPalette.violet)
                            KeyValueRow(label: "GPU 架构族", value: monitor.gpuFamily)
                            KeyValueRow(label: "统一内存", value: monitor.gpuUnifiedMemory)
                            KeyValueRow(label: "推荐显存预算", value: String(format: "%.2f GB", monitor.gpuRecommendedMemGB))
                            KeyValueRow(label: "硬件光线追踪", value: monitor.gpuSupportsRayTracing ? "支持" : "不支持")
                            Divider().overlay(Color.white.opacity(0.08))
                            KeyValueRow(label: "物理分辨率", value: monitor.screenPhysical)
                            KeyValueRow(label: "逻辑分辨率", value: "\(monitor.screenLogical) \(monitor.screenScale)")
                            KeyValueRow(label: "最大刷新率", value: "\(monitor.screenMaxHz) Hz", valueColor: GlassPalette.cyan)
                            KeyValueRow(label: "显示色域", value: monitor.colorGamut)
                            KeyValueRow(label: "当前亮度", value: "\(monitor.brightnessPct)%")
                        }
                    }

                    if selectedCategory == 0 || selectedCategory == 3 {
                        GlassCard {
                            SectionHeader(title: "内存 (RAM) 与存储", accent: GlassPalette.emerald)
                            KeyValueRow(label: "物理总内存", value: String(format: "%.2f GB", monitor.memTotalGB))
                            KeyValueRow(label: "已用内存", value: String(format: "%.2f GB (%.0f%%)", monitor.memUsedGB, monitor.memUsedPct), valueColor: GlassPalette.emerald)
                            KeyValueRow(label: "活跃内存 Active", value: String(format: "%.2f GB", monitor.memActiveGB))
                            KeyValueRow(label: "常驻内存 Wired", value: String(format: "%.2f GB", monitor.memWiredGB))
                            KeyValueRow(label: "压缩内存 Compressed", value: String(format: "%.2f GB", monitor.memCompressedGB))
                            KeyValueRow(label: "可用内存", value: String(format: "%.2f GB", monitor.memFreeGB))
                            Divider().overlay(Color.white.opacity(0.08))
                            KeyValueRow(label: "存储总容量", value: String(format: "%.1f GB", monitor.storageTotalGB))
                            KeyValueRow(label: "可用容量", value: String(format: "%.1f GB", monitor.storageFreeGB), valueColor: GlassPalette.cyan)
                            KeyValueRow(label: "已用比例", value: String(format: "%.1f%%", monitor.storageUsedPct))
                        }
                    }

                    if selectedCategory == 0 || selectedCategory == 4 {
                        GlassCard {
                            SectionHeader(title: "电池 · 温控 · 网络", accent: GlassPalette.amber)
                            KeyValueRow(label: "当前电量", value: monitor.batteryPct >= 0 ? "\(monitor.batteryPct)%" : "--")
                            KeyValueRow(label: "充电状态", value: monitor.batteryStateText)
                            KeyValueRow(label: "低电量模式", value: monitor.lowPowerMode ? "已开启" : "未开启")
                            KeyValueRow(label: "系统热状态", value: monitor.thermalStateText)
                            Divider().overlay(Color.white.opacity(0.08))
                            KeyValueRow(label: "网络接口", value: monitor.netInterface)
                            KeyValueRow(label: "IPv4 地址", value: monitor.ipv4Address)
                            KeyValueRow(label: "VPN 状态", value: monitor.vpnActive ? "已连接" : "未连接")
                            KeyValueRow(label: "实时下行", value: HardwareMonitor.formatSpeed(monitor.netDownKBps), valueColor: GlassPalette.emerald)
                            KeyValueRow(label: "实时上行", value: HardwareMonitor.formatSpeed(monitor.netUpKBps), valueColor: GlassPalette.cyan)
                        }
                    }

                    if selectedCategory == 0 || selectedCategory == 5 {
                        GlassCard {
                            SectionHeader(title: "操作系统详情", accent: GlassPalette.rose)
                            KeyValueRow(label: "设备名称", value: monitor.deviceName)
                            KeyValueRow(label: "系统版本", value: monitor.osVersion)
                            KeyValueRow(label: "Build 版本号", value: monitor.osBuild)
                            KeyValueRow(label: "Darwin 内核", value: monitor.kernelVersion)
                            KeyValueRow(label: "本次开机时长", value: monitor.uptimeText)
                        }
                    }
                }
                .padding(.horizontal, 16)
                .padding(.top, 10)
                .padding(.bottom, 98)
            }
        }
        .background(GlassPalette.bgDark.ignoresSafeArea())
    }
}
