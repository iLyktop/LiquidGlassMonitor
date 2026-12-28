package com.ilyk.hardwaremonitor

import android.content.Context

enum class OverlayStyle(val title: String, val subtitle: String) {
    GLASS_CARD("液态玻璃卡片", "通透卡片 + 迷你波形"),
    NEON_PILL("灵动药丸胶囊", "横向超薄，适合游戏/视频"),
    MINI_ORB("迷你悬浮气泡", "超省空间，点击轮换指标"),
    CYBER_HUD("赛博监控栏", "高对比霓虹 + 等宽数字")
}

enum class OverlayTheme(val title: String) {
    LIQUID_DARK("液态深玻"),
    FROSTED_LIGHT("冰晶浅玻"),
    OBSIDIAN("暗夜黑曜"),
    CYBER_NEON("赛博霓虹"),
    EMERALD("翡翠极简")
}

enum class TextStrokeMode(val title: String) {
    AUTO("自动反色描边"),
    WHITE_BLACK_STROKE("白字包黑边"),
    BLACK_WHITE_STROKE("黑字包白边"),
    OFF("关闭描边")
}

enum class DockMetric(val title: String) {
    POWER("实时功耗"),
    NET_DOWN("下载网速"),
    TEMP("电池温度"),
    BATTERY("电量 %"),
    CPU("CPU 主频"),
    GPU("GPU 状态"),
    RAM("内存占用"),
    CLOCK("当前时间"),
    CUSTOM("自定义文字"),
    NONE("仅色条")
}

data class OverlayConfig(
    val style: OverlayStyle = OverlayStyle.GLASS_CARD,
    val theme: OverlayTheme = OverlayTheme.LIQUID_DARK,
    val strokeMode: TextStrokeMode = TextStrokeMode.AUTO,
    val accentHex: String = "#38BDF8",
    val widthDp: Int = 210,
    val heightDp: Int = 0, // 0 = auto wrap
    val scalePct: Int = 100,
    val alphaPct: Int = 82,
    val cornerRadiusDp: Int = 18,
    val refreshMs: Int = 1000,
    val autoEdgeHide: Boolean = true,
    val touchThrough: Boolean = false,
    val showSparkline: Boolean = true,
    val showNet: Boolean = true,
    val showPower: Boolean = true,
    val showTemp: Boolean = true,
    val showCpu: Boolean = true,
    val showGpu: Boolean = true,
    val showRam: Boolean = false,
    val showClock: Boolean = false,
    val orbMetricIndex: Int = 0,
    val glassBlurEnabled: Boolean = true,
    val glassBlurRadiusPx: Int = 48,
    val dockMetric: DockMetric = DockMetric.POWER,
    val dockCustomText: String = "iLyk"
) {
    companion object {
        const val PREFS_NAME = "ilyk_overlay_prefs_v2"

        val PRESET_ACCENTS = listOf(
            "#38BDF8", "#A78BFA", "#34D399", "#FBBF24", "#FB7185", "#60A5FA", "#2DD4BF", "#F472B6"
        )

        fun load(context: Context): OverlayConfig {
            val sp = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            return OverlayConfig(
                style = OverlayStyle.entries.getOrElse(sp.getInt("style", 0)) { OverlayStyle.GLASS_CARD },
                theme = OverlayTheme.entries.getOrElse(sp.getInt("theme", 0)) { OverlayTheme.LIQUID_DARK },
                strokeMode = TextStrokeMode.entries.getOrElse(sp.getInt("strokeMode", 0)) { TextStrokeMode.AUTO },
                accentHex = sp.getString("accentHex", "#38BDF8") ?: "#38BDF8",
                widthDp = sp.getInt("widthDp", 210).coerceIn(132, 360),
                heightDp = sp.getInt("heightDp", 0).let { if (it <= 0) 0 else it.coerceIn(72, 360) },
                scalePct = sp.getInt("scalePct", 100).coerceIn(70, 150),
                alphaPct = sp.getInt("alphaPct", 62).coerceIn(22, 100),
                cornerRadiusDp = sp.getInt("cornerRadiusDp", 20).coerceIn(6, 28),
                refreshMs = sp.getInt("refreshMs", 1000).coerceIn(200, 5000),
                autoEdgeHide = sp.getBoolean("autoEdgeHide", true),
                touchThrough = sp.getBoolean("touchThrough", false),
                showSparkline = sp.getBoolean("showSparkline", true),
                showNet = sp.getBoolean("showNet", true),
                showPower = sp.getBoolean("showPower", true),
                showTemp = sp.getBoolean("showTemp", true),
                showCpu = sp.getBoolean("showCpu", true),
                showGpu = sp.getBoolean("showGpu", true),
                showRam = sp.getBoolean("showRam", false),
                showClock = sp.getBoolean("showClock", false),
                orbMetricIndex = sp.getInt("orbMetricIndex", 0).coerceIn(0, 5),
                glassBlurEnabled = sp.getBoolean("glassBlurEnabled", true),
                glassBlurRadiusPx = sp.getInt("glassBlurRadiusPx", 48).coerceIn(0, 120),
                dockMetric = DockMetric.entries.getOrElse(sp.getInt("dockMetric", 0)) { DockMetric.POWER },
                dockCustomText = sp.getString("dockCustomText", "iLyk") ?: "iLyk"
            )
        }

        fun save(context: Context, cfg: OverlayConfig) {
            context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).edit()
                .putInt("style", cfg.style.ordinal)
                .putInt("theme", cfg.theme.ordinal)
                .putInt("strokeMode", cfg.strokeMode.ordinal)
                .putString("accentHex", cfg.accentHex)
                .putInt("widthDp", cfg.widthDp.coerceIn(132, 360))
                .putInt("heightDp", if (cfg.heightDp <= 0) 0 else cfg.heightDp.coerceIn(72, 360))
                .putInt("scalePct", cfg.scalePct.coerceIn(70, 150))
                .putInt("alphaPct", cfg.alphaPct.coerceIn(22, 100))
                .putInt("cornerRadiusDp", cfg.cornerRadiusDp.coerceIn(6, 28))
                .putInt("refreshMs", cfg.refreshMs.coerceIn(200, 5000))
                .putBoolean("autoEdgeHide", cfg.autoEdgeHide)
                .putBoolean("touchThrough", cfg.touchThrough)
                .putBoolean("showSparkline", cfg.showSparkline)
                .putBoolean("showNet", cfg.showNet)
                .putBoolean("showPower", cfg.showPower)
                .putBoolean("showTemp", cfg.showTemp)
                .putBoolean("showCpu", cfg.showCpu)
                .putBoolean("showGpu", cfg.showGpu)
                .putBoolean("showRam", cfg.showRam)
                .putBoolean("showClock", cfg.showClock)
                .putInt("orbMetricIndex", cfg.orbMetricIndex)
                .putBoolean("glassBlurEnabled", cfg.glassBlurEnabled)
                .putInt("glassBlurRadiusPx", cfg.glassBlurRadiusPx.coerceIn(0, 120))
                .putInt("dockMetric", cfg.dockMetric.ordinal)
                .putString("dockCustomText", cfg.dockCustomText.take(12))
                .apply()
        }
    }
}
