package com.ilyk.hardwaremonitor

import android.Manifest
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Build
import androidx.compose.material.icons.rounded.Home
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import com.ilyk.hardwaremonitor.ui.*
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONObject

class MainActivity : ComponentActivity() {

    private var hasOverlayPermState = mutableStateOf(false)
    private var overlayRunningState = mutableStateOf(false)
    private var selectedTabState = mutableIntStateOf(0)

    private val notifPermLauncher = registerForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { /* optional notification permission for Android 13+ */ }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        handleIntent(intent)
        refreshOverlayFlags()
        FloatingMonitorService.onRunningStateChanged = { running ->
            runOnUiThread { overlayRunningState.value = running }
        }

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            if (ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
                notifPermLauncher.launch(Manifest.permission.POST_NOTIFICATIONS)
            }
        }

        setContent {
            ILykTheme {
                MainAppRoot()
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        handleIntent(intent)
    }

    private fun handleIntent(intent: Intent?) {
        val tab = intent?.getIntExtra("openTab", -1) ?: -1
        if (tab in 0..3) selectedTabState.intValue = tab
    }

    override fun onResume() {
        super.onResume()
        refreshOverlayFlags()
    }

    override fun onPause() {
        super.onPause()
        LiveSensorMonitor.stop()
    }

    override fun onDestroy() {
        LiveSensorMonitor.stop()
        FloatingMonitorService.onRunningStateChanged = null
        super.onDestroy()
    }

    private fun refreshOverlayFlags() {
        hasOverlayPermState.value = FloatingMonitorService.canDrawOverlays(this)
        overlayRunningState.value = FloatingMonitorService.isRunning
    }

    private fun toggleOverlayAction() {
        if (!FloatingMonitorService.canDrawOverlays(this)) {
            val intent = Intent(
                Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                Uri.parse("package:$packageName")
            )
            startActivity(intent)
            Toast.makeText(this, "请开启「允许显示在其他应用上层」后返回", Toast.LENGTH_LONG).show()
            return
        }
        if (FloatingMonitorService.isRunning) {
            FloatingMonitorService.stopOverlay(this)
            overlayRunningState.value = false
        } else {
            FloatingMonitorService.startOverlay(this)
            overlayRunningState.value = true
        }
    }

    @Composable
    private fun MainAppRoot() {
        val scope = rememberCoroutineScope()
        var cachedDeviceInfo by remember { mutableStateOf<AndroidDeviceInfo?>(null) }
        var diagJson by remember { mutableStateOf<JSONObject?>(null) }
        var overlayCfg by remember { mutableStateOf(OverlayConfig.load(this)) }

        val selectedTab by selectedTabState
        val overlayRunning by overlayRunningState
        val hasPerm by hasOverlayPermState

        // Background native hardware diagnostics polling (no WebView!)
        LaunchedEffect(selectedTab, overlayCfg.refreshMs) {
            if (cachedDeviceInfo == null) {
                cachedDeviceInfo = withContext(Dispatchers.IO) { DeviceHardwareReader.read(this@MainActivity) }
            }
            while (true) {
                val base = cachedDeviceInfo
                if (base != null) {
                    val jsonObj = withContext(Dispatchers.IO) {
                        try {
                            JSONObject(DeviceHardwareReader.readFullDiagnosticsJson(this@MainActivity, base))
                        } catch (_: Exception) { null }
                    }
                    if (jsonObj != null) diagJson = jsonObj
                }
                val intervalMs = if (selectedTab == 0) {
                    overlayCfg.refreshMs.coerceIn(200, 5000).toLong()
                } else {
                    overlayCfg.refreshMs.coerceIn(1000, 5000).toLong()
                }
                delay(intervalMs)
            }
        }

        val navTabs = remember {
            listOf(
                FrostedNavTab("概览", Icons.Rounded.Home),
                FrostedNavTab("硬件大全", Icons.Rounded.Info),
                FrostedNavTab("传感器", Icons.Rounded.Build),
                FrostedNavTab("悬浮窗", Icons.Rounded.Settings)
            )
        }
        val overviewListState = androidx.compose.foundation.lazy.rememberLazyListState()
        val hardwareListState = androidx.compose.foundation.lazy.rememberLazyListState()
        val sensorsListState = androidx.compose.foundation.lazy.rememberLazyListState()
        val overlayListState = androidx.compose.foundation.lazy.rememberLazyListState()

        FrostedBackdropHost(
            modifier = Modifier
                .fillMaxSize()
                .background(GlassPalette.BgDark)
                .statusBarsPadding(),
            opaqueBg = GlassPalette.BgDark,
            backdropContent = {
                Box(modifier = Modifier.fillMaxSize()) {
                    when (selectedTab) {
                        0 -> OverviewScreen(
                            diagJson = diagJson,
                            overlayRunning = overlayRunning,
                            hasOverlayPermission = hasPerm,
                            onToggleOverlay = { toggleOverlayAction() },
                            onGoOverlayTab = { selectedTabState.intValue = 3 },
                            listState = overviewListState
                        )
                        1 -> HardwareScreen(
                            diagJson = diagJson,
                            onRefresh = {
                                scope.launch {
                                    val base = cachedDeviceInfo ?: withContext(Dispatchers.IO) { DeviceHardwareReader.read(this@MainActivity) }
                                    cachedDeviceInfo = base
                                    diagJson = withContext(Dispatchers.IO) {
                                        JSONObject(DeviceHardwareReader.readFullDiagnosticsJson(this@MainActivity, base))
                                    }
                                    Toast.makeText(this@MainActivity, "硬件信息已刷新", Toast.LENGTH_SHORT).show()
                                }
                            },
                            onCopyReport = {
                                val txt = formatReadableHardwareReport(diagJson)
                                val cm = getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
                                cm.setPrimaryClip(ClipData.newPlainText("iLyk Hardware Report", txt))
                                Toast.makeText(this@MainActivity, "已复制硬件配置报告到剪贴板", Toast.LENGTH_SHORT).show()
                            },
                            listState = hardwareListState
                        )
                        2 -> SensorsScreen(
                            diagJson = diagJson,
                            listState = sensorsListState
                        )
                        3 -> OverlayCustomizerScreen(
                            config = overlayCfg,
                            overlayRunning = overlayRunning,
                            hasOverlayPermission = hasPerm,
                            onConfigChange = { updated ->
                                overlayCfg = updated
                                OverlayConfig.save(this@MainActivity, updated)
                                FloatingMonitorService.notifyConfigUpdated(this@MainActivity)
                            },
                            onToggleOverlay = { toggleOverlayAction() },
                            listState = overlayListState
                        )
                    }
                }
            },
            overlayContent = {
                FrostedBottomNavBar(
                    tabs = navTabs,
                    selectedIndex = selectedTab,
                    onSelectIndex = { selectedTabState.intValue = it },
                    activeColor = GlassPalette.Cyan,
                    inactiveColor = GlassPalette.TextSecondary,
                    backdropColor = GlassPalette.BgDark,
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .navigationBarsPadding()
                        .padding(horizontal = 16.dp, vertical = 10.dp)
                )
            }
        )
    }

    private fun formatReadableHardwareReport(j: JSONObject?): String {
        if (j == null) return "暂无硬件数据"
        val s = j.optJSONObject("summary")
        val c = j.optJSONObject("cpu")
        val g = j.optJSONObject("graphics")
        val m = j.optJSONObject("memory")
        val d = j.optJSONObject("display")
        val b = j.optJSONObject("battery")
        return buildString {
            appendLine("=== iLyk 安卓硬件配置报告 ===")
            appendLine("机型: ${s?.optString("model")} (${s?.optString("romName")} / Android ${s?.optString("androidVer")})")
            appendLine("SoC: ${s?.optString("soc")} (${s?.optString("rawSoc")})")
            appendLine("CPU: ${c?.optString("topology")} · ${c?.optString("coreModels")}")
            appendLine("GPU: ${g?.optString("gpuRenderer")} (${g?.optString("glesVersion")})")
            appendLine("内存: ${m?.optDouble("totalGB")} GB (已用 ${m?.optInt("usedPct")}%)")
            appendLine("屏幕: ${d?.optInt("physWidth")}×${d?.optInt("physHeight")} @${d?.optInt("refreshHz")}Hz (${d?.optInt("ppi")} PPI)")
            appendLine("电池: ${b?.optInt("levelPct")}% · ${b?.opt("tempC")}℃ · ${b?.opt("powerW")}W · ${b?.optString("health")}")
        }
    }
}
