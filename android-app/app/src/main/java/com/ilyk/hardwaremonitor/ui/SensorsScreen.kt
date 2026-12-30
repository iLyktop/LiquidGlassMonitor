package com.ilyk.hardwaremonitor.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.ilyk.hardwaremonitor.LiveSensorMonitor
import kotlinx.coroutines.delay
import org.json.JSONArray
import org.json.JSONObject
import java.util.Locale
import kotlin.math.abs

@Composable
fun SensorsScreen(
    diagJson: JSONObject?,
    listState: LazyListState = rememberLazyListState()
) {
    val context = LocalContext.current
    var snapshot by remember { mutableStateOf(JSONObject()) }

    DisposableEffect(Unit) {
        LiveSensorMonitor.start(context)
        onDispose { LiveSensorMonitor.stop() }
    }

    LaunchedEffect(Unit) {
        while (true) {
            snapshot = LiveSensorMonitor.snapshotJson()
            delay(180L)
        }
    }

    val sensorInventory: JSONArray? = diagJson?.optJSONObject("sensors")?.optJSONArray("list")
        ?: diagJson?.optJSONArray("sensors")

    LazyColumn(
        state = listState,
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 14.dp, bottom = 94.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        item {
            Text(
                text = "实时传感器实验室",
                color = GlassPalette.TextPrimary,
                fontSize = 18.sp,
                fontWeight = FontWeight.Bold
            )
            Text(
                text = "仅在浏览本页时按需监听，离开页面自动释放零耗电",
                color = GlassPalette.TextSecondary,
                fontSize = 12.sp,
                modifier = Modifier.padding(top = 2.dp)
            )
        }

        val vecSensors = listOf(
            Triple("accelerometer", "加速度计 (m/s²)", GlassPalette.Cyan),
            Triple("gyroscope", "陀螺仪 (rad/s)", GlassPalette.Violet),
            Triple("magnetometer", "磁力计 (μT)", GlassPalette.Emerald),
            Triple("gravity", "重力感应 (m/s²)", GlassPalette.Amber),
            Triple("linearAccel", "线性加速度 (m/s²)", GlassPalette.Rose)
        )

        vecSensors.forEach { (key, title, col) ->
            val obj = snapshot.optJSONObject(key)
            if (obj != null) {
                item(key = key) {
                    GlassCard {
                        SectionHeader(
                            title = title,
                            accent = col,
                            trailing = {
                                Text(
                                    text = String.format(Locale.US, "|v| %.2f", obj.optDouble("mag", 0.0)),
                                    color = col,
                                    fontSize = 12.sp,
                                    fontFamily = FontFamily.Monospace,
                                    fontWeight = FontWeight.Bold
                                )
                            }
                        )
                        val maxRange = if (key == "magnetometer") 100.0 else 15.0
                        AxisRow("X", obj.optDouble("x", 0.0), maxRange, GlassPalette.Cyan)
                        AxisRow("Y", obj.optDouble("y", 0.0), maxRange, GlassPalette.Emerald)
                        AxisRow("Z", obj.optDouble("z", 0.0), maxRange, GlassPalette.Violet)
                    }
                }
            }
        }

        // Scalar environment sensors
        item {
            GlassCard {
                SectionHeader("环境标量传感器", GlassPalette.Amber)
                if (snapshot.has("light")) KeyValueRow("环境光照", "${snapshot.optDouble("light")} lux", GlassPalette.Amber)
                if (snapshot.has("proximity")) KeyValueRow("距离感应", "${snapshot.optDouble("proximity")} cm")
                if (snapshot.has("pressure")) KeyValueRow("大气压强", "${snapshot.optDouble("pressure")} hPa", GlassPalette.Cyan)
                if (snapshot.has("stepCounter")) KeyValueRow("计步器累计", "${snapshot.optDouble("stepCounter").toLong()} 步", GlassPalette.Emerald)
                if (snapshot.has("ambientTemp")) KeyValueRow("环境温度", "${snapshot.optDouble("ambientTemp")} ℃")
                if (snapshot.has("humidity")) KeyValueRow("相对湿度", "${snapshot.optDouble("humidity")} %")
                if (!snapshot.has("light") && !snapshot.has("pressure") && !snapshot.has("proximity")) {
                    Text("等待传感器回调数据...", color = GlassPalette.TextSecondary, fontSize = 12.sp)
                }
            }
        }

        // Hardware sensor inventory
        if (sensorInventory != null && sensorInventory.length() > 0) {
            item {
                GlassCard {
                    SectionHeader("全部内置传感器清单 (${sensorInventory.length()})", GlassPalette.TextSecondary)
                    val shown = minOf(sensorInventory.length(), 40)
                    for (i in 0 until shown) {
                        val s = sensorInventory.optJSONObject(i) ?: continue
                        val name = s.optString("name", "Sensor")
                        val vendor = s.optString("vendor", "")
                        val pwr = s.optDouble("powerMa", -1.0)
                        val desc = buildString {
                            if (vendor.isNotBlank()) append(vendor)
                            if (pwr >= 0) {
                                if (isNotEmpty()) append(" · ")
                                append(String.format(Locale.US, "%.2f mA", pwr))
                            }
                        }
                        KeyValueRow(name, desc.ifBlank { s.optString("type", "") })
                    }
                }
            }
        }
    }
}

@Composable
private fun AxisRow(axis: String, value: Double, maxRange: Double, color: Color) {
    val ratio = (abs(value) / maxRange).toFloat().coerceIn(0.03f, 1f)
    Row(
        modifier = Modifier.fillMaxWidth().padding(vertical = 3.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(
            text = axis,
            color = color,
            fontSize = 12.sp,
            fontWeight = FontWeight.Bold,
            fontFamily = FontFamily.Monospace,
            modifier = Modifier.width(20.dp)
        )
        Box(
            modifier = Modifier
                .weight(1f)
                .height(6.dp)
                .clip(RoundedCornerShape(3.dp))
                .background(Color(0x1FFFFFFF))
        ) {
            Box(
                modifier = Modifier
                    .fillMaxWidth(ratio)
                    .fillMaxHeight()
                    .clip(RoundedCornerShape(3.dp))
                    .background(color)
            )
        }
        Spacer(Modifier.width(10.dp))
        Text(
            text = String.format(Locale.US, "%+6.2f", value),
            color = GlassPalette.TextPrimary,
            fontSize = 11.5.sp,
            fontFamily = FontFamily.Monospace,
            modifier = Modifier.width(56.dp)
        )
    }
}
