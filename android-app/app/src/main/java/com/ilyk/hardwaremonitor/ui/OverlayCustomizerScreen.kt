package com.ilyk.hardwaremonitor.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.ilyk.hardwaremonitor.DockMetric
import com.ilyk.hardwaremonitor.OverlayConfig
import com.ilyk.hardwaremonitor.OverlayStyle
import com.ilyk.hardwaremonitor.OverlayTheme
import com.ilyk.hardwaremonitor.TextStrokeMode
import kotlin.math.roundToInt

@Composable
fun OverlayCustomizerScreen(
    config: OverlayConfig,
    overlayRunning: Boolean,
    hasOverlayPermission: Boolean,
    onConfigChange: (OverlayConfig) -> Unit,
    onToggleOverlay: () -> Unit
) {
    val accent = parseComposeColor(config.accentHex)

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 14.dp, bottom = 94.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        // Live WYSIWYG Preview Stage
        item {
            Surface(
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(22.dp),
                color = Color.Transparent,
                border = BorderStroke(1.dp, GlassPalette.CardBorder)
            ) {
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(176.dp)
                        .background(
                            Brush.linearGradient(
                                listOf(Color(0xFF0F294A), Color(0xFF2B1C4E), Color(0xFF0E3845))
                            )
                        )
                        .padding(16.dp),
                    contentAlignment = Alignment.Center
                ) {
                    Text(
                        text = "实时预览 · 所见即所得",
                        color = Color(0x88FFFFFF),
                        fontSize = 11.sp,
                        modifier = Modifier.align(Alignment.TopStart)
                    )
                    OverlayPreviewMock(config, accent)
                }
            }
        }

        // Master Switch Card
        item {
            GlassCard(
                borderColor = if (overlayRunning) GlassPalette.Emerald.copy(alpha = 0.6f) else GlassPalette.CardBorder
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Column(modifier = Modifier.weight(1f)) {
                        Text(
                            text = if (overlayRunning) "悬浮窗正在运行" else "启动自定义悬浮窗",
                            color = GlassPalette.TextPrimary,
                            fontSize = 15.sp,
                            fontWeight = FontWeight.Bold
                        )
                        Text(
                            text = if (!hasOverlayPermission) "点击右侧按钮跳转授予悬浮窗权限" else "单击悬浮窗可唤出快捷栏，拖到边缘自动隐藏",
                            color = GlassPalette.TextSecondary,
                            fontSize = 11.5.sp
                        )
                    }
                    Spacer(Modifier.width(10.dp))
                    Button(
                        onClick = onToggleOverlay,
                        colors = ButtonDefaults.buttonColors(
                            containerColor = if (overlayRunning) GlassPalette.Rose else accent,
                            contentColor = Color(0xFF06101D)
                        ),
                        shape = RoundedCornerShape(12.dp)
                    ) {
                        Text(
                            text = if (!hasOverlayPermission) "授予权限" else if (overlayRunning) "关闭悬浮窗" else "立即开启",
                            fontWeight = FontWeight.Bold,
                            fontSize = 13.sp
                        )
                    }
                }
            }
        }

        // 4 Trendy Overlay Shapes
        item {
            GlassCard {
                SectionHeader("悬浮窗形态（4 种新潮样式）", accent)
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    val styles = OverlayStyle.entries
                    for (row in 0 until 2) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            for (col in 0 until 2) {
                                val st = styles[row * 2 + col]
                                val selected = config.style == st
                                Surface(
                                    modifier = Modifier
                                        .weight(1f)
                                        .clickable { onConfigChange(config.copy(style = st)) },
                                    shape = RoundedCornerShape(14.dp),
                                    color = if (selected) accent.copy(alpha = 0.18f) else Color(0xFF0D1526),
                                    border = BorderStroke(if (selected) 1.5.dp else 1.dp, if (selected) accent else GlassPalette.CardBorder)
                                ) {
                                    Column(modifier = Modifier.padding(12.dp)) {
                                        Text(
                                            text = st.title,
                                            color = if (selected) Color.White else GlassPalette.TextPrimary,
                                            fontSize = 13.sp,
                                            fontWeight = FontWeight.Bold
                                        )
                                        Spacer(Modifier.height(2.dp))
                                        Text(
                                            text = st.subtitle,
                                            color = GlassPalette.TextSecondary,
                                            fontSize = 10.5.sp
                                        )
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Themes, Accent Color & Text Stroke
        item {
            GlassCard {
                SectionHeader("质感主题 · 强调色 · 文字描边", GlassPalette.Violet)
                Row(
                    modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    OverlayTheme.entries.forEach { t ->
                        FilterChip(
                            selected = config.theme == t,
                            onClick = { onConfigChange(config.copy(theme = t)) },
                            label = { Text(t.title, fontSize = 12.sp) }
                        )
                    }
                }

                Spacer(Modifier.height(10.dp))
                Text("强调色（边框 / 波形 / 胶囊指示条）", color = GlassPalette.TextSecondary, fontSize = 12.sp)
                Spacer(Modifier.height(8.dp))
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    OverlayConfig.PRESET_ACCENTS.forEach { hex ->
                        val c = parseComposeColor(hex)
                        val sel = config.accentHex.equals(hex, ignoreCase = true)
                        Box(
                            modifier = Modifier
                                .size(30.dp)
                                .clip(CircleShape)
                                .background(c)
                                .border(if (sel) 2.5.dp else 1.dp, if (sel) Color.White else Color(0x55FFFFFF), CircleShape)
                                .clickable { onConfigChange(config.copy(accentHex = hex)) }
                        )
                    }
                }

                Spacer(Modifier.height(12.dp))
                Text("文字描边模式（白字包黑边 / 黑字包白边）", color = GlassPalette.TextSecondary, fontSize = 12.sp)
                Spacer(Modifier.height(6.dp))
                Row(
                    modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    TextStrokeMode.entries.forEach { sm ->
                        FilterChip(
                            selected = config.strokeMode == sm,
                            onClick = { onConfigChange(config.copy(strokeMode = sm)) },
                            label = { Text(sm.title, fontSize = 12.sp) }
                        )
                    }
                }
            }
        }

        // Custom Metrics Selection
        item {
            GlassCard {
                SectionHeader("自定义显示指标（随时增减）", GlassPalette.Emerald)
                MetricSwitchRow("实时上下行网速 (KB/s · MB/s)", config.showNet) { onConfigChange(config.copy(showNet = it)) }
                MetricSwitchRow("电池直读功耗 / 电流 (W · mA)", config.showPower) { onConfigChange(config.copy(showPower = it)) }
                MetricSwitchRow("电池温度与电量 (℃ · %)", config.showTemp) { onConfigChange(config.copy(showTemp = it)) }
                MetricSwitchRow("CPU 实时峰值主频 (MHz)", config.showCpu) { onConfigChange(config.copy(showCpu = it)) }
                MetricSwitchRow("GPU 实时主频与负载", config.showGpu) { onConfigChange(config.copy(showGpu = it)) }
                MetricSwitchRow("运行内存占用 (GB · %)", config.showRam) { onConfigChange(config.copy(showRam = it)) }
                MetricSwitchRow("实时悬浮时钟 (HH:mm:ss)", config.showClock) { onConfigChange(config.copy(showClock = it)) }
                MetricSwitchRow("卡片底部实时波形曲线", config.showSparkline) { onConfigChange(config.copy(showSparkline = it)) }
            }
        }

        // Sliders & Behavior
        item {
            GlassCard {
                SectionHeader("尺寸 · 透明度 · 交互行为", GlassPalette.Amber)

                LabeledSlider("背景不透明度", "${config.alphaPct}%", config.alphaPct.toFloat(), 22f..100f, accent) {
                    onConfigChange(config.copy(alphaPct = it.roundToInt()))
                }
                LabeledSlider("字体与元素缩放", "${config.scalePct}%", config.scalePct.toFloat(), 70f..150f, accent) {
                    onConfigChange(config.copy(scalePct = it.roundToInt()))
                }
                LabeledSlider("圆角柔和度", "${config.cornerRadiusDp} dp", config.cornerRadiusDp.toFloat(), 6f..28f, accent) {
                    onConfigChange(config.copy(cornerRadiusDp = it.roundToInt()))
                }

                Spacer(Modifier.height(6.dp))
                MetricSwitchRow("液态玻璃实时模糊（Android 12+ 测试）", config.glassBlurEnabled) {
                    onConfigChange(config.copy(glassBlurEnabled = it))
                }
                if (config.glassBlurEnabled) {
                    LabeledSlider("玻璃实时模糊半径", "${config.glassBlurRadiusPx} px", config.glassBlurRadiusPx.toFloat(), 0f..120f, accent) {
                        onConfigChange(config.copy(glassBlurRadiusPx = it.roundToInt()))
                    }
                    Text(
                        "注：无需录屏权限，使用系统 SurfaceFlinger 实时模糊 + 液态高光边缘与果冻回弹（具体模糊效果取决于手机系统/ROM 是否开启窗口跨层模糊）",
                        color = GlassPalette.TextMuted,
                        fontSize = 10.5.sp,
                        lineHeight = 14.sp
                    )
                }

                Spacer(Modifier.height(6.dp))
                val hzText = String.format(java.util.Locale.US, "%.1f Hz", 1000f / config.refreshMs.coerceAtLeast(100))
                LabeledSlider(
                    title = "数据采样频率（悬浮窗 & 主界面）",
                    valueText = "${config.refreshMs} ms · $hzText",
                    value = config.refreshMs.toFloat().coerceIn(200f, 5000f),
                    range = 200f..5000f,
                    accent = accent
                ) { raw ->
                    val snapped = ((raw / 50f).roundToInt() * 50).coerceIn(200, 5000)
                    onConfigChange(config.copy(refreshMs = snapped))
                }
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    listOf(
                        200 to "极速 0.2s",
                        500 to "流畅 0.5s",
                        1000 to "标准 1s",
                        2000 to "省电 2s",
                        5000 to "超省电 5s"
                    ).forEach { (ms, label) ->
                        FilterChip(
                            selected = config.refreshMs == ms,
                            onClick = { onConfigChange(config.copy(refreshMs = ms)) },
                            label = { Text(label, fontSize = 12.sp) }
                        )
                    }
                }
                Text(
                    "注：频率越高数据越实时，耗电与 CPU 占用会略增；推荐日常使用 500–1000 ms。",
                    color = GlassPalette.TextMuted,
                    fontSize = 10.5.sp,
                    lineHeight = 14.sp
                )

                Spacer(Modifier.height(8.dp))
                MetricSwitchRow("拖到屏幕左右边缘自动贴边隐藏", config.autoEdgeHide) {
                    onConfigChange(config.copy(autoEdgeHide = it))
                }
                if (config.autoEdgeHide) {
                    Spacer(Modifier.height(6.dp))
                    Text("缩到侧边时显示的内容", color = GlassPalette.TextSecondary, fontSize = 12.sp)
                    Spacer(Modifier.height(6.dp))
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        DockMetric.entries.forEach { dm ->
                            FilterChip(
                                selected = config.dockMetric == dm,
                                onClick = { onConfigChange(config.copy(dockMetric = dm)) },
                                label = { Text(dm.title, fontSize = 12.sp) }
                            )
                        }
                    }
                    if (config.dockMetric == DockMetric.CUSTOM) {
                        Spacer(Modifier.height(6.dp))
                        OutlinedTextField(
                            value = config.dockCustomText,
                            onValueChange = { onConfigChange(config.copy(dockCustomText = it.take(12))) },
                            label = { Text("自定义侧边文字（最多12字）", fontSize = 12.sp) },
                            singleLine = true,
                            modifier = Modifier.fillMaxWidth()
                        )
                    }
                }
                MetricSwitchRow("防误触穿透模式（游戏推荐，通知栏可解锁）", config.touchThrough) {
                    onConfigChange(config.copy(touchThrough = it))
                }
            }
        }
    }
}

