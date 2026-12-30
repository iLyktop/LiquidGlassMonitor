package com.ilyk.hardwaremonitor.ui

import android.content.Intent
import android.net.Uri
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import org.json.JSONArray
import org.json.JSONObject
import java.util.Locale

@Composable
fun OverviewScreen(
    diagJson: JSONObject?,
    overlayRunning: Boolean,
    hasOverlayPermission: Boolean,
    onToggleOverlay: () -> Unit,
    onGoOverlayTab: () -> Unit,
    listState: LazyListState = rememberLazyListState()
) {
    val context = LocalContext.current
    val summary = diagJson?.optJSONObject("summary")
    val cpu = diagJson?.optJSONObject("cpu")
    val mem = diagJson?.optJSONObject("memory")
    val bat = diagJson?.optJSONObject("battery")
    val gpuLive = diagJson?.optJSONObject("gpuLive")
    val buildObj = diagJson?.optJSONObject("build")

    LazyColumn(
        state = listState,
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 14.dp, bottom = 94.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        // Hero Device Card
        item {
            Surface(
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(22.dp),
                color = Color.Transparent,
                border = androidx.compose.foundation.BorderStroke(1.dp, GlassPalette.Cyan.copy(alpha = 0.45f))
            ) {
                Column(
                    modifier = Modifier
                        .background(
                            Brush.linearGradient(
                                listOf(Color(0xFF132645), Color(0xFF181D3A), Color(0xFF0E182B))
                            )
                        )
                        .padding(18.dp)
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = summary?.optString("model").orEmpty().ifBlank { "读取设备中..." },
                                color = GlassPalette.TextPrimary,
                                fontSize = 20.sp,
                                fontWeight = FontWeight.Bold
                            )
                            Spacer(Modifier.height(4.dp))
                            Text(
                                text = summary?.optString("soc").orEmpty().ifBlank { "SoC 检测中" },
                                color = GlassPalette.Cyan,
                                fontSize = 13.5.sp,
                                fontWeight = FontWeight.SemiBold
                            )
                        }
                        Surface(
                            shape = RoundedCornerShape(12.dp),
                            color = GlassPalette.Cyan.copy(alpha = 0.16f)
                        ) {
                            val avRaw = summary?.optString("androidVer").orEmpty().trim()
                            val avBadge = if (avRaw.startsWith("Android", ignoreCase = true)) avRaw else "Android $avRaw"
                            Text(
                                text = avBadge,
                                color = GlassPalette.Cyan,
                                fontSize = 11.5.sp,
                                fontWeight = FontWeight.Bold,
                                maxLines = 1,
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp)
                            )
                        }
                    }
                    Spacer(Modifier.height(10.dp))
                    val rom = summary?.optString("romName").orEmpty()
                    val topo = summary?.optString("cpuTopology").orEmpty()
                    val deepPct = buildObj?.optInt("deepSleepPct", 0) ?: 0
                    Text(
                        text = buildString {
                            if (rom.isNotBlank()) append("$rom  ·  ")
                            if (topo.isNotBlank()) append("$topo  ·  ")
                            append("深睡 $deepPct%")
                        },
                        color = GlassPalette.TextSecondary,
                        fontSize = 12.sp
                    )
                }
            }
        }

        // 1-Tap Floating Overlay Control Banner
        item {
            GlassCard(
                borderColor = if (overlayRunning) GlassPalette.Emerald.copy(alpha = 0.65f) else GlassPalette.CardBorder,
                contentPadding = 14.dp
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Column(modifier = Modifier.weight(1f)) {
                        Text(
                            text = if (overlayRunning) "液态玻璃悬浮窗运行中" else "实时悬浮窗监控",
                            color = if (overlayRunning) GlassPalette.Emerald else GlassPalette.TextPrimary,
                            fontSize = 14.5.sp,
                            fontWeight = FontWeight.Bold
                        )
                        Spacer(Modifier.height(2.dp))
                        Text(
                            text = when {
                                !hasOverlayPermission -> "需先授予「显示在其他应用上层」权限"
                                overlayRunning -> "支持点击切换形态、贴边自动隐藏与波形曲线"
                                else -> "一键开启桌面悬浮窗，可自由定制 4 种形态与描边"
                            },
                            color = GlassPalette.TextSecondary,
                            fontSize = 11.5.sp
                        )
                    }
                    Spacer(Modifier.width(8.dp))
                    FilledTonalButton(
                        onClick = onGoOverlayTab,
                        contentPadding = PaddingValues(horizontal = 10.dp, vertical = 6.dp),
                        shape = RoundedCornerShape(10.dp)
                    ) {
                        Text("定制", fontSize = 12.sp)
                    }
                    Spacer(Modifier.width(6.dp))
                    Button(
                        onClick = onToggleOverlay,
                        colors = ButtonDefaults.buttonColors(
                            containerColor = if (overlayRunning) GlassPalette.Rose else GlassPalette.Cyan,
                            contentColor = Color(0xFF06101D)
                        ),
                        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 6.dp),
                        shape = RoundedCornerShape(10.dp)
                    ) {
                        Text(
                            text = if (!hasOverlayPermission) "去授权" else if (overlayRunning) "关闭" else "开启",
                            fontSize = 12.5.sp,
                            fontWeight = FontWeight.Bold
                        )
                    }
                }
            }
        }

        // 4 Live Telemetry Ring Gauges
        item {
            val cpuPct = cpu?.optInt("usagePct", -1)?.takeIf { it >= 0 }
                ?: cpu?.optInt("freqLoadPct", 0) ?: 0
            val ramPct = mem?.optInt("usedPct", 0) ?: 0
            val ramUsed = mem?.optDouble("usedGB", 0.0) ?: 0.0
            val ramTotal = mem?.optDouble("totalGB", 0.0) ?: 0.0
            val batPct = bat?.optInt("levelPct", 0) ?: 0
            val tempC = if (bat != null && !bat.isNull("tempC")) bat.optDouble("tempC", 0.0) else 0.0
            val powerW = if (bat != null && !bat.isNull("powerW")) bat.optDouble("powerW", 0.0) else null
            val gLoad = gpuLive?.optInt("loadPct", -1) ?: -1
            val gMhz = gpuLive?.optInt("curMHz", -1) ?: -1

            GlassCard {
                SectionHeader("实时核心状态", GlassPalette.Cyan)
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    RingGauge(
                        progress = cpuPct / 100f,
                        color = GlassPalette.Cyan,
                        centerText = "$cpuPct%",
                        subText = "CPU",
                        modifier = Modifier.weight(1f)
                    )
                    RingGauge(
                        progress = ramPct / 100f,
                        color = GlassPalette.Emerald,
                        centerText = "$ramPct%",
                        subText = String.format(Locale.US, "%.1f/%.0fG", ramUsed, ramTotal),
                        modifier = Modifier.weight(1f)
                    )
                    RingGauge(
                        progress = batPct / 100f,
                        color = GlassPalette.Amber,
                        centerText = "$batPct%",
                        subText = if (powerW != null) String.format(Locale.US, "%.1fW", powerW) else "电量",
                        modifier = Modifier.weight(1f)
                    )
                    RingGauge(
                        progress = if (tempC > 0) ((tempC - 20.0) / 35.0).toFloat() else (if (gLoad >= 0) gLoad / 100f else 0.25f),
                        color = if (tempC > 42.0) GlassPalette.Rose else GlassPalette.Violet,
                        centerText = if (tempC > 0) String.format(Locale.US, "%.1f°", tempC) else if (gMhz > 0) "${gMhz}M" else "--",
                        subText = if (tempC > 0) "温度" else "GPU",
                        modifier = Modifier.weight(1f)
                    )
                }
            }
        }

        // Per-Core Live CPU Clock Visualizer
        item {
            val perCore: JSONArray? = cpu?.optJSONArray("perCoreFreqs")
            GlassCard {
                val peakMhz = cpu?.optInt("peakLiveMHz", 0) ?: 0
                SectionHeader(
                    title = "CPU 各核心实时频率",
                    accent = GlassPalette.Violet,
                    trailing = {
                        if (peakMhz > 0) {
                            Text(
                                text = "峰值 ${peakMhz} MHz",
                                color = GlassPalette.Violet,
                                fontSize = 12.sp,
                                fontFamily = FontFamily.Monospace,
                                fontWeight = FontWeight.Bold
                            )
                        }
                    }
                )
                if (perCore == null || perCore.length() == 0) {
                    Text("正在读取核心频率...", color = GlassPalette.TextSecondary, fontSize = 12.sp)
                } else {
                    for (i in 0 until perCore.length()) {
                        val c = perCore.optJSONObject(i) ?: continue
                        val idx = c.optInt("core", i)
                        val arch = c.optString("arch", "ARM Core")
                        val cur = if (!c.isNull("curMHz")) c.optInt("curMHz", 0) else 0
                        val max = if (!c.isNull("maxMHz")) c.optInt("maxMHz", 2400) else 2400
                        val ratio = if (max > 0) (cur.toFloat() / max.toFloat()).coerceIn(0.04f, 1f) else 0.1f
                        val barColor = when {
                            max >= 3000 -> GlassPalette.Rose
                            max >= 2400 -> GlassPalette.Violet
                            else -> GlassPalette.Cyan
                        }
                        Column(modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp)) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                Text(
                                    text = "CPU $idx  ·  $arch",
                                    color = GlassPalette.TextPrimary,
                                    fontSize = 12.sp,
                                    fontWeight = FontWeight.Medium,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                    modifier = Modifier.weight(1f)
                                )
                                Spacer(Modifier.width(8.dp))
                                Text(
                                    text = if (cur > 0) "$cur / $max MHz" else "休眠 / $max MHz",
                                    color = barColor,
                                    fontSize = 11.5.sp,
                                    fontFamily = FontFamily.Monospace,
                                    fontWeight = FontWeight.SemiBold,
                                    maxLines = 1,
                                    softWrap = false
                                )
                            }
                            Spacer(Modifier.height(4.dp))
                            Box(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .height(5.dp)
                                    .clip(RoundedCornerShape(3.dp))
                                    .background(Color(0x1FFFFFFF))
                            ) {
                                Box(
                                    modifier = Modifier
                                        .fillMaxWidth(ratio)
                                        .fillMaxHeight()
                                        .clip(RoundedCornerShape(3.dp))
                                        .background(barColor)
                                )
                            }
                        }
                    }
                }
            }
        }

        // Author Links Card (www.iLyk.top + GitHub)
        item {
            GlassCard(modifier = Modifier.fillMaxWidth()) {
                Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Text(
                        text = "关于与链接",
                        color = GlassPalette.TextSecondary,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        Surface(
                            modifier = Modifier
                                .weight(1f)
                                .clip(RoundedCornerShape(12.dp))
                                .clickable {
                                    runCatching {
                                        context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("https://www.iLyk.top")))
                                    }
                                },
                            color = GlassPalette.Cyan.copy(alpha = 0.14f),
                            shape = RoundedCornerShape(12.dp)
                        ) {
                            Column(
                                modifier = Modifier.padding(vertical = 11.dp, horizontal = 12.dp),
                                horizontalAlignment = Alignment.CenterHorizontally
                            ) {
                                Text("个人网站", color = GlassPalette.TextSecondary, fontSize = 11.sp)
                                Spacer(Modifier.height(2.dp))
                                Text("www.iLyk.top", color = GlassPalette.Cyan, fontSize = 13.sp, fontWeight = FontWeight.Bold)
                            }
                        }
                        Surface(
                            modifier = Modifier
                                .weight(1f)
                                .clip(RoundedCornerShape(12.dp))
                                .clickable {
                                    runCatching {
                                        context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("https://github.com/iLyktop/LiquidGlassMonitor")))
                                    }
                                },
                            color = Color(0x18FFFFFF),
                            shape = RoundedCornerShape(12.dp)
                        ) {
                            Column(
                                modifier = Modifier.padding(vertical = 11.dp, horizontal = 12.dp),
                                horizontalAlignment = Alignment.CenterHorizontally
                            ) {
                                Text("GitHub 仓库", color = GlassPalette.TextSecondary, fontSize = 11.sp)
                                Spacer(Modifier.height(2.dp))
                                Text("iLyktop", color = GlassPalette.TextPrimary, fontSize = 13.sp, fontWeight = FontWeight.Bold)
                            }
                        }
                    }
                }
            }
        }
    }
}
