package com.ilyk.hardwaremonitor.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import org.json.JSONArray
import org.json.JSONObject
import java.util.Locale

@Composable
fun HardwareScreen(
    diagJson: JSONObject?,
    onRefresh: () -> Unit,
    onCopyReport: () -> Unit,
    listState: LazyListState = rememberLazyListState()
) {
    val categories = listOf("全部", "CPU / SoC", "GPU / 屏幕", "内存 / 存储", "电池 / 温控", "相机 / 连接", "系统详情")
    var selectedCat by remember { mutableIntStateOf(0) }

    Column(modifier = Modifier.fillMaxSize()) {
        // Top Action & Filter Strip
        Row(
            modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                text = "硬件设备大全",
                color = GlassPalette.TextPrimary,
                fontSize = 18.sp,
                fontWeight = FontWeight.Bold,
                modifier = Modifier.weight(1f)
            )
            FilledTonalButton(
                onClick = onRefresh,
                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 4.dp),
                shape = RoundedCornerShape(10.dp)
            ) { Text("刷新", fontSize = 12.sp) }
            Spacer(Modifier.width(8.dp))
            Button(
                onClick = onCopyReport,
                colors = ButtonDefaults.buttonColors(containerColor = GlassPalette.Cyan, contentColor = Color(0xFF06101D)),
                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 4.dp),
                shape = RoundedCornerShape(10.dp)
            ) { Text("复制配置", fontSize = 12.sp, fontWeight = FontWeight.Bold) }
        }

        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState())
                .padding(horizontal = 16.dp, vertical = 2.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            categories.forEachIndexed { idx, name ->
                FilterChip(
                    selected = selectedCat == idx,
                    onClick = { selectedCat = idx },
                    label = { Text(name, fontSize = 12.sp) }
                )
            }
        }

        if (diagJson == null) {
            Box(modifier = Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                CircularProgressIndicator(color = GlassPalette.Cyan)
            }
            return
        }

        val summary = diagJson.optJSONObject("summary")
        val cpu = diagJson.optJSONObject("cpu")
        val graphics = diagJson.optJSONObject("graphics")
        val gpuLive = diagJson.optJSONObject("gpuLive")
        val display = diagJson.optJSONObject("display")
        val mem = diagJson.optJSONObject("memory")
        val storage = diagJson.optJSONObject("storage")
        val bat = diagJson.optJSONObject("battery")
        val thermals = diagJson.optJSONArray("thermalZones")
        val cameras = diagJson.optJSONArray("cameras")
        val conn = diagJson.optJSONObject("connectivity")
        val build = diagJson.optJSONObject("build")

        LazyColumn(
            state = listState,
            modifier = Modifier.fillMaxSize(),
            contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 10.dp, bottom = 94.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            // 1. CPU & SoC
            if (selectedCat == 0 || selectedCat == 1) {
                item {
                    GlassCard {
                        SectionHeader("处理器与 SoC 架构", GlassPalette.Cyan)
                        KeyValueRow("SoC 芯片", summary?.optString("soc").orEmpty())
                        KeyValueRow("芯片代号 / 平台", listOfNotNull(summary?.optString("rawSoc"), cpu?.optString("platform")).filter { it.isNotBlank() }.distinct().joinToString(" / "))
                        KeyValueRow("微架构拓扑", cpu?.optString("coreModels").orEmpty())
                        KeyValueRow("核心集群", cpu?.optString("topology").orEmpty())
                        KeyValueRow("指令集 ABI", joinJsonArray(cpu?.optJSONArray("abis"), ", "))
                        KeyValueRow("硬件加速特性", joinJsonArray(cpu?.optJSONArray("isaFeatures"), " · "), GlassPalette.Cyan)
                        KeyValueRow("调频驱动", cpu?.optString("scalingDriver").orEmpty())
                        KeyValueRow("系统负载 (1/5/15m)", cpu?.optString("loadAvg").orEmpty())
                        KeyValueRow("内核版本", cpu?.optString("kernel").orEmpty())

                        val caches = cpu?.optJSONArray("caches")
                        if (caches != null && caches.length() > 0) {
                            Spacer(Modifier.height(6.dp))
                            val cacheText = buildString {
                                for (i in 0 until caches.length()) {
                                    val c = caches.optJSONObject(i) ?: continue
                                    if (i > 0) append("  |  ")
                                    append("${c.optString("level")}(${c.optString("type")}): ${c.optString("size")}")
                                }
                            }
                            KeyValueRow("CPU 缓存", cacheText)
                        }
                    }
                }
            }

            // 2. GPU & Display
            if (selectedCat == 0 || selectedCat == 2) {
                item {
                    GlassCard {
                        SectionHeader("图形 GPU 与多媒体", GlassPalette.Violet)
                        KeyValueRow("GPU 型号", graphics?.optString("gpuRenderer").orEmpty().ifBlank { gpuLive?.optString("model").orEmpty() })
                        KeyValueRow("GPU 厂商 / OpenGL", listOfNotNull(graphics?.optString("gpuVendor"), graphics?.optString("glesVersion")).filter { it.isNotBlank() }.joinToString(" · "))
                        val gCur = gpuLive?.optInt("curMHz", -1) ?: -1
                        val gMax = gpuLive?.optInt("maxMHz", -1) ?: -1
                        val gLoad = gpuLive?.optInt("loadPct", -1) ?: -1
                        if (gCur > 0 || gMax > 0) {
                            KeyValueRow("GPU 实时主频", "${if (gCur > 0) "${gCur} MHz" else "--"} / 峰值 ${if (gMax > 0) "${gMax} MHz" else "--"}", GlassPalette.Violet)
                        }
                        if (gLoad >= 0) KeyValueRow("GPU 实时负载", "$gLoad%")
                        KeyValueRow("Vulkan 支持", graphics?.optString("vulkanVersion").orEmpty())
                        KeyValueRow("Widevine DRM", graphics?.optString("widevineLevel").orEmpty())
                        val hwCodecs = graphics?.optJSONArray("hwVideoCodecs")
                        if (hwCodecs != null && hwCodecs.length() > 0) {
                            KeyValueRow("硬件编解码", joinJsonArray(hwCodecs, " · "))
                        }
                    }
                }
                item {
                    GlassCard {
                        SectionHeader("屏幕与显示参数", GlassPalette.Cyan)
                        val pw = display?.optInt("physWidth", 0) ?: 0
                        val ph = display?.optInt("physHeight", 0) ?: 0
                        val hz = display?.optInt("refreshHz", 60) ?: 60
                        KeyValueRow("物理分辨率", "${pw} × ${ph}  @${hz}Hz")
                        KeyValueRow("尺寸与像素密度", "${display?.optDouble("sizeInches", 0.0)} 英寸 · ${display?.optInt("ppi", 0)} PPI · ${display?.optInt("densityDpi", 0)} dpi")
                        KeyValueRow("屏幕比例", display?.optString("aspectRatio").orEmpty())
                        KeyValueRow("支持刷新率", joinJsonArray(display?.optJSONArray("supportedHz"), "Hz / ") + if ((display?.optJSONArray("supportedHz")?.length() ?: 0) > 0) "Hz" else "")
                        KeyValueRow("HDR 能力", joinJsonArray(display?.optJSONArray("hdrTypes"), " · ").ifBlank { "SDR" })
                        val maxNits = display?.optInt("hdrMaxNits", 0) ?: 0
                        if (maxNits > 0) KeyValueRow("HDR 峰值亮度", "$maxNits nits")
                        KeyValueRow("广色域支持", if (display?.optBoolean("wideColorGamut") == true) "支持 (DCI-P3 / Wide Color)" else "标准 sRGB")
                    }
                }
            }

            // 3. Memory & Storage
            if (selectedCat == 0 || selectedCat == 3) {
                item {
                    GlassCard {
                        SectionHeader("运行内存与 ZRAM", GlassPalette.Emerald)
                        val tot = mem?.optDouble("totalGB", 0.0) ?: 0.0
                        val used = mem?.optDouble("usedGB", 0.0) ?: 0.0
                        val avail = mem?.optDouble("availGB", 0.0) ?: 0.0
                        val pct = mem?.optInt("usedPct", 0) ?: 0
                        KeyValueRow("物理内存", String.format(Locale.US, "已用 %.2f GB / 总计 %.2f GB (%d%%)", used, tot, pct), GlassPalette.Emerald)
                        ProgressBarSlim(pct / 100f, GlassPalette.Emerald)
                        Spacer(Modifier.height(6.dp))
                        KeyValueRow("当前可用", String.format(Locale.US, "%.2f GB", avail))
                        KeyValueRow("缓存 / Buffers", "${mem?.optInt("cachedMB", 0)} MB / ${mem?.optInt("buffersMB", 0)} MB")
                        KeyValueRow("Swap / ZRAM", "${mem?.optInt("swapUsedMB", 0)} MB / ${mem?.optInt("swapTotalMB", 0)} MB")
                        KeyValueRow("应用堆上限", "${mem?.optInt("memoryClassMB", 0)} MB (大堆 ${mem?.optInt("largeMemoryClassMB", 0)} MB)")
                    }
                }
                item {
                    GlassCard {
                        SectionHeader("机身存储", GlassPalette.Amber)
                        val internal = storage?.optJSONObject("internal")
                        if (internal != null) {
                            val t = internal.optDouble("totalGB", 0.0)
                            val u = internal.optDouble("usedGB", 0.0)
                            val f = internal.optDouble("freeGB", 0.0)
                            val pct = internal.optInt("usedPct", 0)
                            KeyValueRow("内部存储", String.format(Locale.US, "已用 %.1f GB / %.1f GB (剩 %.1f GB)", u, t, f))
                            ProgressBarSlim(pct / 100f, if (pct > 88) GlassPalette.Rose else GlassPalette.Amber)
                        }
                        val ufs = storage?.optString("flashType").orEmpty()
                        if (ufs.isNotBlank()) KeyValueRow("闪存规格", ufs, GlassPalette.Amber)
                        val model = storage?.optString("blockModel").orEmpty()
                        if (model.isNotBlank()) KeyValueRow("闪存型号", model)
                    }
                }
            }

            // 4. Battery & Thermal
            if (selectedCat == 0 || selectedCat == 4) {
                item {
                    GlassCard {
                        SectionHeader("电池与直读功耗", GlassPalette.Amber)
                        val pct = bat?.optInt("levelPct", -1) ?: -1
                        val temp = if (bat != null && !bat.isNull("tempC")) String.format(Locale.US, "%.1f ℃", bat.optDouble("tempC")) else "--"
                        val volt = bat?.optInt("voltageMv", 0) ?: 0
                        val cur = if (bat != null && !bat.isNull("currentMa")) "${bat.optInt("currentMa")} mA" else "--"
                        val pw = if (bat != null && !bat.isNull("powerW")) String.format(Locale.US, "%.2f W", bat.optDouble("powerW")) else "--"
                        KeyValueRow("电量与状态", "$pct%  ·  ${bat?.optString("status").orEmpty()} (${bat?.optString("plugged").orEmpty()})")
                        KeyValueRow("实时功率 / 电流", "$pw  ·  $cur", GlassPalette.Amber)
                        KeyValueRow("电压 / 温度", String.format(Locale.US, "%.3f V  ·  %s", volt / 1000.0, temp))
                        val design = if (bat != null && !bat.isNull("designMah")) "${bat.optInt("designMah")} mAh" else "--"
                        val est = if (bat != null && !bat.isNull("estFullMah")) "${bat.optInt("estFullMah")} mAh" else "--"
                        KeyValueRow("设计 / 估算容量", "$design / $est")
                        KeyValueRow("健康度 / 材质", "${bat?.optString("health").orEmpty()} · ${bat?.optString("technology").orEmpty()}")
                        KeyValueRow("热状态 / 读取通道", "${bat?.optString("thermalStatus").orEmpty()} · ${bat?.optString("readChannel").orEmpty()}")
                    }
                }
                if (thermals != null && thermals.length() > 0) {
                    item {
                        GlassCard {
                            SectionHeader("温度传感器 (${thermals.length()})", GlassPalette.Rose)
                            val maxShown = minOf(thermals.length(), 14)
                            for (i in 0 until maxShown) {
                                val z = thermals.optJSONObject(i) ?: continue
                                val tc = z.optDouble("tempC", 0.0)
                                val col = when {
                                    tc >= 55.0 -> GlassPalette.Rose
                                    tc >= 42.0 -> GlassPalette.Amber
                                    else -> GlassPalette.Emerald
                                }
                                KeyValueRow(z.optString("type", "zone$i"), String.format(Locale.US, "%.1f ℃", tc), col)
                            }
                        }
                    }
                }
            }

            // 5. Cameras & Connectivity
            if (selectedCat == 0 || selectedCat == 5) {
                if (cameras != null && cameras.length() > 0) {
                    item {
                        GlassCard {
                            SectionHeader("相机模组 (${cameras.length()})", GlassPalette.Violet)
                            for (i in 0 until cameras.length()) {
                                val c = cameras.optJSONObject(i) ?: continue
                                val facing = c.optString("facing", "镜头")
                                val mp = c.optString("megapixels", "")
                                val ap = c.optString("aperture", "")
                                val fl = c.optString("focalLength", "")
                                val info = listOf(mp, ap, fl, c.optString("maxResolution")).filter { it.isNotBlank() }.joinToString(" · ")
                                KeyValueRow("$facing #${c.optString("id")}", info)
                            }
                        }
                    }
                }
                if (conn != null) {
                    item {
                        GlassCard {
                            SectionHeader("网络与无线连接", GlassPalette.Cyan)
                            KeyValueRow("网络类型", conn.optString("activeType").orEmpty())
                            KeyValueRow("局域网 IPv4", conn.optString("ipv4").orEmpty())
                            KeyValueRow("蓝牙 / NFC / 5G", buildString {
                                append(if (conn.optBoolean("hasBluetooth")) "蓝牙✓" else "蓝牙✕")
                                append(" · ")
                                append(if (conn.optBoolean("hasNfc")) "NFC✓" else "NFC✕")
                                if (conn.has("wifiStandard")) append(" · ${conn.optString("wifiStandard")}")
                            })
                        }
                    }
                }
            }

            // 6. System & Build Details
            if (selectedCat == 0 || selectedCat == 6) {
                item {
                    GlassCard {
                        SectionHeader("系统固件与安全状态", GlassPalette.Emerald)
                        KeyValueRow("品牌 / 制造商", "${build?.optString("brand")} / ${build?.optString("manufacturer")}")
                        KeyValueRow("营销型号 / 内部代号", "${build?.optString("marketName")} (${build?.optString("model")} / ${build?.optString("device")})")
                        KeyValueRow("Android / API", "Android ${build?.optString("androidRelease")} (API ${build?.optInt("sdkInt")})")
                        KeyValueRow("系统 ROM", build?.optString("romName").orEmpty())
                        KeyValueRow("安全补丁", build?.optString("securityPatch").orEmpty())
                        KeyValueRow("编译指纹", build?.optString("fingerprint").orEmpty())
                        KeyValueRow("开机 / 深睡", "${formatSec(build?.optLong("uptimeSec", 0) ?: 0)} · 深睡 ${build?.optInt("deepSleepPct", 0)}%")
                        KeyValueRow("Treble / A-B 分区", "${build?.optString("treble")} / ${build?.optString("abUpdate")} (${build?.optString("slotSuffix")})")
                        KeyValueRow("VerifiedBoot / 加密", "${build?.optString("verifiedBoot")} / ${build?.optString("cryptoState")}")
                    }
                }
            }
        }
    }
}

@Composable
private fun ProgressBarSlim(ratio: Float, color: Color) {
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 4.dp)
            .height(6.dp)
            .clip(RoundedCornerShape(3.dp))
            .background(Color(0x1FFFFFFF))
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth(ratio.coerceIn(0.02f, 1f))
                .fillMaxHeight()
                .clip(RoundedCornerShape(3.dp))
                .background(color)
        )
    }
}

private fun joinJsonArray(arr: JSONArray?, sep: String): String {
    if (arr == null || arr.length() == 0) return ""
    return (0 until arr.length()).mapNotNull { arr.optString(it).takeIf { s -> s.isNotBlank() } }.joinToString(sep)
}

private fun formatSec(sec: Long): String {
    val d = sec / 86400
    val h = (sec % 86400) / 3600
    val m = (sec % 3600) / 60
    return if (d > 0) "${d}天 ${h}小时 ${m}分" else "${h}小时 ${m}分"
}