@Composable
private fun OverlayPreviewMock(config: OverlayConfig, accent: Color) {
    val isLight = config.theme == OverlayTheme.FROSTED_LIGHT
    val alpha = (config.alphaPct / 100f).coerceIn(0.32f, 0.98f)
    val bgColor = when (config.theme) {
        OverlayTheme.LIQUID_DARK -> Color(0xFF101A2F).copy(alpha = alpha)
        OverlayTheme.FROSTED_LIGHT -> Color(0xFFF1F6FF).copy(alpha = alpha)
        OverlayTheme.OBSIDIAN -> Color(0xFF06080E).copy(alpha = alpha)
        OverlayTheme.CYBER_NEON -> Color(0xFF120E28).copy(alpha = alpha)
        OverlayTheme.EMERALD -> Color(0xFF091B19).copy(alpha = alpha)
    }
    val textColor = when (config.strokeMode) {
        TextStrokeMode.WHITE_BLACK_STROKE -> Color.White
        TextStrokeMode.BLACK_WHITE_STROKE -> Color(0xFF0B1120)
        else -> if (isLight) Color(0xFF0F172A) else Color.White
    }
    val subColor = textColor.copy(alpha = 0.72f)
    val border = if (config.theme == OverlayTheme.CYBER_NEON) accent else accent.copy(alpha = 0.65f)

    when (config.style) {
        OverlayStyle.MINI_ORB -> {
            Surface(
                modifier = Modifier.size(92.dp),
                shape = CircleShape,
                color = bgColor,
                border = BorderStroke(1.3.dp, border)
            ) {
                Column(
                    modifier = Modifier.fillMaxSize(),
                    verticalArrangement = Arrangement.Center,
                    horizontalAlignment = Alignment.CenterHorizontally
                ) {
                    Text("功耗", color = accent, fontSize = 10.sp, fontWeight = FontWeight.Bold)
                    Text("-4.2W", color = textColor, fontSize = 17.sp, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
                    Text("36.5℃", color = subColor, fontSize = 10.sp, fontFamily = FontFamily.Monospace)
                }
            }
        }
        OverlayStyle.NEON_PILL -> {
            Surface(
                shape = RoundedCornerShape(28.dp),
                color = bgColor,
                border = BorderStroke(1.2.dp, border)
            ) {
                Row(
                    modifier = Modifier.padding(horizontal = 14.dp, vertical = 9.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    if (config.showNet) Text("● ↓2.4M", color = textColor, fontSize = 11.5.sp, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
                    if (config.showPower) Text("● -4.2W", color = textColor, fontSize = 11.5.sp, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
                    if (config.showTemp) Text("● 36℃", color = textColor, fontSize = 11.5.sp, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
                }
            }
        }
        else -> {
            Surface(
                modifier = Modifier.width(216.dp),
                shape = RoundedCornerShape(config.cornerRadiusDp.dp),
                color = bgColor,
                border = BorderStroke(1.2.dp, border)
            ) {
                Column(modifier = Modifier.padding(horizontal = 12.dp, vertical = 10.dp), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                    if (config.showNet) PreviewRow("网速", "↓2.4M  ↑310K", Color(0xFF34D399), textColor, subColor)
                    if (config.showPower) PreviewRow("功耗", "-4.2W -1080mA", Color(0xFFFBBF24), textColor, subColor)
                    if (config.showTemp) PreviewRow("温电", "36.5℃ · 82%", accent, textColor, subColor)
                    if (config.showCpu) PreviewRow("CPU", "2803 MHz", Color(0xFF60A5FA), textColor, subColor)
                }
            }
        }
    }
}

@Composable
private fun PreviewRow(label: String, value: String, dot: Color, textColor: Color, subColor: Color) {
    Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Box(modifier = Modifier.size(6.dp).clip(CircleShape).background(dot))
        Spacer(Modifier.width(6.dp))
        Text(label, color = subColor, fontSize = 10.5.sp, modifier = Modifier.weight(0.32f))
        Text(value, color = textColor, fontSize = 11.sp, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
    }
}

@Composable
private fun MetricSwitchRow(label: String, checked: Boolean, onCheckedChange: (Boolean) -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth().padding(vertical = 2.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(label, color = GlassPalette.TextPrimary, fontSize = 13.sp, modifier = Modifier.weight(1f))
        Switch(checked = checked, onCheckedChange = onCheckedChange)
    }
}

@Composable
private fun LabeledSlider(
    title: String,
    valueText: String,
    value: Float,
    range: ClosedFloatingPointRange<Float>,
    accent: Color,
    onValueChange: (Float) -> Unit
) {
    Column(modifier = Modifier.fillMaxWidth().padding(vertical = 2.dp)) {
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text(title, color = GlassPalette.TextPrimary, fontSize = 12.5.sp)
            Text(valueText, color = accent, fontSize = 12.5.sp, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold)
        }
        Slider(
            value = value.coerceIn(range.start, range.endInclusive),
            onValueChange = onValueChange,
            valueRange = range,
            colors = SliderDefaults.colors(thumbColor = Color.White, activeTrackColor = accent)
        )
    }
}

private fun parseComposeColor(hex: String): Color = try {
    Color(android.graphics.Color.parseColor(hex))
} catch (_: Exception) {
    GlassPalette.Cyan
}
