import SwiftUI

enum GlassPalette {
    static let bgDark = Color(red: 0x09 / 255.0, green: 0x0E / 255.0, blue: 0x1A / 255.0)
    static let surfaceDark = Color(red: 0x11 / 255.0, green: 0x1A / 255.0, blue: 0x2E / 255.0)
    static let cardTop = Color(red: 0x16 / 255.0, green: 0x22 / 255.0, blue: 0x38 / 255.0)
    static let cardBottom = Color(red: 0x10 / 255.0, green: 0x19 / 255.0, blue: 0x2B / 255.0)
    static let cardBorder = Color(red: 0x26 / 255.0, green: 0x38 / 255.0, blue: 0x56 / 255.0)

    static let cyan = Color(red: 0x38 / 255.0, green: 0xBD / 255.0, blue: 0xF8 / 255.0)
    static let violet = Color(red: 0xA7 / 255.0, green: 0x8B / 255.0, blue: 0xFA / 255.0)
    static let emerald = Color(red: 0x34 / 255.0, green: 0xD3 / 255.0, blue: 0x99 / 255.0)
    static let amber = Color(red: 0xFB / 255.0, green: 0xBF / 255.0, blue: 0x24 / 255.0)
    static let rose = Color(red: 0xFB / 255.0, green: 0x71 / 255.0, blue: 0x85 / 255.0)

    static let textPrimary = Color(red: 0xF8 / 255.0, green: 0xFA / 255.0, blue: 0xFC / 255.0)
    static let textSecondary = Color(red: 0x94 / 255.0, green: 0xA3 / 255.0, blue: 0xB8 / 255.0)
    static let textMuted = Color(red: 0x64 / 255.0, green: 0x74 / 255.0, blue: 0x8B / 255.0)
}

struct GlassCard<Content: View>: View {
    var borderColor: Color = GlassPalette.cardBorder
    var padding: CGFloat = 15
    @ViewBuilder var content: () -> Content

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            content()
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(padding)
        .background(
            RoundedRectangle(cornerRadius: 20, style: .continuous)
                .fill(
                    LinearGradient(
                        colors: [GlassPalette.cardTop, GlassPalette.cardBottom],
                        startPoint: .topLeading,
                        endPoint: .bottomTrailing
                    )
                )
        )
        .overlay(
            RoundedRectangle(cornerRadius: 20, style: .continuous)
                .stroke(
                    LinearGradient(
                        colors: [Color.white.opacity(0.16), borderColor.opacity(0.7)],
                        startPoint: .topLeading,
                        endPoint: .bottomTrailing
                    ),
                    lineWidth: 1
                )
        )
    }
}

struct SectionHeader: View {
    let title: String
    var accent: Color = GlassPalette.cyan
    var trailing: String? = nil

    var body: some View {
        HStack(spacing: 8) {
            Capsule()
                .fill(accent)
                .frame(width: 4, height: 15)
            Text(title)
                .font(.system(size: 14.5, weight: .bold))
                .foregroundStyle(GlassPalette.textPrimary)
            Spacer()
            if let trailing {
                Text(trailing)
                    .font(.system(size: 11.5, weight: .semibold, design: .monospaced))
                    .foregroundStyle(accent)
            }
        }
    }
}

struct KeyValueRow: View {
    let label: String
    let value: String
    var valueColor: Color = GlassPalette.textPrimary

    var body: some View {
        HStack(alignment: .center, spacing: 10) {
            Text(label)
                .font(.system(size: 12.5))
                .foregroundStyle(GlassPalette.textSecondary)
                .frame(maxWidth: .infinity, alignment: .leading)
            Text(value)
                .font(.system(size: 12.5, weight: .semibold, design: .monospaced))
                .foregroundStyle(valueColor)
                .multilineTextAlignment(.trailing)
                .lineLimit(2)
        }
        .padding(.vertical, 2.5)
    }
}

struct RingGauge: View {
    let progress: Double
    let color: Color
    let centerText: String
    let subText: String

    var body: some View {
        GeometryReader { geo in
            let side = min(geo.size.width, geo.size.height)
            let lineW = max(4.5, min(6.5, side * 0.088))
            ZStack {
                Circle()
                    .stroke(Color.white.opacity(0.14), lineWidth: lineW)
                Circle()
                    .trim(from: 0, to: CGFloat(min(max(progress, 0.02), 1.0)))
                    .stroke(color, style: StrokeStyle(lineWidth: lineW, lineCap: .round))
                    .rotationEffect(.degrees(-90))
                    .animation(.easeOut(duration: 0.35), value: progress)
                VStack(spacing: 1) {
                    Text(centerText)
                        .font(.system(size: max(11, side * 0.19), weight: .bold, design: .monospaced))
                        .foregroundStyle(GlassPalette.textPrimary)
                        .lineLimit(1)
                        .minimumScaleFactor(0.65)
                    Text(subText)
                        .font(.system(size: max(8.5, side * 0.125), weight: .medium))
                        .foregroundStyle(GlassPalette.textSecondary)
                        .lineLimit(1)
                        .minimumScaleFactor(0.7)
                }
                .padding(.horizontal, lineW + 2)
            }
            .padding(lineW / 2)
            .frame(width: geo.size.width, height: geo.size.height)
        }
        .aspectRatio(1, contentMode: .fit)
    }
}

struct SparklineView: View {
    let values: [Double]
    let color: Color

    var body: some View {
        Canvas { context, size in
            guard values.count > 1 else { return }
            let maxV = max(values.max() ?? 1.0, 1.0)
            let stepX = size.width / CGFloat(max(values.count - 1, 1))

            var linePath = Path()
            var fillPath = Path()
            for (idx, val) in values.enumerated() {
                let x = CGFloat(idx) * stepX
                let y = size.height - CGFloat(val / maxV) * (size.height - 6) - 3
                if idx == 0 {
                    linePath.move(to: CGPoint(x: x, y: y))
                    fillPath.move(to: CGPoint(x: x, y: size.height))
                    fillPath.addLine(to: CGPoint(x: x, y: y))
                } else {
                    linePath.addLine(to: CGPoint(x: x, y: y))
                    fillPath.addLine(to: CGPoint(x: x, y: y))
                }
            }
            fillPath.addLine(to: CGPoint(x: CGFloat(values.count - 1) * stepX, y: size.height))
            fillPath.closeSubpath()

            context.fill(
                fillPath,
                with: .linearGradient(
                    Gradient(colors: [color.opacity(0.32), color.opacity(0.0)]),
                    startPoint: CGPoint(x: 0, y: 0),
                    endPoint: CGPoint(x: 0, y: size.height)
                )
            )
            context.stroke(linePath, with: .color(color), style: StrokeStyle(lineWidth: 2, lineCap: .round, lineJoin: .round))
        }
    }
}
