import SwiftUI

struct ContentView: View {
    @EnvironmentObject private var monitor: HardwareMonitor
    @EnvironmentObject private var pip: PiPMonitorController
    @State private var selectedTab: Int = 0

    var body: some View {
        ZStack {
            if #available(iOS 26.0, *) {
                // iOS 26+ renders authentic Apple native Liquid Glass floating TabView automatically!
                TabView(selection: $selectedTab) {
                    OverviewView()
                        .tabItem { Label("概览", systemImage: "gauge.with.dots.needle.33percent") }
                        .tag(0)
                    HardwareView()
                        .tabItem { Label("硬件大全", systemImage: "cpu.fill") }
                        .tag(1)
                    SensorsView()
                        .tabItem { Label("传感器", systemImage: "gyroscope") }
                        .tag(2)
                    AboutView()
                        .tabItem { Label("设置", systemImage: "gearshape.fill") }
                        .tag(3)
                }
                .tint(GlassPalette.cyan)
            } else {
                // iOS 16–25: floating .ultraThinMaterial frosted glass capsule bar with sliding bubble
                ZStack(alignment: .bottom) {
                    GlassPalette.bgDark.ignoresSafeArea()

                    // Keep all 4 views alive so every tab preserves its scroll position!
                    OverviewView().opacity(selectedTab == 0 ? 1 : 0).allowsHitTesting(selectedTab == 0)
                    HardwareView().opacity(selectedTab == 1 ? 1 : 0).allowsHitTesting(selectedTab == 1)
                    SensorsView().opacity(selectedTab == 2 ? 1 : 0).allowsHitTesting(selectedTab == 2)
                    AboutView().opacity(selectedTab == 3 ? 1 : 0).allowsHitTesting(selectedTab == 3)

                    FloatingGlassTabBar(selectedTab: $selectedTab)
                        .padding(.horizontal, 16)
                        .padding(.bottom, 10)
                }
            }

            // Hidden AVSampleBufferDisplayLayer host kept alive in hierarchy for iOS PiP
            PiPHostViewRepresentable(controller: pip, monitor: monitor)
                .frame(width: 4, height: 4)
                .opacity(0.01)
                .allowsHitTesting(false)
        }
    }
}

private struct FloatingGlassTabBar: View {
    @Binding var selectedTab: Int
    @Namespace private var pillNS

    private let items: [(title: String, icon: String)] = [
        ("概览", "gauge.with.dots.needle.33percent"),
        ("硬件大全", "cpu.fill"),
        ("传感器", "gyroscope"),
        ("设置", "gearshape.fill")
    ]

    var body: some View {
        HStack(spacing: 2) {
            ForEach(items.indices, id: \.self) { idx in
                let isSel = selectedTab == idx
                Button {
                    if selectedTab != idx {
                        let gen = UIImpactFeedbackGenerator(style: .light)
                        gen.impactOccurred()
                        withAnimation(.spring(response: 0.34, dampingFraction: 0.74)) {
                            selectedTab = idx
                        }
                    }
                } label: {
                    VStack(spacing: 3) {
                        Image(systemName: items[idx].icon)
                            .font(.system(size: 18, weight: isSel ? .bold : .medium))
                            .foregroundStyle(isSel ? GlassPalette.cyan : GlassPalette.textSecondary)
                        Text(items[idx].title)
                            .font(.system(size: 10.5, weight: isSel ? .bold : .medium))
                            .foregroundStyle(isSel ? .white : GlassPalette.textSecondary)
                            .lineLimit(1)
                    }
                    .frame(maxWidth: .infinity)
                    .frame(height: 52)
                    .background {
                        if isSel {
                            Capsule()
                                .fill(
                                    LinearGradient(
                                        colors: [GlassPalette.cyan.opacity(0.28), GlassPalette.violet.opacity(0.18)],
                                        startPoint: .topLeading,
                                        endPoint: .bottomTrailing
                                    )
                                )
                                .overlay(
                                    Capsule()
                                        .stroke(
                                            LinearGradient(
                                                colors: [.white.opacity(0.5), GlassPalette.cyan.opacity(0.45)],
                                                startPoint: .topLeading,
                                                endPoint: .bottomTrailing
                                            ),
                                            lineWidth: 1
                                        )
                                )
                                .matchedGeometryEffect(id: "activeGlassPill", in: pillNS)
                        }
                    }
                }
                .buttonStyle(.plain)
            }
        }
        .padding(5)
        .background(.ultraThinMaterial, in: Capsule())
        .background(
            Capsule()
                .fill(Color(red: 0.06, green: 0.10, blue: 0.18).opacity(0.55))
        )
        .overlay(
            Capsule()
                .stroke(
                    LinearGradient(
                        colors: [.white.opacity(0.36), GlassPalette.cyan.opacity(0.24), GlassPalette.violet.opacity(0.18)],
                        startPoint: .topLeading,
                        endPoint: .bottomTrailing
                    ),
                    lineWidth: 1
                )
        )
        .shadow(color: .black.opacity(0.35), radius: 18, y: 8)
    }
}
