import SwiftUI

struct AboutView: View {
    @EnvironmentObject private var monitor: HardwareMonitor
    @Environment(\.openURL) private var openURL

    var body: some View {
        ScrollView {
            VStack(spacing: 12) {
                // Header card
                GlassCard(borderColor: GlassPalette.cyan.opacity(0.45)) {
                    HStack(spacing: 14) {
                        if let uiImg = UIImage(named: "AppIcon") {
                            Image(uiImage: uiImg)
                                .resizable()
                                .frame(width: 60, height: 60)
                                .clipShape(RoundedRectangle(cornerRadius: 15, style: .continuous))
                        } else {
                            RoundedRectangle(cornerRadius: 15, style: .continuous)
                                .fill(
                                    LinearGradient(
                                        colors: [GlassPalette.cyan, GlassPalette.violet],
                                        startPoint: .topLeading,
                                        endPoint: .bottomTrailing
                                    )
                                )
                                .frame(width: 60, height: 60)
                                .overlay(
                                    Image(systemName: "cpu.fill")
                                        .font(.system(size: 26))
                                        .foregroundStyle(.white)
                                )
                        }
                        VStack(alignment: .leading, spacing: 4) {
                            Text("iLyk 硬件工具箱 (iOS)")
                                .font(.system(size: 17, weight: .bold))
                                .foregroundStyle(GlassPalette.textPrimary)
                            let appVer = Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "1.1.2"
                            Text("v\(appVer) · 原生 SwiftUI + Liquid Glass")
                                .font(.system(size: 12))
                                .foregroundStyle(GlassPalette.cyan)
                            Text("支持 Apple ID / 个人证书自签名侧载")
                                .font(.system(size: 11))
                                .foregroundStyle(GlassPalette.textSecondary)
                        }
                    }
                }

                // Sampling frequency setting
                GlassCard {
                    let hz = 1.0 / max(monitor.refreshInterval, 0.2)
                    SectionHeader(
                        title: "数据采样频率",
                        accent: GlassPalette.emerald,
                        trailing: String(format: "%.1fs · %.1f Hz", monitor.refreshInterval, hz)
                    )
                    Slider(value: $monitor.refreshInterval, in: 0.5...5.0, step: 0.5)
                        .tint(GlassPalette.cyan)
                    HStack(spacing: 8) {
                        ForEach([0.5, 1.0, 2.0, 5.0], id: \.self) { val in
                            let sel = abs(monitor.refreshInterval - val) < 0.05
                            Button {
                                monitor.refreshInterval = val
                            } label: {
                                Text(val < 1 ? "0.5s" : "\(Int(val))s")
                                    .font(.system(size: 12, weight: sel ? .bold : .medium))
                                    .foregroundStyle(sel ? Color(red: 0.02, green: 0.06, blue: 0.11) : GlassPalette.textSecondary)
                                    .frame(maxWidth: .infinity)
                                    .padding(.vertical, 6)
                                    .background(sel ? GlassPalette.cyan : GlassPalette.cardTop, in: Capsule())
                            }
                            .buttonStyle(.plain)
                        }
                    }
                }

                // Author Links
                GlassCard {
                    SectionHeader(title: "作者与开源地址", accent: GlassPalette.violet)
                    Button {
                        if let u = URL(string: "https://www.iLyk.top") { openURL(u) }
                    } label: {
                        KeyValueRow(label: "个人网站", value: "www.iLyk.top ↗", valueColor: GlassPalette.cyan)
                    }
                    .buttonStyle(.plain)

                    Button {
                        if let u = URL(string: "https://github.com/iLyktop/LiquidGlassMonitor") { openURL(u) }
                    } label: {
                        KeyValueRow(label: "GitHub 仓库", value: "iLyktop/LiquidGlassMonitor ↗", valueColor: GlassPalette.violet)
                    }
                    .buttonStyle(.plain)
                }

                // Technical note
                GlassCard {
                    SectionHeader(title: "技术说明", accent: GlassPalette.amber)
                    Text("• iOS 26+ 自动启用系统原生 Liquid Glass 液态玻璃底部栏；iOS 16–25 自动使用磨砂毛玻璃悬浮胶囊底栏。\n• 仅调用 Apple 公开 API（Metal / Darwin / CoreMotion / UIKit），未越狱环境 100% 安全可用。\n• 使用 Sideloadly / AltStore / SideStore / 轻松签 等工具签名本 IPA 即可安装。")
                        .font(.system(size: 11.5))
                        .foregroundStyle(GlassPalette.textSecondary)
                        .lineSpacing(4)
                }
            }
            .padding(.horizontal, 16)
            .padding(.top, 12)
            .padding(.bottom, 98)
        }
        .background(GlassPalette.bgDark.ignoresSafeArea())
    }
}
