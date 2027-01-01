import SwiftUI

struct SensorsView: View {
    @EnvironmentObject private var monitor: HardwareMonitor

    var body: some View {
        ScrollView {
            VStack(spacing: 12) {
                HStack {
                    Text("实时传感器")
                        .font(.system(size: 20, weight: .bold))
                        .foregroundStyle(GlassPalette.textPrimary)
                    Spacer()
                    Text("CoreMotion 实时")
                        .font(.system(size: 11.5, weight: .semibold))
                        .foregroundStyle(GlassPalette.emerald)
                        .padding(.horizontal, 10)
                        .padding(.vertical, 4)
                        .background(GlassPalette.emerald.opacity(0.16), in: Capsule())
                }

                // Accelerometer
                GlassCard {
                    SectionHeader(title: "加速度计 (G)", accent: GlassPalette.cyan)
                    AxisBarRow(axis: "X", value: monitor.accel.x, maxAbs: 2.0, color: GlassPalette.cyan)
                    AxisBarRow(axis: "Y", value: monitor.accel.y, maxAbs: 2.0, color: GlassPalette.emerald)
                    AxisBarRow(axis: "Z", value: monitor.accel.z, maxAbs: 2.0, color: GlassPalette.violet)
                }

                // Gyroscope
                GlassCard {
                    SectionHeader(title: "陀螺仪 (rad/s)", accent: GlassPalette.violet, trailing: monitor.hasGyro ? "就绪" : "不可用")
                    AxisBarRow(axis: "X", value: monitor.gyro.x, maxAbs: 6.0, color: GlassPalette.rose)
                    AxisBarRow(axis: "Y", value: monitor.gyro.y, maxAbs: 6.0, color: GlassPalette.amber)
                    AxisBarRow(axis: "Z", value: monitor.gyro.z, maxAbs: 6.0, color: GlassPalette.cyan)
                }

                // Attitude
                GlassCard {
                    SectionHeader(title: "设备姿态 (°)", accent: GlassPalette.amber)
                    KeyValueRow(label: "俯仰角 Pitch", value: String(format: "%.1f°", monitor.attitude.pitch))
                    KeyValueRow(label: "翻滚角 Roll", value: String(format: "%.1f°", monitor.attitude.roll))
                    KeyValueRow(label: "偏航角 Yaw", value: String(format: "%.1f°", monitor.attitude.yaw))
                }

                // Magnetometer
                GlassCard {
                    SectionHeader(title: "磁力计 (μT)", accent: GlassPalette.emerald)
                    KeyValueRow(label: "X 轴", value: String(format: "%.1f μT", monitor.mag.x))
                    KeyValueRow(label: "Y 轴", value: String(format: "%.1f μT", monitor.mag.y))
                    KeyValueRow(label: "Z 轴", value: String(format: "%.1f μT", monitor.mag.z))
                }

                // Barometer
                GlassCard {
                    SectionHeader(title: "气压计与相对海拔", accent: GlassPalette.rose, trailing: monitor.hasBarometer ? "就绪" : "不支持")
                    if let p = monitor.pressureHPa {
                        KeyValueRow(label: "当前气压", value: String(format: "%.2f hPa", p), valueColor: GlassPalette.cyan)
                    } else {
                        KeyValueRow(label: "当前气压", value: "等待传感器数据...")
                    }
                    if let alt = monitor.relativeAltM {
                        KeyValueRow(label: "相对海拔变化", value: String(format: "%.2f m", alt))
                    }
                }
            }
            .padding(.horizontal, 16)
            .padding(.top, 12)
            .padding(.bottom, 98)
        }
        .background(GlassPalette.bgDark.ignoresSafeArea())
        .onAppear { monitor.startSensors() }
        .onDisappear { monitor.stopSensors() }
    }
}

private struct AxisBarRow: View {
    let axis: String
    let value: Double
    let maxAbs: Double
    let color: Color

    var body: some View {
        HStack(spacing: 10) {
            Text(axis)
                .font(.system(size: 12, weight: .bold, design: .monospaced))
                .foregroundStyle(color)
                .frame(width: 16)
            GeometryReader { geo in
                let w = geo.size.width
                let frac = min(abs(value) / max(maxAbs, 0.1), 1.0)
                ZStack(alignment: .leading) {
                    Capsule().fill(Color.white.opacity(0.1))
                    Capsule().fill(color).frame(width: max(4, w * CGFloat(frac)))
                }
            }
            .frame(height: 6)
            Text(String(format: "%+.3f", value))
                .font(.system(size: 11.5, weight: .semibold, design: .monospaced))
                .foregroundStyle(GlassPalette.textPrimary)
                .frame(width: 66, alignment: .trailing)
        }
        .padding(.vertical, 2)
    }
}
