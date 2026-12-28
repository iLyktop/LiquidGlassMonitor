package com.ilyk.hardwaremonitor

import android.annotation.SuppressLint
import android.app.ActivityManager
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.graphics.ImageFormat
import android.hardware.Sensor
import android.hardware.SensorManager
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraManager
import android.media.AudioManager
import android.media.MediaCodecList
import android.media.MediaDrm
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.net.TrafficStats
import android.opengl.EGL14
import android.opengl.EGLConfig
import android.opengl.EGLContext
import android.opengl.EGLDisplay
import android.opengl.EGLSurface
import android.opengl.GLES20
import android.os.BatteryManager
import android.os.Build
import android.os.Environment
import android.os.PowerManager
import android.os.StatFs
import android.os.SystemClock
import android.provider.Settings
import android.util.DisplayMetrics
import android.view.Display
import android.view.WindowManager
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.net.Inet4Address
import java.net.Inet6Address
import java.net.NetworkInterface
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone
import java.util.UUID
import kotlin.math.abs
import kotlin.math.hypot
import kotlin.math.roundToInt

data class CoreInfo(
    val index: Int,
    val implementer: String,
    val part: String,
    val archName: String,
    val curMhz: Int?,
    val maxMhz: Int?,
    val minMhz: Int?,
    val governor: String,
    val online: Boolean
)

data class AndroidDeviceInfo(
    val model: String,
    val modelSource: String,
    val soc: String,
    val rawSoc: String,
    val combinedName: String,
    val cores: Int,
    val cpuTopology: String,
    val coreModelsSummary: String,
    val ramTotalGb: Double,
    val abi: String,
    val androidVer: String,
    val romName: String,
    val screenPhys: String,
    val refreshHz: Int
) {
    /**
     * Compact benchmark-relevant hardware profile (attached to leaderboard upload).
     * Intentionally excludes private/non-benchmark fields like storage usage, Build fingerprint, cameras, sensors, etc.
     */
    fun toBenchJsonString(batteryTempC: Double?): String {
        return JSONObject().apply {
            put("device", combinedName)
            put("model", model)
            put("soc", soc)
            put("rawSoc", rawSoc)
            put("cores", cores)
            put("cpuTopology", cpuTopology)
            put("coreModels", coreModelsSummary)
            put("ramTotalGB", ramTotalGb)
            put("abi", abi)
            put("androidVer", androidVer)
            put("romName", romName)
            put("screenPhys", screenPhys)
            put("refreshHz", refreshHz)
            if (batteryTempC != null && batteryTempC > -20.0 && batteryTempC < 120.0) {
                put("batteryTempC", (batteryTempC * 10.0).roundToInt() / 10.0)
            }
        }.toString()
    }
}

/**
 * Native Android hardware reader (zero sensitive runtime permissions):
 * 1. OEM-aware marketing name resolution (vivo/iQOO, OPPO/OnePlus/realme, Xiaomi/Redmi, Huawei/Honor, Samsung, etc.)
 * 2. Per-core microarchitecture identification (Cortex-A55/A720/X4/X925, Qualcomm Oryon, HiSilicon TaiShan, etc.)
 * 3. Live per-core CPU frequency & governor reader (with cpufreq/policy fallback)
 * 4. Full local-only diagnostics: Battery temp/current/wattage/mAh, Thermal zones, RAM/ROM, Display/HDR,
 *    Camera modules, Vulkan/GLES, Hardware Video Codecs, Wireless capabilities, Build info, Sensors.
 */
object DeviceHardwareReader {

    @SuppressLint("PrivateApi")
    private fun getSysProp(key: String): String {
        return try {
            val cls = Class.forName("android.os.SystemProperties")
            val method = cls.getMethod("get", String::class.java, String::class.java)
            val v = (method.invoke(null, key, "") as? String)?.trim() ?: ""
            if (v.equals("unknown", ignoreCase = true) || v.equals("null", ignoreCase = true)) "" else v
        } catch (_: Exception) {
            ""
        }
    }

    private fun getSetting(context: Context, table: String, key: String): String {
        return try {
            val cr = context.contentResolver
            val v = when (table) {
                "global" -> Settings.Global.getString(cr, key)
                "secure" -> Settings.Secure.getString(cr, key)
                "system" -> Settings.System.getString(cr, key)
                else -> null
            }?.trim() ?: ""
            if (v.equals("unknown", ignoreCase = true) || v.equals("null", ignoreCase = true)) "" else v
        } catch (_: Exception) {
            ""
        }
    }

    private fun readTextTrim(path: String): String {
        return try {
            File(path).takeIf { it.canRead() }?.readText()?.trim() ?: ""
        } catch (_: Exception) {
            ""
        }
    }

    private fun parseCpuList(cpuList: String): List<Int> {
        if (cpuList.isBlank()) return emptyList()
        val out = ArrayList<Int>()
        for (part in cpuList.split(',')) {
            val p = part.trim()
            if (p.isEmpty()) continue
            val range = p.split('-')
            if (range.size == 2) {
                val start = range[0].trim().toIntOrNull()
                val end = range[1].trim().toIntOrNull()
                if (start != null && end != null && end >= start && (end - start) < 512) {
                    for (c in start..end) out.add(c)
                }
            } else if (range.size == 1) {
                range[0].trim().toIntOrNull()?.let { out.add(it) }
            }
        }
        return out
    }

    fun getExactCpuCores(): Int {
        val online = Runtime.getRuntime().availableProcessors()
        val possible = parseCpuList(readTextTrim("/sys/devices/system/cpu/possible")).size
        val present = parseCpuList(readTextTrim("/sys/devices/system/cpu/present")).size
        return maxOf(online, possible, present).coerceIn(1, 256)
    }

    /**
     * Rejects internal hardware / engineering model codes (e.g. vivo PD2323 / V2454A,
     * Samsung SM-S9280, Xiaomi 23116PN5BC, OPPO PJZ110 / CPH2581, realme RMX3888, etc.)
     * when searching for a human-readable marketing name.
     */
    private fun isHardwareCode(name: String): Boolean {
        val s = name.trim()
        if (s.isEmpty()) return true
        val patterns = arrayOf(
            Regex("^PD\\d{3,5}[A-Z0-9_]*$", RegexOption.IGNORE_CASE),     // vivo project code (PD2323, PD2454)
            Regex("^V\\d{4}[A-Z]{0,2}$", RegexOption.IGNORE_CASE),         // vivo model code (V2323A, V2454A)
            Regex("^I\\d{4}$", RegexOption.IGNORE_CASE),                   // iQOO model code (I2219)
            Regex("^SM-[A-Z]\\d{3,4}[A-Z0-9/]*$", RegexOption.IGNORE_CASE),// Samsung SM-S9280
            Regex("^2\\d{4}[A-Z0-9]{4,7}$"),                               // Xiaomi 23116PN5BC
            Regex("^M\\d{4}[A-Z0-9]{3,6}$"),                               // Xiaomi older M2006C3LG
            Regex("^(?:CPH|RMX|PG[A-Z]|PH[A-Z]|PJ[A-Z]|PK[A-Z]|PL[A-Z])\\d{3,4}[A-Z]?$", RegexOption.IGNORE_CASE), // OPLUS
            Regex("^[A-Z]{3}-[A-Z]{2}\\d{2}[A-Z]?$"),                      // Huawei/Honor ALN-AL00, BVH-AN00
            Regex("^XT\\d{4}-\\d+$", RegexOption.IGNORE_CASE),             // Motorola internal code
            Regex("^NX\\d{3}[A-Z]$", RegexOption.IGNORE_CASE)              // Nubia NX729J
        )
        return patterns.any { it.matches(s) }
    }

    private fun ensureBrandPrefix(name: String, brandRaw: String): String {
        val cleanName = name.trim()
        val brand = brandRaw.trim()
        if (cleanName.isEmpty() || brand.isEmpty()) return cleanName
        val low = cleanName.lowercase()
        val brandLow = brand.lowercase()
        if (low.startsWith(brandLow) || low.contains(brandLow)) return cleanName
        // Known standalone sub-brands or product lines that already carry clear brand identity
        val selfBranded = arrayOf(
            "redmi", "poco", "iqoo", "oneplus", "一加", "realme", "真我", "oppo", "vivo",
            "xiaomi", "小米", "huawei", "华为", "honor", "荣耀", "galaxy", "samsung", "三星",
            "pixel", "moto", "motorola", "nubia", "努比亚", "redmagic", "红魔", "meizu", "魅族",
            "nothing", "sony", "xperia", "asus", "rog", "lenovo", "legion", "zte", "中兴"
        )
        if (selfBranded.any { low.startsWith(it) }) return cleanName
        // Format brand nicely (preserve lowercase vivo / realme, capitalize others)
        val prettyBrand = when (brandLow) {
            "vivo", "realme", "iQOO".lowercase() -> if (brandLow == "iqoo") "iQOO" else brandLow
            "oppo" -> "OPPO"
            "huawei" -> "HUAWEI"
            "honor" -> "HONOR"
            "samsung" -> "Samsung"
            "xiaomi" -> "Xiaomi"
            "oneplus" -> "OnePlus"
            else -> brand.replaceFirstChar { if (it.isLowerCase()) it.titlecase(Locale.US) else it.toString() }
        }
        return "$prettyBrand $cleanName"
    }

    /**
     * OEM-specific marketing name lookup based on real Android 11-16 firmware research.
     * Returns Pair(displayModel, sourceTag).
     */
    fun getDeviceModelWithSource(context: Context): Pair<String, String> {
        val brand = (Build.BRAND ?: "").trim()
        val manufacturer = (Build.MANUFACTURER ?: "").trim()
        val rawModel = (Build.MODEL ?: "").trim()
        val vendorProbe = "$brand $manufacturer".lowercase()

        fun acceptCandidate(value: String, source: String, rejectCodes: Boolean = true): Pair<String, String>? {
            val v = value.trim()
            if (v.isEmpty() || v.length > 56) return null
            if (rejectCodes && isHardwareCode(v)) return null
            return Pair(ensureBrandPrefix(v, brand.ifEmpty { manufacturer }), source)
        }

        // 1. vivo / iQOO (OriginOS / FuntouchOS)
        // Note: on OriginOS, ro.vivo.product.release.name is often "PD2323" / "PD2454" (project code!),
        // while the true marketing name lives in Settings (wifi_hotspot_default_name / vivo_device_name / device_name)
        // or ro.vivo.market.name.
        if (vendorProbe.contains("vivo") || vendorProbe.contains("iqoo")) {
            val vivoSettings = listOf(
                Triple("global", "wifi_hotspot_default_name", "Settings.Global:wifi_hotspot_default_name"),
                Triple("system", "wifi_hotspot_default_name", "Settings.System:wifi_hotspot_default_name"),
                Triple("secure", "wifi_hotspot_default_name", "Settings.Secure:wifi_hotspot_default_name"),
                Triple("global", "vivo_device_name", "Settings.Global:vivo_device_name"),
                Triple("system", "vivo_device_name", "Settings.System:vivo_device_name"),
                Triple("global", "device_name", "Settings.Global:device_name"),
                Triple("secure", "bluetooth_name", "Settings.Secure:bluetooth_name")
            )
            for ((tbl, key, src) in vivoSettings) {
                acceptCandidate(getSetting(context, tbl, key), src)?.let { return it }
            }
            val vivoProps = listOf(
                "ro.vivo.market.name",
                "ro.vendor.vivo.market.name",
                "ro.product.vivo.market.name",
                "ro.vivo.product.marketing.name",
                "ro.vivo.default.name",
                "ro.vivo.product.release.name",
                "ro.product.marketname"
            )
            for (k in vivoProps) {
                acceptCandidate(getSysProp(k), "prop:$k")?.let { return it }
            }
        }

        // 2. Samsung (One UI): factory marketing name is in Settings.Global default_device_name
        if (vendorProbe.contains("samsung")) {
            val samSettings = listOf(
                Triple("global", "default_device_name", "Settings.Global:default_device_name"),
                Triple("system", "default_device_name", "Settings.System:default_device_name"),
                Triple("global", "device_name", "Settings.Global:device_name")
            )
            for ((tbl, key, src) in samSettings) {
                acceptCandidate(getSetting(context, tbl, key), src)?.let { return it }
            }
        }

        // 3. Huawei / Honor (HarmonyOS / EMUI / MagicOS)
        if (vendorProbe.contains("huawei") || vendorProbe.contains("honor")) {
            val hwSettings = listOf(
                Triple("global", "unified_default_device_name", "Settings.Global:unified_default_device_name"),
                Triple("secure", "unified_default_device_name", "Settings.Secure:unified_default_device_name"),
                Triple("global", "unified_device_name", "Settings.Global:unified_device_name"),
                Triple("secure", "unified_device_name", "Settings.Secure:unified_device_name")
            )
            for ((tbl, key, src) in hwSettings) {
                acceptCandidate(getSetting(context, tbl, key), src)?.let { return it }
            }
            for (k in listOf("ro.config.marketing_name", "ro.product.marketname")) {
                acceptCandidate(getSysProp(k), "prop:$k")?.let { return it }
            }
        }

        // 4. OPPO / OnePlus / realme (ColorOS / OxygenOS / realme UI)
        if (vendorProbe.contains("oppo") || vendorProbe.contains("oneplus") || vendorProbe.contains("realme")) {
            val oplusProps = listOf(
                "ro.vendor.oplus.market.name",
                "ro.oplus.market.name",
                "ro.vendor.oplus.market.enname",
                "ro.oppo.market.name",
                "ro.product.marketname"
            )
            for (k in oplusProps) {
                acceptCandidate(getSysProp(k), "prop:$k")?.let { return it }
            }
            acceptCandidate(getSetting(context, "global", "device_name"), "Settings.Global:device_name")?.let { return it }
        }

        // 5. Xiaomi / Redmi / POCO (HyperOS / MIUI) & generic OEM marketing properties
        val genericProps = listOf(
            "ro.product.marketname",
            "ro.product.odm.marketname",
            "ro.product.vendor.marketname",
            "ro.product.system.marketname",
            "ro.vendor.oplus.market.name",
            "ro.oplus.market.name",
            "ro.vendor.oplus.market.enname",
            "ro.config.marketing_name",
            "ro.odm.lenovo.series",
            "ro.vendor.product.display",
            "ro.product.display"
        )
        for (k in genericProps) {
            acceptCandidate(getSysProp(k), "prop:$k")?.let { return it }
        }

        // 6. Standard Android Settings.Global.DEVICE_NAME (if readable and not a raw code)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N_MR1) {
            acceptCandidate(getSetting(context, "global", Settings.Global.DEVICE_NAME), "Settings.Global:device_name")?.let { return it }
        }

        // 7. Build.MODEL when it's already a marketing name (Pixel, Motorola, etc.)
        if (rawModel.isNotEmpty() && !isHardwareCode(rawModel)) {
            return Pair(ensureBrandPrefix(rawModel, brand.ifEmpty { manufacturer }), "Build.MODEL")
        }

        // 8. Final fallback: ALWAYS include brand + model (never bare "PD2323" without manufacturer!)
        val fallback = ensureBrandPrefix(rawModel.ifEmpty { Build.DEVICE ?: "Android" }, brand.ifEmpty { manufacturer })
        return Pair(fallback, "Build.BRAND+MODEL")
    }

    private fun decodeArmCore(implementerHex: String, partHex: String): String {
        val imp = implementerHex.lowercase().trim()
        val part = partHex.lowercase().trim()
        if (part.isEmpty()) return ""
        return when (imp) {
            "0x41" -> when (part) { // ARM Ltd.
                "0xd01" -> "Cortex-A32"
                "0xd02" -> "Cortex-A34"
                "0xd04" -> "Cortex-A35"
                "0xd03" -> "Cortex-A53"
                "0xd05" -> "Cortex-A55"
                "0xd46" -> "Cortex-A510"
                "0xd80" -> "Cortex-A520"
                "0xd88" -> "Cortex-A520AE"
                "0xd07" -> "Cortex-A57"
                "0xd08" -> "Cortex-A72"
                "0xd09" -> "Cortex-A73"
                "0xd0a" -> "Cortex-A75"
                "0xd0b" -> "Cortex-A76"
                "0xd0e" -> "Cortex-A76AE"
                "0xd0d" -> "Cortex-A77"
                "0xd41" -> "Cortex-A78"
                "0xd42" -> "Cortex-A78AE"
                "0xd4b" -> "Cortex-A78C"
                "0xd47" -> "Cortex-A710"
                "0xd4d" -> "Cortex-A715"
                "0xd81" -> "Cortex-A720"
                "0xd89" -> "Cortex-A720AE"
                "0xd87" -> "Cortex-A725"
                "0xd44" -> "Cortex-X1"
                "0xd4c" -> "Cortex-X1C"
                "0xd48" -> "Cortex-X2"
                "0xd4e" -> "Cortex-X3"
                "0xd82" -> "Cortex-X4"
                "0xd85" -> "Cortex-X925"
                "0xd8a" -> "ARM C1-Nano"
                "0xd8b" -> "ARM C1-Pro"
                "0xd8c" -> "ARM C1-Ultra"
                "0xd90" -> "ARM C1-Premium"
                "0xd0c" -> "Neoverse N1"
                "0xd49" -> "Neoverse N2"
                "0xd40" -> "Neoverse V1"
                else -> "ARM ($part)"
            }
            "0x51" -> when (part) { // Qualcomm
                "0x001" -> "Qualcomm Oryon"
                "0x002" -> "Qualcomm Oryon Gen2"
                "0x800" -> "Kryo 260/280 Gold (A73)"
                "0x801" -> "Kryo 260/280 Silver (A53)"
                "0x802" -> "Kryo 385 Gold (A75)"
                "0x803" -> "Kryo 385 Silver (A55)"
                "0x804" -> "Kryo 485 Gold (A76)"
                "0x805" -> "Kryo 485 Silver (A55)"
                "0x211" -> "Qualcomm Kryo"
                "0x201", "0x205" -> "Qualcomm Kryo"
                else -> "Qualcomm ($part)"
            }
            "0x48" -> when (part) { // HiSilicon
                "0xd01" -> "TaiShan v110"
                "0xd02" -> "TaiShan v120"
                "0xd03" -> "TaiShan v121"
                "0xd40" -> "Kirin Cortex-A76"
                "0xd41" -> "TaiShan"
                else -> "HiSilicon ($part)"
            }
            "0x53" -> when (part) { // Samsung
                "0x001" -> "Exynos M1/M2"
                "0x002" -> "Exynos M3"
                "0x003" -> "Exynos M4"
                "0x004" -> "Exynos M5"
                else -> "Samsung ($part)"
            }
            else -> if (imp.isNotEmpty()) "$imp:$part" else part
        }
    }

    private data class CpuInfoParsed(
        val coreArchMap: Map<Int, Triple<String, String, String>>, // coreIdx -> (imp, part, archName)
        val features: List<String>,
        val hardwareLine: String
    )

    private fun parseProcCpuInfo(): CpuInfoParsed {
        val text = readTextTrim("/proc/cpuinfo")
        if (text.isEmpty()) return CpuInfoParsed(emptyMap(), emptyList(), "")

        val coreMap = LinkedHashMap<Int, Triple<String, String, String>>()
        var curProc = -1
        var curImp = ""
        var curPart = ""
        var features = emptyList<String>()
        var hwLine = ""

        fun flushCore() {
            if (curProc >= 0 && curPart.isNotEmpty()) {
                val arch = decodeArmCore(curImp, curPart)
                coreMap[curProc] = Triple(curImp, curPart, arch)
            }
        }

        for (rawLine in text.lineSequence()) {
            val line = rawLine.trim()
            if (line.isEmpty()) {
                flushCore()
                curProc = -1
                curImp = ""
                curPart = ""
                continue
            }
            val idx = line.indexOf(':')
            if (idx < 0) continue
            val k = line.substring(0, idx).trim().lowercase()
            val v = line.substring(idx + 1).trim()
            when (k) {
                "processor" -> {
                    flushCore()
                    curProc = v.toIntOrNull() ?: -1
                    curImp = ""
                    curPart = ""
                }
                "cpu implementer" -> curImp = v
                "cpu part" -> curPart = v
                "features" -> if (features.isEmpty() && v.isNotEmpty()) {
                    features = v.split(Regex("\\s+")).filter { it.isNotBlank() }
                }
                "hardware", "model name" -> if (hwLine.isEmpty() && v.isNotEmpty() && !v.equals("unknown", ignoreCase = true)) {
                    hwLine = v
                }
            }
        }
        flushCore()
        return CpuInfoParsed(coreMap, features, hwLine)
    }

    /**
     * Reads per-core live frequencies, max/min freqs, governor, and microarchitecture.
     * Falls back to /sys/devices/system/cpu/cpufreq/policy* when per-cpu symlinks are restricted.
     */
    private fun readDetailedCores(cores: Int, parsed: CpuInfoParsed): List<CoreInfo> {
        // Pre-scan cpufreq policies for fallback
        val policyCurByCore = HashMap<Int, Int>()
        val policyMaxByCore = HashMap<Int, Int>()
        val policyMinByCore = HashMap<Int, Int>()
        val policyGovByCore = HashMap<Int, String>()
        try {
            val cpufreqDir = File("/sys/devices/system/cpu/cpufreq")
            cpufreqDir.listFiles { f -> f.isDirectory && f.name.startsWith("policy") }?.forEach { pol ->
                val cpus = parseCpuList(
                    readTextTrim("${pol.absolutePath}/related_cpus")
                        .ifEmpty { readTextTrim("${pol.absolutePath}/affected_cpus") }
                )
                val cur = readTextTrim("${pol.absolutePath}/scaling_cur_freq")
                    .ifEmpty { readTextTrim("${pol.absolutePath}/cpuinfo_cur_freq") }.toIntOrNull()
                val mx = readTextTrim("${pol.absolutePath}/cpuinfo_max_freq")
                    .ifEmpty { readTextTrim("${pol.absolutePath}/scaling_max_freq") }.toIntOrNull()
                val mn = readTextTrim("${pol.absolutePath}/cpuinfo_min_freq")
                    .ifEmpty { readTextTrim("${pol.absolutePath}/scaling_min_freq") }.toIntOrNull()
                val gov = readTextTrim("${pol.absolutePath}/scaling_governor")
                for (c in cpus) {
                    if (cur != null && cur > 0) policyCurByCore[c] = cur / 1000
                    if (mx != null && mx > 0) policyMaxByCore[c] = mx / 1000
                    if (mn != null && mn > 0) policyMinByCore[c] = mn / 1000
                    if (gov.isNotEmpty()) policyGovByCore[c] = gov
                }
            }
        } catch (_: Exception) {}

        val out = ArrayList<CoreInfo>(cores)
        // If some cores were offline during /proc/cpuinfo read, infer arch from neighbor with same maxFreq
        val archByMaxMhz = HashMap<Int, String>()
        for (i in 0 until cores) {
            val base = "/sys/devices/system/cpu/cpu$i/cpufreq"
            val mxKhz = readTextTrim("$base/cpuinfo_max_freq").ifEmpty { readTextTrim("$base/scaling_max_freq") }.toIntOrNull()
            val mxMhz = mxKhz?.takeIf { it > 0 }?.div(1000) ?: policyMaxByCore[i]
            val arch = parsed.coreArchMap[i]?.third
            if (mxMhz != null && !arch.isNullOrEmpty()) {
                archByMaxMhz[mxMhz] = arch
            }
        }

        for (i in 0 until cores) {
            val base = "/sys/devices/system/cpu/cpu$i/cpufreq"
            val curKhz = readTextTrim("$base/scaling_cur_freq")
                .ifEmpty { readTextTrim("$base/cpuinfo_cur_freq") }.toIntOrNull()
            val maxKhz = readTextTrim("$base/cpuinfo_max_freq")
                .ifEmpty { readTextTrim("$base/scaling_max_freq") }.toIntOrNull()
            val minKhz = readTextTrim("$base/cpuinfo_min_freq")
                .ifEmpty { readTextTrim("$base/scaling_min_freq") }.toIntOrNull()
            val gov = readTextTrim("$base/scaling_governor").ifEmpty { policyGovByCore[i] ?: "" }
            val onlineStr = readTextTrim("/sys/devices/system/cpu/cpu$i/online")
            val isOnline = onlineStr != "0"

            val curMhz = curKhz?.takeIf { it > 0 }?.div(1000) ?: policyCurByCore[i]
            val maxMhz = maxKhz?.takeIf { it > 0 }?.div(1000) ?: policyMaxByCore[i]
            val minMhz = minKhz?.takeIf { it > 0 }?.div(1000) ?: policyMinByCore[i]

            val triple = parsed.coreArchMap[i]
            val archName = triple?.third?.ifEmpty { null }
                ?: (maxMhz?.let { archByMaxMhz[it] })
                ?: parsed.coreArchMap.values.firstOrNull()?.third
                ?: "ARM Core"

            out.add(
                CoreInfo(
                    index = i,
                    implementer = triple?.first ?: "",
                    part = triple?.second ?: "",
                    archName = archName,
                    curMhz = curMhz,
                    maxMhz = maxMhz,
                    minMhz = minMhz,
                    governor = gov,
                    online = isOnline
                )
            )
        }
        return out
    }

    /**
     * Builds human-readable topology combining microarchitecture + peak frequency:
     * e.g. "2×Qualcomm Oryon @4.32GHz + 6×Qualcomm Oryon @3.53GHz"
     * or   "1×Cortex-X4 @3.30GHz + 3×Cortex-A720 @3.15GHz + 4×Cortex-A520 @2.27GHz"
     * or   "4×Cortex-A53 @1.40GHz"
     */
    private fun buildTopologyStrings(coreList: List<CoreInfo>): Pair<String, String> {
        if (coreList.isEmpty()) return Pair("", "")
        // Group by (archName, bucketMhz)
        data class ClusterKey(val arch: String, val bucketMhz: Int)
        val clusters = LinkedHashMap<ClusterKey, Int>()
        val archOnly = LinkedHashMap<String, Int>()
        for (c in coreList) {
            val bucket = if (c.maxMhz != null && c.maxMhz > 0) ((c.maxMhz / 10.0).roundToInt() * 10) else 0
            val ck = ClusterKey(c.archName, bucket)
            clusters[ck] = (clusters[ck] ?: 0) + 1
            archOnly[c.archName] = (archOnly[c.archName] ?: 0) + 1
        }
        val topo = clusters.entries
            .sortedWith(compareByDescending<Map.Entry<ClusterKey, Int>> { it.key.bucketMhz }.thenBy { it.key.arch })
            .joinToString(" + ") { (k, cnt) ->
                val freqStr = when {
                    k.bucketMhz >= 1000 -> String.format(Locale.US, "@%.2fGHz", k.bucketMhz / 1000.0)
                    k.bucketMhz > 0 -> "@${k.bucketMhz}MHz"
                    else -> ""
                }
                "${cnt}×${k.arch}$freqStr"
            }
        val modelsSummary = archOnly.entries
            .joinToString(" + ") { (arch, cnt) -> "${cnt}×$arch" }
        return Pair(topo, modelsSummary)
    }

    private fun getRawSoc(cpuInfoHw: String): String {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val socModel = Build.SOC_MODEL.trim()
            if (socModel.isNotEmpty() && !socModel.equals("unknown", ignoreCase = true)) {
                return socModel
            }
        }
        val propKeys = arrayOf(
            "ro.soc.model",
            "ro.vendor.soc.model.external_name",
            "ro.vendor.soc.model.part_name",
            "ro.vivo.product.platform",
            "ro.hardware.chipname",
            "ro.mediatek.platform",
            "ro.board.platform",
            "ro.hardware",
            "ro.boot.hardware"
        )
        for (key in propKeys) {
            val v = getSysProp(key)
            if (v.isNotEmpty() &&
                !v.equals("qcom", ignoreCase = true) &&
                !v.equals("mtk", ignoreCase = true) &&
                !v.equals("default", ignoreCase = true)
            ) {
                return v
            }
        }
        return cpuInfoHw
    }

    private fun cleanRawSoc(raw: String): String {
        return raw
            .replace(Regex("^Qualcomm\\s+Technologies,?\\s*Inc\\.?\\s*", RegexOption.IGNORE_CASE), "")
            .replace(Regex("^Qualcomm\\s+", RegexOption.IGNORE_CASE), "")
            .replace(Regex("^MediaTek\\s+", RegexOption.IGNORE_CASE), "")
            .replace(Regex("^Unisoc\\s+", RegexOption.IGNORE_CASE), "")
            .replace(Regex("^Spreadtrum\\s+", RegexOption.IGNORE_CASE), "")
            .replace(Regex("\\s+"), " ")
            .trim()
    }

    private fun resolveFriendlySoc(raw: String): String {
        val cleaned = cleanRawSoc(raw)
        if (cleaned.isEmpty()) return ""
        val key = cleaned.uppercase().replace(Regex("[^A-Z0-9+]"), "")

        val exactMap = mapOf(
            "SM8850" to "骁龙8 Elite Gen2",
            "SM8750" to "骁龙8 Elite",
            "SM8750AB" to "骁龙8 Elite",
            "SUN" to "骁龙8 Elite",
            "SM8650" to "骁龙8 Gen3",
            "SM8650AB" to "骁龙8 Gen3",
            "PINEAPPLE" to "骁龙8 Gen3",
            "SM8635" to "骁龙8s Gen3",
            "SM8550" to "骁龙8 Gen2",
            "SM8550AB" to "骁龙8 Gen2",
            "KALAMA" to "骁龙8 Gen2",
            "SM8475" to "骁龙8+ Gen1",
            "SM8450" to "骁龙8 Gen1",
            "TARO" to "骁龙8 Gen1",
            "SM8350" to "骁龙888",
            "LAHAINA" to "骁龙888",
            "SM8250" to "骁龙865",
            "KONA" to "骁龙865",
            "SM8150" to "骁龙855",
            "SM7675" to "骁龙7+ Gen3",
            "SM7635" to "骁龙7s Gen3",
            "SM7550" to "骁龙7 Gen3",
            "SM7475" to "骁龙7+ Gen2",
            "SM7450" to "骁龙7 Gen1",
            "SM7435" to "骁龙7s Gen2",
            "SM7325" to "骁龙778G",
            "SM7250" to "骁龙765G",
            "SM6450" to "骁龙6 Gen1",
            "SM6375" to "骁龙695",
            "SM6225" to "骁龙680",
            "SM4450" to "骁龙4 Gen2",
            "SM4375" to "骁龙4 Gen1",
            "MT6991" to "天玑9400",
            "MT6989" to "天玑9300",
            "MT6985" to "天玑9200",
            "MT6983" to "天玑9000",
            "MT6899" to "天玑8400",
            "MT6897" to "天玑8300",
            "MT6896" to "天玑8200",
            "MT6895" to "天玑8100",
            "MT6893" to "天玑1200",
            "MT6891" to "天玑1100",
            "MT6886" to "天玑7200",
            "MT6878" to "天玑7300",
            "MT6877" to "天玑900",
            "MT6855" to "天玑930",
            "MT6835" to "天玑6100+",
            "MT6833" to "天玑700",
            "MT6789" to "Helio G99",
            "W377E" to "展锐W377E",
            "W377" to "展锐W377",
            "SL8541E" to "展锐SL8541E",
            "UMS9620" to "展锐T820",
            "UMS9621" to "展锐T760",
            "UMS9230" to "展锐T606/T616",
            "UMS512" to "展锐T610/T618",
            "UD710" to "展锐T7510",
            "SC9863A" to "展锐SC9863A",
            "SP9832E" to "展锐SC9832E"
        )

        exactMap[key]?.let { return it }
        for ((code, label) in exactMap) {
            if (code.length >= 4 && key.startsWith(code)) return label
        }
        return cleaned.take(36)
    }

    private fun readRomName(): String {
        val hyperOs = getSysProp("ro.mi.os.version.name")
        if (hyperOs.isNotEmpty()) return "HyperOS $hyperOs".trim()
        val miui = getSysProp("ro.miui.ui.version.name")
        if (miui.isNotEmpty()) return "MIUI $miui".trim()

        val colorOs = getSysProp("ro.build.version.oplusrom").ifEmpty { getSysProp("ro.build.version.opporom") }
        if (colorOs.isNotEmpty()) return "ColorOS $colorOs".trim()

        val originOs = getSysProp("ro.vivo.os.build.display.id")
        if (originOs.isNotEmpty()) return originOs

        val magicOs = getSysProp("ro.build.version.magic")
        if (magicOs.isNotEmpty()) return "MagicOS $magicOs".trim()

        val harmony = getSysProp("hw_sc.build.platform.version")
        if (harmony.isNotEmpty()) return "HarmonyOS $harmony".trim()

        val emui = getSysProp("ro.build.version.emui")
        if (emui.isNotEmpty()) return emui

        val oneUi = getSysProp("ro.build.version.oneui")
        if (oneUi.isNotEmpty()) {
            val num = oneUi.toIntOrNull()
            return if (num != null && num >= 10000) "One UI ${num / 10000}.${(num % 10000) / 100}" else "One UI $oneUi"
        }

        val flyme = getSysProp("ro.build.display.id")
        if (flyme.contains("Flyme", ignoreCase = true)) return flyme

        return "Android ${Build.VERSION.RELEASE}"
    }

    // Live delta state for real-time CPU load & network traffic speed
    private var prevCpuTotal = -1L
    private var prevCpuIdle = -1L
    private var prevTrafficTimeMs = 0L
    private var prevRxBytes = -1L
    private var prevTxBytes = -1L

    // Static hardware caches so 1-second polling stays < 8ms
    @Volatile private var cachedCamerasJson: JSONArray? = null
    @Volatile private var cachedGraphicsStaticJson: JSONObject? = null
    @Volatile private var cachedSensorCatalogJson: JSONArray? = null
    @Volatile private var cachedCpuCachesJson: JSONArray? = null
    @Volatile private var cachedDesignCapacityMah: Int? = null
    @Volatile private var designCapChecked = false

    private fun readMemoryInfo(context: Context): Pair<Long, Long> {
        val am = context.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
        val mi = ActivityManager.MemoryInfo()
        am.getMemoryInfo(mi)
        return Pair(mi.totalMem, mi.availMem)
    }

    private fun readDetailedMemory(context: Context): JSONObject {
        val am = context.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
        val mi = ActivityManager.MemoryInfo()
        am.getMemoryInfo(mi)
        val total = mi.totalMem
        val avail = mi.availMem
        val used = (total - avail).coerceAtLeast(0L)
        val mb = 1024.0 * 1024.0
        val gb = 1024.0 * 1024.0 * 1024.0

        val procMap = HashMap<String, Long>()
        try {
            val f = File("/proc/meminfo")
            if (f.canRead()) {
                f.readLines().forEach { line ->
                    val idx = line.indexOf(':')
                    if (idx > 0) {
                        val k = line.substring(0, idx).trim()
                        val vKb = line.substring(idx + 1).trim().split(Regex("\\s+")).firstOrNull()?.toLongOrNull()
                        if (vKb != null) procMap[k] = vKb
                    }
                }
            }
        } catch (_: Exception) {}

        val swapTotalKb = procMap["SwapTotal"] ?: 0L
        val swapFreeKb = procMap["SwapFree"] ?: 0L
        val swapUsedKb = (swapTotalKb - swapFreeKb).coerceAtLeast(0L)

        return JSONObject().apply {
            put("totalGB", (total / gb * 100.0).roundToInt() / 100.0)
            put("availGB", (avail / gb * 100.0).roundToInt() / 100.0)
            put("usedGB", (used / gb * 100.0).roundToInt() / 100.0)
            put("totalMB", (total / mb).roundToInt())
            put("availMB", (avail / mb).roundToInt())
            put("usedMB", (used / mb).roundToInt())
            put("usedPct", if (total > 0) ((used * 100.0) / total).roundToInt() else 0)
            put("lowMemory", mi.lowMemory)
            put("thresholdMB", (mi.threshold / mb).roundToInt())
            put("buffersMB", ((procMap["Buffers"] ?: 0L) / 1024.0).roundToInt())
            put("cachedMB", ((procMap["Cached"] ?: 0L) / 1024.0).roundToInt())
            put("activeMB", ((procMap["Active"] ?: 0L) / 1024.0).roundToInt())
            put("inactiveMB", ((procMap["Inactive"] ?: 0L) / 1024.0).roundToInt())
            put("swapTotalMB", (swapTotalKb / 1024.0).roundToInt())
            put("swapUsedMB", (swapUsedKb / 1024.0).roundToInt())
            put("swapFreeMB", (swapFreeKb / 1024.0).roundToInt())
            put("memoryClassMB", am.memoryClass)
            put("largeMemoryClassMB", am.largeMemoryClass)
            put("isLowRamDevice", am.isLowRamDevice)
        }
    }

    private fun readCpuUsagePct(): Int? {
        try {
            val f = File("/proc/stat")
            if (!f.canRead()) return null
            val firstLine = f.bufferedReader().use { it.readLine() } ?: return null
            if (!firstLine.startsWith("cpu ")) return null
            val nums = firstLine.trim().split(Regex("\\s+")).drop(1).mapNotNull { it.toLongOrNull() }
            if (nums.size < 4) return null
            val idle = nums[3] + (nums.getOrNull(4) ?: 0L)
            val total = nums.sum()
            val prevT = prevCpuTotal
            val prevI = prevCpuIdle
            prevCpuTotal = total
            prevCpuIdle = idle
            if (prevT > 0 && total > prevT) {
                val dt = total - prevT
                val di = (idle - prevI).coerceAtLeast(0L)
                return (((dt - di) * 100.0) / dt).roundToInt().coerceIn(0, 100)
            }
        } catch (_: Exception) {}
        return null
    }

    private fun readCpuCaches(): JSONArray {
        cachedCpuCachesJson?.let { return it }
        val arr = JSONArray()
        try {
            for (idx in 0..5) {
                val base = "/sys/devices/system/cpu/cpu0/cache/index$idx"
                val level = readTextTrim("$base/level")
                val type = readTextTrim("$base/type")
                val size = readTextTrim("$base/size")
                if (level.isEmpty() || size.isEmpty()) continue
                val lineSize = readTextTrim("$base/coherency_line_size")
                val ways = readTextTrim("$base/ways_of_associativity")
                arr.put(JSONObject().apply {
                    put("level", "L$level")
                    put("type", type)
                    put("size", size)
                    put("lineSize", lineSize)
                    put("ways", ways)
                })
            }
        } catch (_: Exception) {}
        cachedCpuCachesJson = arr
        return arr
    }

    private fun readLiveTraffic(): JSONObject {
        val now = SystemClock.elapsedRealtime()
        val rx = try { TrafficStats.getTotalRxBytes() } catch (_: Exception) { TrafficStats.UNSUPPORTED.toLong() }
        val tx = try { TrafficStats.getTotalTxBytes() } catch (_: Exception) { TrafficStats.UNSUPPORTED.toLong() }
        var rxKbps = 0.0
        var txKbps = 0.0
        if (rx >= 0 && tx >= 0 && prevTrafficTimeMs > 0 && now > prevTrafficTimeMs && prevRxBytes >= 0 && prevTxBytes >= 0) {
            val dtSec = (now - prevTrafficTimeMs) / 1000.0
            if (dtSec >= 0.2) {
                rxKbps = ((rx - prevRxBytes).coerceAtLeast(0L) / 1024.0) / dtSec
                txKbps = ((tx - prevTxBytes).coerceAtLeast(0L) / 1024.0) / dtSec
            }
        }
        if (rx >= 0 && tx >= 0) {
            prevTrafficTimeMs = now
            prevRxBytes = rx
            prevTxBytes = tx
        }
        val mb = 1024.0 * 1024.0
        return JSONObject().apply {
            put("rxKBps", (rxKbps * 10.0).roundToInt() / 10.0)
            put("txKBps", (txKbps * 10.0).roundToInt() / 10.0)
            put("totalRxMB", if (rx >= 0) (rx / mb * 10.0).roundToInt() / 10.0 else 0.0)
            put("totalTxMB", if (tx >= 0) (tx / mb * 10.0).roundToInt() / 10.0 else 0.0)
        }
    }

    private fun readDisplaySummary(context: Context): Triple<String, Int, JSONObject> {
        val wm = context.getSystemService(Context.WINDOW_SERVICE) as WindowManager
        @Suppress("DEPRECATION")
        val display: Display? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            try { context.display } catch (_: Exception) { wm.defaultDisplay }
        } else {
            wm.defaultDisplay
        }

        val realMetrics = DisplayMetrics()
        @Suppress("DEPRECATION")
        display?.getRealMetrics(realMetrics)
        val physW = if (realMetrics.widthPixels > 0) realMetrics.widthPixels else context.resources.displayMetrics.widthPixels
        val physH = if (realMetrics.heightPixels > 0) realMetrics.heightPixels else context.resources.displayMetrics.heightPixels
        val density = context.resources.displayMetrics.density
        val densityDpi = context.resources.displayMetrics.densityDpi
        val xdpi = realMetrics.xdpi.takeIf { it > 40f } ?: densityDpi.toFloat()
        val ydpi = realMetrics.ydpi.takeIf { it > 40f } ?: densityDpi.toFloat()
        val inches = hypot((physW / xdpi).toDouble(), (physH / ydpi).toDouble())
        val ppi = hypot(physW.toDouble(), physH.toDouble()) / inches.coerceAtLeast(0.1)

        val longSide = maxOf(physW, physH).toDouble()
        val shortSide = minOf(physW, physH).coerceAtLeast(1).toDouble()
        val aspectRatio = String.format(Locale.US, "%.1f:9", (longSide / shortSide) * 9.0)

        val refreshHz = (display?.refreshRate ?: 60f).roundToInt().coerceAtLeast(30)
        val supportedRates = mutableSetOf<Int>()
        val modesArr = JSONArray()
        display?.supportedModes?.forEach { mode ->
            val hz = mode.refreshRate.roundToInt()
            supportedRates.add(hz)
            modesArr.put("${mode.physicalWidth}×${mode.physicalHeight} @${hz}Hz")
        }

        val hdrList = mutableListOf<String>()
        var hdrMaxNits = 0f
        var hdrAvgNits = 0f
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
            val caps = display?.hdrCapabilities
            @Suppress("DEPRECATION")
            val types = caps?.supportedHdrTypes ?: intArrayOf()
            for (t in types) {
                when (t) {
                    Display.HdrCapabilities.HDR_TYPE_DOLBY_VISION -> hdrList.add("Dolby Vision")
                    Display.HdrCapabilities.HDR_TYPE_HDR10 -> hdrList.add("HDR10")
                    Display.HdrCapabilities.HDR_TYPE_HLG -> hdrList.add("HLG")
                    Display.HdrCapabilities.HDR_TYPE_HDR10_PLUS -> hdrList.add("HDR10+")
                }
            }
            if (caps != null) {
                hdrMaxNits = caps.desiredMaxLuminance
                hdrAvgNits = caps.desiredMaxAverageLuminance
            }
        }
        val wideColor = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            display?.isWideColorGamut == true
        } else false

        val brightnessRaw = try {
            Settings.System.getInt(context.contentResolver, Settings.System.SCREEN_BRIGHTNESS, -1)
        } catch (_: Exception) { -1 }
        val brightnessMode = try {
            Settings.System.getInt(context.contentResolver, Settings.System.SCREEN_BRIGHTNESS_MODE, -1)
        } catch (_: Exception) { -1 }
        val screenTimeoutMs = try {
            Settings.System.getInt(context.contentResolver, Settings.System.SCREEN_OFF_TIMEOUT, -1)
        } catch (_: Exception) { -1 }

        val dispJson = JSONObject().apply {
            put("physWidth", physW)
            put("physHeight", physH)
            put("logicalWidth", (physW / density).roundToInt())
            put("logicalHeight", (physH / density).roundToInt())
            put("density", (density * 100f).roundToInt() / 100.0)
            put("densityDpi", densityDpi)
            put("xdpi", xdpi.roundToInt())
            put("ydpi", ydpi.roundToInt())
            put("ppi", ppi.roundToInt())
            put("sizeInches", (inches * 100.0).roundToInt() / 100.0)
            put("aspectRatio", aspectRatio)
            put("refreshHz", refreshHz)
            put("supportedHz", JSONArray(supportedRates.sorted()))
            put("supportedModes", modesArr)
            put("hdrTypes", JSONArray(hdrList))
            put("hdrMaxNits", if (hdrMaxNits > 1f) hdrMaxNits.roundToInt() else 0)
            put("hdrAvgNits", if (hdrAvgNits > 1f) hdrAvgNits.roundToInt() else 0)
            put("wideColorGamut", wideColor)
            put("brightnessRaw", brightnessRaw)
            put("brightnessMode", when (brightnessMode) {
                Settings.System.SCREEN_BRIGHTNESS_MODE_AUTOMATIC -> "自动亮度"
                Settings.System.SCREEN_BRIGHTNESS_MODE_MANUAL -> "手动亮度"
                else -> "未知"
            })
            put("timeoutSec", if (screenTimeoutMs > 0) screenTimeoutMs / 1000 else -1)
        }

        return Triple("${physW}×${physH}", refreshHz, dispJson)
    }

    @SuppressLint("PrivateApi")
    private fun readDesignBatteryCapacityMah(context: Context): Int? {
        if (designCapChecked) return cachedDesignCapacityMah
        designCapChecked = true
        try {
            val cls = Class.forName("com.android.internal.os.PowerProfile")
            val ctor = cls.getConstructor(Context::class.java)
            val profile = ctor.newInstance(context)
            val method = cls.getMethod("getBatteryCapacity")
            val cap = (method.invoke(profile) as? Double)?.roundToInt()
            if (cap != null && cap in 500..30000) {
                cachedDesignCapacityMah = cap
            }
        } catch (_: Exception) {}
        return cachedDesignCapacityMah
    }

    data class FastBatterySnapshot(
        val levelPct: Int,
        val isCharging: Boolean,
        val statusCode: Int,
        val healthCode: Int,
        val pluggedCode: Int,
        val technology: String,
        val voltageMv: Int,
        val currentMa: Int?,
        val absCurrentMa: Int?,
        val powerW: Double?,
        val tempC: Double?,
        val readChannel: String
    )

    @Volatile private var sysfsBatScanned = false
    @Volatile private var sysfsVoltPath: String? = null
    @Volatile private var sysfsCurrPath: String? = null
    @Volatile private var sysfsTempPath: String? = null

    private fun probeBatterySysfsPaths() {
        if (sysfsBatScanned) return
        sysfsBatScanned = true
        val voltCandidates = arrayOf(
            "/sys/class/power_supply/battery/voltage_now",
            "/sys/class/power_supply/bms/voltage_now",
            "/sys/class/power_supply/max170xx_battery/voltage_now",
            "/sys/class/power_supply/Battery/voltage_now"
        )
        val currCandidates = arrayOf(
            "/sys/class/power_supply/battery/current_now",
            "/sys/class/power_supply/bms/current_now",
            "/sys/class/power_supply/max170xx_battery/current_now",
            "/sys/class/power_supply/Battery/current_now"
        )
        val tempCandidates = arrayOf(
            "/sys/class/power_supply/battery/temp",
            "/sys/class/power_supply/bms/temp",
            "/sys/class/power_supply/Battery/temp"
        )
        sysfsVoltPath = voltCandidates.firstOrNull { readTextTrim(it).toLongOrNull() != null }
        sysfsCurrPath = currCandidates.firstOrNull { readTextTrim(it).toLongOrNull() != null }
        sysfsTempPath = tempCandidates.firstOrNull { readTextTrim(it).toLongOrNull() != null }
    }

    private fun normalizeCurrentMa(raw: Long, isCharging: Boolean): Int {
        val a = abs(raw)
        // Standard Android Health HAL & Linux power_supply report microamps (uA).
        // Rare legacy devices report milliamps (mA) directly.
        // Discharging > 6A (>23W battery drain) is impossible on phones -> definitely uA.
        // Charging > 25A is impossible -> definitely uA.
        val isMicroAmps = if (isCharging) (a > 25_000L) else (a > 6_000L)
        return (if (isMicroAmps) raw / 1000L else raw).toInt()
    }

    /**
     * Fast real-time battery reader shared by Hardware Inspector & Floating Overlay.
     * Prefers direct kernel /sys/class/power_supply/ nodes (bypasses sticky ACTION_BATTERY_CHANGED delay)
     * and falls back seamlessly to BatteryManager when SELinux restricts sysfs.
     */
    fun readFastBatterySnapshot(context: Context): FastBatterySnapshot {
        probeBatterySysfsPaths()
        val intent = context.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
        val level = intent?.getIntExtra(BatteryManager.EXTRA_LEVEL, -1) ?: -1
        val scale = intent?.getIntExtra(BatteryManager.EXTRA_SCALE, 100) ?: 100
        val pct = if (level >= 0 && scale > 0) (level * 100 / scale) else -1
        val statusCode = intent?.getIntExtra(BatteryManager.EXTRA_STATUS, -1) ?: -1
        val healthCode = intent?.getIntExtra(BatteryManager.EXTRA_HEALTH, -1) ?: -1
        val pluggedCode = intent?.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) ?: 0
        val tech = intent?.getStringExtra(BatteryManager.EXTRA_TECHNOLOGY) ?: ""
        val isCharging = statusCode == BatteryManager.BATTERY_STATUS_CHARGING

        var usedSysfsVolt = false
        var usedSysfsCurr = false

        // 1. Voltage (mV): try direct sysfs first, else sticky broadcast
        var voltageMv = -1
        sysfsVoltPath?.let { path ->
            val rawV = readTextTrim(path).toLongOrNull()
            if (rawV != null && rawV > 0L) {
                val mv = when {
                    rawV > 100_000L -> (rawV / 1000L).toInt() // uV -> mV
                    rawV in 2000L..20000L -> rawV.toInt()     // already mV
                    else -> -1
                }
                if (mv in 2000..20000) {
                    voltageMv = mv
                    usedSysfsVolt = true
                }
            }
        }
        if (voltageMv <= 0) {
            voltageMv = intent?.getIntExtra(BatteryManager.EXTRA_VOLTAGE, -1) ?: -1
        }

        // 2. Current (mA): try direct sysfs first, else BatteryManager Health HAL
        var currentMa: Int? = null
        sysfsCurrPath?.let { path ->
            val rawI = readTextTrim(path).toLongOrNull()
            if (rawI != null && rawI != 0L) {
                currentMa = normalizeCurrentMa(rawI, isCharging)
                usedSysfsCurr = true
            }
        }
        if (currentMa == null) {
            val bm = context.getSystemService(Context.BATTERY_SERVICE) as? BatteryManager
            val rawUa = try {
                bm?.getIntProperty(BatteryManager.BATTERY_PROPERTY_CURRENT_NOW) ?: Int.MIN_VALUE
            } catch (_: Exception) { Int.MIN_VALUE }
            if (rawUa != Int.MIN_VALUE && rawUa != 0) {
                currentMa = normalizeCurrentMa(rawUa.toLong(), isCharging)
            }
        }

        // 3. Temperature (℃): try direct sysfs first, else sticky broadcast
        var tempC: Double? = null
        sysfsTempPath?.let { path ->
            val rawT = readTextTrim(path).toDoubleOrNull()
            if (rawT != null) {
                val c = when {
                    rawT > 1000.0 -> rawT / 1000.0
                    rawT > 100.0 -> rawT / 10.0
                    else -> rawT
                }
                if (c in -10.0..100.0) tempC = (c * 10.0).roundToInt() / 10.0
            }
        }
        if (tempC == null) {
            val tempTenths = intent?.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, Int.MIN_VALUE) ?: Int.MIN_VALUE
            if (tempTenths != Int.MIN_VALUE) tempC = tempTenths / 10.0
        }

        val absMa = currentMa?.let { abs(it) }
        val powerW = if (absMa != null && voltageMv > 0) {
            ((absMa * (voltageMv / 1000.0)) / 1000.0 * 10.0).roundToInt() / 10.0
        } else null

        val channel = when {
            usedSysfsVolt && usedSysfsCurr -> "sysfs 内核直读 (电压+电流)"
            usedSysfsVolt -> "sysfs 电压直读 + Health HAL"
            usedSysfsCurr -> "sysfs 电流直读 + 系统广播"
            else -> "Android Health HAL (SELinux受限)"
        }

        return FastBatterySnapshot(
            levelPct = pct,
            isCharging = isCharging,
            statusCode = statusCode,
            healthCode = healthCode,
            pluggedCode = pluggedCode,
            technology = tech,
            voltageMv = voltageMv,
            currentMa = currentMa,
            absCurrentMa = absMa,
            powerW = powerW,
            tempC = tempC,
            readChannel = channel
        )
    }

    fun readBatteryInfo(context: Context): JSONObject {
        val snap = readFastBatterySnapshot(context)
        val pct = snap.levelPct
        val tempC = snap.tempC
        val voltageMv = snap.voltageMv
        val currentMa = snap.currentMa
        val powerW = snap.powerW
        val statusCode = snap.statusCode
        val healthCode = snap.healthCode
        val pluggedCode = snap.pluggedCode
        val tech = snap.technology

        val bm = context.getSystemService(Context.BATTERY_SERVICE) as? BatteryManager
        val rawAvgUa = try {
            bm?.getIntProperty(BatteryManager.BATTERY_PROPERTY_CURRENT_AVERAGE) ?: Int.MIN_VALUE
        } catch (_: Exception) { Int.MIN_VALUE }
        val avgCurrentMa = if (rawAvgUa != Int.MIN_VALUE && rawAvgUa != 0) {
            normalizeCurrentMa(rawAvgUa.toLong(), snap.isCharging)
        } else null

        val chargeUah = try {
            bm?.getIntProperty(BatteryManager.BATTERY_PROPERTY_CHARGE_COUNTER) ?: -1
        } catch (_: Exception) { -1 }
        val remainMah = if (chargeUah > 10000) chargeUah / 1000 else null
        val estFullMah = if (remainMah != null && pct in 5..100) ((remainMah * 100.0) / pct).roundToInt() else null
        val designMah = readDesignBatteryCapacityMah(context)

        val chargeTimeRemainMin = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            try {
                val ms = bm?.computeChargeTimeRemaining() ?: -1L
                if (ms > 0) (ms / 60000L).toInt() else null
            } catch (_: Exception) { null }
        } else null

        val pm = context.getSystemService(Context.POWER_SERVICE) as? PowerManager
        val thermalStatusStr = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            when (pm?.currentThermalStatus) {
                PowerManager.THERMAL_STATUS_NONE -> "正常 (无降频)"
                PowerManager.THERMAL_STATUS_LIGHT -> "轻度温升"
                PowerManager.THERMAL_STATUS_MODERATE -> "中度发热 (温和控频)"
                PowerManager.THERMAL_STATUS_SEVERE -> "严重过热 (性能降频)"
                PowerManager.THERMAL_STATUS_CRITICAL -> "危急高温"
                PowerManager.THERMAL_STATUS_EMERGENCY -> "紧急热保护"
                PowerManager.THERMAL_STATUS_SHUTDOWN -> "触发关机保护"
                else -> "未知"
            }
        } else "Android 10+ 支持"
        val powerSaveMode = pm?.isPowerSaveMode == true

        val statusStr = when (statusCode) {
            BatteryManager.BATTERY_STATUS_CHARGING -> "充电中"
            BatteryManager.BATTERY_STATUS_DISCHARGING -> "放电中"
            BatteryManager.BATTERY_STATUS_FULL -> "已充满"
            BatteryManager.BATTERY_STATUS_NOT_CHARGING -> "未充电"
            else -> "未知"
        }
        val pluggedStr = when (pluggedCode) {
            BatteryManager.BATTERY_PLUGGED_AC -> "电源适配器"
            BatteryManager.BATTERY_PLUGGED_USB -> "USB"
            BatteryManager.BATTERY_PLUGGED_WIRELESS -> "无线充电"
            else -> "电池供电"
        }
        val healthStr = when (healthCode) {
            BatteryManager.BATTERY_HEALTH_GOOD -> "良好"
            BatteryManager.BATTERY_HEALTH_OVERHEAT -> "过热"
            BatteryManager.BATTERY_HEALTH_DEAD -> "老化"
            BatteryManager.BATTERY_HEALTH_OVER_VOLTAGE -> "过压"
            BatteryManager.BATTERY_HEALTH_COLD -> "低温"
            else -> "未知"
        }

        return JSONObject().apply {
            put("levelPct", pct)
            put("tempC", tempC ?: JSONObject.NULL)
            put("voltageMv", voltageMv)
            put("currentMa", currentMa ?: JSONObject.NULL)
            put("avgCurrentMa", avgCurrentMa ?: JSONObject.NULL)
            put("powerW", powerW ?: JSONObject.NULL)
            put("remainMah", remainMah ?: JSONObject.NULL)
            put("estFullMah", estFullMah ?: JSONObject.NULL)
            put("designMah", designMah ?: JSONObject.NULL)
            put("chargeTimeRemainMin", chargeTimeRemainMin ?: JSONObject.NULL)
            put("status", statusStr)
            put("plugged", pluggedStr)
            put("health", healthStr)
            put("technology", tech)
            put("thermalStatus", thermalStatusStr)
            put("powerSaveMode", powerSaveMode)
            put("readChannel", snap.readChannel)
        }
    }

    fun readLiveBatteryTempC(context: Context): Double? {
        return readFastBatterySnapshot(context).tempC
    }

    private fun readStorageInfo(): JSONObject {
        val gb = 1024.0 * 1024.0 * 1024.0
        fun statDir(path: String): JSONObject? {
            return try {
                val stat = StatFs(path)
                val total = stat.totalBytes
                val avail = stat.availableBytes
                val used = (total - avail).coerceAtLeast(0L)
                if (total <= 0L) return null
                JSONObject().apply {
                    put("path", path)
                    put("totalGB", (total / gb * 10.0).roundToInt() / 10.0)
                    put("usedGB", (used / gb * 10.0).roundToInt() / 10.0)
                    put("availGB", (avail / gb * 10.0).roundToInt() / 10.0)
                    put("usedPct", ((used * 100.0) / total).roundToInt())
                    put("blockSizeB", stat.blockSizeLong)
                }
            } catch (_: Exception) { null }
        }

        val dataObj = statDir(Environment.getDataDirectory().path) ?: JSONObject()
        val sysObj = statDir(Environment.getRootDirectory().path)
        val bootDev = getSysProp("ro.boot.bootdevice")
        val storageBus = when {
            bootDev.contains("ufshc", ignoreCase = true) || bootDev.contains("ufs", ignoreCase = true) -> "UFS 闪存 ($bootDev)"
            bootDev.contains("sdhci", ignoreCase = true) || bootDev.contains("mmc", ignoreCase = true) -> "eMMC 闪存 ($bootDev)"
            File("/sys/block/sda").exists() -> "UFS / SCSI 块设备"
            File("/sys/block/mmcblk0").exists() -> "eMMC 块设备"
            else -> bootDev.ifEmpty { "未知" }
        }

        return dataObj.apply {
            put("busHint", storageBus)
            if (sysObj != null) put("systemPartition", sysObj)
        }
    }

    private fun readThermalZones(): JSONArray {
        val arr = JSONArray()
        for (i in 0 until 48) {
            val type = readTextTrim("/sys/class/thermal/thermal_zone$i/type")
            val tempStr = readTextTrim("/sys/class/thermal/thermal_zone$i/temp")
            val raw = tempStr.toDoubleOrNull() ?: continue
            val c = when {
                raw > 1000.0 -> raw / 1000.0
                raw > 150.0 -> raw / 10.0
                else -> raw
            }
            if (c in 5.0..120.0 && type.isNotEmpty()) {
                arr.put(JSONObject().apply {
                    put("name", type)
                    put("tempC", (c * 10.0).roundToInt() / 10.0)
                })
            }
            if (arr.length() >= 24) break
        }
        return arr
    }

    private fun readCameraSummary(context: Context): JSONArray {
        cachedCamerasJson?.let { return it }
        val arr = JSONArray()
        try {
            val cm = context.getSystemService(Context.CAMERA_SERVICE) as? CameraManager ?: return arr
            for (id in cm.cameraIdList) {
                try {
                    val ch = cm.getCameraCharacteristics(id)
                    val facing = when (ch.get(CameraCharacteristics.LENS_FACING)) {
                        CameraCharacteristics.LENS_FACING_BACK -> "后置"
                        CameraCharacteristics.LENS_FACING_FRONT -> "前置"
                        CameraCharacteristics.LENS_FACING_EXTERNAL -> "外置"
                        else -> "未知"
                    }
                    val map = ch.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)
                    val jpegSizes = map?.getOutputSizes(ImageFormat.JPEG)
                    val maxSize = jpegSizes?.maxByOrNull { it.width.toLong() * it.height.toLong() }
                    val mp = if (maxSize != null) {
                        ((maxSize.width.toDouble() * maxSize.height.toDouble()) / 1_000_000.0 * 10.0).roundToInt() / 10.0
                    } else 0.0
                    val apertures = ch.get(CameraCharacteristics.LENS_INFO_AVAILABLE_APERTURES)
                    val focals = ch.get(CameraCharacteristics.LENS_INFO_AVAILABLE_FOCAL_LENGTHS)
                    val sensorSize = ch.get(CameraCharacteristics.SENSOR_INFO_PHYSICAL_SIZE)
                    val pixelArray = ch.get(CameraCharacteristics.SENSOR_INFO_PIXEL_ARRAY_SIZE)
                    val oisModes = ch.get(CameraCharacteristics.LENS_INFO_AVAILABLE_OPTICAL_STABILIZATION)
                    val hasOis = oisModes?.any { it == CameraCharacteristics.LENS_OPTICAL_STABILIZATION_MODE_ON } == true
                    val caps = ch.get(CameraCharacteristics.REQUEST_AVAILABLE_CAPABILITIES)
                    val hasRaw = caps?.any { it == CameraCharacteristics.REQUEST_AVAILABLE_CAPABILITIES_RAW } == true
                    val hasFlash = ch.get(CameraCharacteristics.FLASH_INFO_AVAILABLE) == true
                    val maxZoom = ch.get(CameraCharacteristics.SCALER_AVAILABLE_MAX_DIGITAL_ZOOM) ?: 1f
                    val hwLevel = when (ch.get(CameraCharacteristics.INFO_SUPPORTED_HARDWARE_LEVEL)) {
                        CameraCharacteristics.INFO_SUPPORTED_HARDWARE_LEVEL_3 -> "LEVEL_3"
                        CameraCharacteristics.INFO_SUPPORTED_HARDWARE_LEVEL_FULL -> "FULL"
                        CameraCharacteristics.INFO_SUPPORTED_HARDWARE_LEVEL_LIMITED -> "LIMITED"
                        CameraCharacteristics.INFO_SUPPORTED_HARDWARE_LEVEL_LEGACY -> "LEGACY"
                        else -> "EXTERNAL"
                    }

                    // 35mm equivalent focal length & pixel pitch (um)
                    val equiv35mm = if (focals != null && focals.isNotEmpty() && sensorSize != null && sensorSize.width > 0f && sensorSize.height > 0f) {
                        val diag = hypot(sensorSize.width.toDouble(), sensorSize.height.toDouble())
                        if (diag > 0.5) ((focals[0] * (43.27 / diag)).roundToInt()) else 0
                    } else 0
                    val pixelUm = if (sensorSize != null && pixelArray != null && pixelArray.width > 0) {
                        ((sensorSize.width * 1000.0 / pixelArray.width) * 100.0).roundToInt() / 100.0
                    } else 0.0

                    arr.put(JSONObject().apply {
                        put("id", id)
                        put("facing", facing)
                        put("mp", mp)
                        put("maxRes", if (maxSize != null) "${maxSize.width}×${maxSize.height}" else "")
                        put("aperture", if (apertures != null && apertures.isNotEmpty()) String.format(Locale.US, "f/%.2f", apertures[0]) else "")
                        put("focalMm", if (focals != null && focals.isNotEmpty()) String.format(Locale.US, "%.1fmm", focals[0]) else "")
                        put("equiv35mm", equiv35mm)
                        put("sensorMm", if (sensorSize != null) String.format(Locale.US, "%.1f×%.1fmm", sensorSize.width, sensorSize.height) else "")
                        put("pixelUm", pixelUm)
                        put("hwLevel", hwLevel)
                        put("maxZoom", (maxZoom * 10f).roundToInt() / 10.0)
                        put("flash", hasFlash)
                        put("ois", hasOis)
                        put("raw", hasRaw)
                    })
                } catch (_: Exception) {}
                if (arr.length() >= 12) break
            }
        } catch (_: Exception) {}
        cachedCamerasJson = arr
        return arr
    }

    private fun readWidevineDrm(): JSONObject {
        val out = JSONObject()
        val widevineUuid = UUID(-0x121074568629b532L, -0x5c37d8232ae2de13L)
        var drm: MediaDrm? = null
        try {
            if (!MediaDrm.isCryptoSchemeSupported(widevineUuid)) {
                out.put("supported", false)
                return out
            }
            drm = MediaDrm(widevineUuid)
            out.put("supported", true)
            out.put("securityLevel", try { drm.getPropertyString("securityLevel") } catch (_: Exception) { "未知" })
            out.put("vendor", try { drm.getPropertyString(MediaDrm.PROPERTY_VENDOR) } catch (_: Exception) { "" })
            out.put("version", try { drm.getPropertyString(MediaDrm.PROPERTY_VERSION) } catch (_: Exception) { "" })
            out.put("maxHdcp", try { drm.getPropertyString("maxHdcpLevel") } catch (_: Exception) { "" })
            out.put("systemId", try { drm.getPropertyString("systemId") } catch (_: Exception) { "" })
        } catch (_: Exception) {
            out.put("supported", false)
        } finally {
            try {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                    drm?.close()
                } else {
                    @Suppress("DEPRECATION")
                    drm?.release()
                }
            } catch (_: Exception) {}
        }
        return out
    }

    private fun readGraphicsAndCodecs(context: Context): JSONObject {
        cachedGraphicsStaticJson?.let { return it }
        val am = context.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
        val glesVersion = am.deviceConfigurationInfo.glEsVersion ?: "Unknown"
        val pm = context.packageManager

        var vulkanVer = "不支持"
        var vulkanLevel = -1
        var vulkanDeqp = ""
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
            val features = pm.systemAvailableFeatures
            for (f in features) {
                if (f.name == PackageManager.FEATURE_VULKAN_HARDWARE_VERSION) {
                    val v = f.version
                    val major = (v shr 22) and 0x3FF
                    val minor = (v shr 12) and 0x3FF
                    val patch = v and 0xFFF
                    vulkanVer = "Vulkan $major.$minor.$patch"
                } else if (f.name == PackageManager.FEATURE_VULKAN_HARDWARE_LEVEL) {
                    vulkanLevel = f.version
                } else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R && f.name == PackageManager.FEATURE_VULKAN_DEQP_LEVEL) {
                    val v = f.version
                    val yr = (v shr 16) and 0xFFFF
                    val mo = (v shr 8) and 0xFF
                    val dy = v and 0xFF
                    vulkanDeqp = String.format(Locale.US, "%04d-%02d-%02d", yr, mo, dy)
                }
            }
        }

        val codecTargets = listOf(
            "H.264 (AVC)" to "video/avc",
            "H.265 (HEVC)" to "video/hevc",
            "VP8" to "video/x-vnd.on2.vp8",
            "VP9" to "video/x-vnd.on2.vp9",
            "AV1" to "video/av01",
            "MPEG-4" to "video/mp4v-es"
        )
        val hwDec = JSONObject()
        val hwEnc = JSONObject()
        val hwCodecNames = JSONArray()
        try {
            val allCodecs = MediaCodecList(MediaCodecList.REGULAR_CODECS).codecInfos
            for ((label, mime) in codecTargets) {
                var dec = false
                var enc = false
                for (info in allCodecs) {
                    if (!info.supportedTypes.any { it.equals(mime, ignoreCase = true) }) continue
                    val isHw = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                        info.isHardwareAccelerated
                    } else {
                        val n = info.name.lowercase()
                        !n.startsWith("omx.google.") && !n.startsWith("c2.android.") && !n.contains("sw")
                    }
                    if (isHw) {
                        if (info.isEncoder) enc = true else dec = true
                        if (hwCodecNames.length() < 16) {
                            hwCodecNames.put("${info.name} (${if (info.isEncoder) "编" else "解"} · $label)")
                        }
                    }
                }
                hwDec.put(label, dec)
                hwEnc.put(label, enc)
            }
        } catch (_: Exception) {}

        val audioMgr = context.getSystemService(Context.AUDIO_SERVICE) as? AudioManager
        val sampleRate = audioMgr?.getProperty(AudioManager.PROPERTY_OUTPUT_SAMPLE_RATE) ?: ""
        val framesPerBuf = audioMgr?.getProperty(AudioManager.PROPERTY_OUTPUT_FRAMES_PER_BUFFER) ?: ""
        val lowLatencyAudio = pm.hasSystemFeature(PackageManager.FEATURE_AUDIO_LOW_LATENCY)
        val proAudio = pm.hasSystemFeature(PackageManager.FEATURE_AUDIO_PRO)

        val (glVendor, glRenderer) = queryEglRendererInfo()
        val widevineObj = readWidevineDrm()
        val res = JSONObject().apply {
            put("gpuRenderer", glRenderer)
            put("gpuVendor", glVendor)
            put("glesVersion", "OpenGL ES $glesVersion")
            put("glesNativeVersion", "OpenGL ES $glesVersion")
            put("vulkanVersion", vulkanVer)
            put("vulkanLevel", vulkanLevel)
            put("vulkanDeqp", vulkanDeqp)
            put("widevine", widevineObj)
            put("widevineLevel", widevineObj.optString("securityLevel", ""))
            put("hwVideoDecode", hwDec)
            put("hwVideoEncode", hwEnc)
            put("hwCodecNames", hwCodecNames)
            put("audio", JSONObject().apply {
                put("sampleRateHz", sampleRate)
                put("framesPerBuffer", framesPerBuf)
                put("lowLatency", lowLatencyAudio)
                put("proAudio", proAudio)
            })
        }
        cachedGraphicsStaticJson = res
        return res
    }

    @Volatile
    private var cachedGlInfo: Pair<String, String>? = null

    fun queryEglRendererInfo(): Pair<String, String> {
        cachedGlInfo?.let { return it }
        var vendor = ""
        var renderer = ""
        var dpy: EGLDisplay = EGL14.EGL_NO_DISPLAY
        var ctx: EGLContext = EGL14.EGL_NO_CONTEXT
        var surf: EGLSurface = EGL14.EGL_NO_SURFACE
        val prevDpy = EGL14.eglGetCurrentDisplay()
        val prevDraw = EGL14.eglGetCurrentSurface(EGL14.EGL_DRAW)
        val prevRead = EGL14.eglGetCurrentSurface(EGL14.EGL_READ)
        val prevCtx = EGL14.eglGetCurrentContext()
        try {
            dpy = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY)
            if (dpy != EGL14.EGL_NO_DISPLAY) {
                val vers = IntArray(2)
                if (EGL14.eglInitialize(dpy, vers, 0, vers, 1)) {
                    val cfgAttr = intArrayOf(
                        EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT,
                        EGL14.EGL_SURFACE_TYPE, EGL14.EGL_PBUFFER_BIT,
                        EGL14.EGL_RED_SIZE, 8, EGL14.EGL_GREEN_SIZE, 8,
                        EGL14.EGL_BLUE_SIZE, 8, EGL14.EGL_ALPHA_SIZE, 8,
                        EGL14.EGL_NONE
                    )
                    val configs = arrayOfNulls<EGLConfig>(1)
                    val numCfg = IntArray(1)
                    if (EGL14.eglChooseConfig(dpy, cfgAttr, 0, configs, 0, 1, numCfg, 0) && numCfg[0] > 0 && configs[0] != null) {
                        val ctxAttr = intArrayOf(EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, EGL14.EGL_NONE)
                        ctx = EGL14.eglCreateContext(dpy, configs[0], EGL14.EGL_NO_CONTEXT, ctxAttr, 0)
                        val surfAttr = intArrayOf(EGL14.EGL_WIDTH, 1, EGL14.EGL_HEIGHT, 1, EGL14.EGL_NONE)
                        surf = EGL14.eglCreatePbufferSurface(dpy, configs[0], surfAttr, 0)
                        if (ctx != EGL14.EGL_NO_CONTEXT && surf != EGL14.EGL_NO_SURFACE &&
                            EGL14.eglMakeCurrent(dpy, surf, surf, ctx)) {
                            vendor = GLES20.glGetString(GLES20.GL_VENDOR)?.trim().orEmpty()
                            renderer = GLES20.glGetString(GLES20.GL_RENDERER)?.trim().orEmpty()
                        }
                    }
                }
            }
        } catch (_: Exception) {
        } finally {
            try {
                if (dpy != EGL14.EGL_NO_DISPLAY) {
                    EGL14.eglMakeCurrent(dpy, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT)
                    if (surf != EGL14.EGL_NO_SURFACE) EGL14.eglDestroySurface(dpy, surf)
                    if (ctx != EGL14.EGL_NO_CONTEXT) EGL14.eglDestroyContext(dpy, ctx)
                    if (prevDpy != EGL14.EGL_NO_DISPLAY && prevCtx != EGL14.EGL_NO_CONTEXT) {
                        EGL14.eglMakeCurrent(prevDpy, prevDraw, prevRead, prevCtx)
                    }
                }
            } catch (_: Exception) {}
        }
        val pair = Pair(vendor, renderer)
        if (vendor.isNotBlank() || renderer.isNotBlank()) cachedGlInfo = pair
        return pair
    }

    private fun readLocalIps(): Pair<String, String> {
        var ipv4 = ""
        var ipv6 = ""
        try {
            val ifaces = NetworkInterface.getNetworkInterfaces() ?: return Pair("", "")
            while (ifaces.hasMoreElements()) {
                val nif = ifaces.nextElement()
                if (!nif.isUp || nif.isLoopback) continue
                val addrs = nif.inetAddresses
                while (addrs.hasMoreElements()) {
                    val addr = addrs.nextElement()
                    if (addr.isLoopbackAddress) continue
                    when (addr) {
                        is Inet4Address -> if (ipv4.isEmpty()) ipv4 = addr.hostAddress ?: ""
                        is Inet6Address -> if (ipv6.isEmpty() && !addr.isLinkLocalAddress) {
                            ipv6 = (addr.hostAddress ?: "").substringBefore('%')
                        }
                    }
                }
            }
        } catch (_: Exception) {}
        return Pair(ipv4, ipv6)
    }

    private fun readConnectivityInfo(context: Context): JSONObject {
        val pm = context.packageManager
        val cm = context.getSystemService(Context.CONNECTIVITY_SERVICE) as? ConnectivityManager
        var netType = "未连接"
        var downMbps = 0
        var upMbps = 0
        var isMetered = false
        var isValidated = false
        try {
            val active = cm?.activeNetwork
            val caps = active?.let { cm.getNetworkCapabilities(it) }
            if (caps != null) {
                netType = when {
                    caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) -> "Wi-Fi"
                    caps.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR) -> "移动蜂窝网络"
                    caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET) -> "有线以太网"
                    caps.hasTransport(NetworkCapabilities.TRANSPORT_VPN) -> "VPN 隧道"
                    else -> "其他网络"
                }
                downMbps = (caps.linkDownstreamBandwidthKbps / 1000.0).roundToInt()
                upMbps = (caps.linkUpstreamBandwidthKbps / 1000.0).roundToInt()
                isMetered = !caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED)
                isValidated = caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)
            }
        } catch (_: Exception) {}

        val (ipv4, ipv6) = readLocalIps()
        val traffic = readLiveTraffic()

        val features = JSONObject().apply {
            put("NFC", pm.hasSystemFeature(PackageManager.FEATURE_NFC))
            put("NFC HCE 模拟卡", pm.hasSystemFeature(PackageManager.FEATURE_NFC_HOST_CARD_EMULATION))
            put("蓝牙 BLE", pm.hasSystemFeature(PackageManager.FEATURE_BLUETOOTH_LE))
            put("Wi-Fi Direct", pm.hasSystemFeature(PackageManager.FEATURE_WIFI_DIRECT))
            put("Wi-Fi Aware", if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) pm.hasSystemFeature(PackageManager.FEATURE_WIFI_AWARE) else false)
            put("指纹识别", pm.hasSystemFeature(PackageManager.FEATURE_FINGERPRINT))
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                put("人脸识别", pm.hasSystemFeature(PackageManager.FEATURE_FACE))
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                put("UWB 超宽带", pm.hasSystemFeature(PackageManager.FEATURE_UWB))
            }
            put("USB Host (OTG)", pm.hasSystemFeature(PackageManager.FEATURE_USB_HOST))
            put("红外遥控", pm.hasSystemFeature(PackageManager.FEATURE_CONSUMER_IR))
            put("GPS 定位", pm.hasSystemFeature(PackageManager.FEATURE_LOCATION_GPS))
            put("Vulkan 计算", if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) pm.hasSystemFeature(PackageManager.FEATURE_VULKAN_HARDWARE_COMPUTE) else false)
        }

        return JSONObject().apply {
            put("activeType", netType)
            put("downMbps", downMbps)
            put("upMbps", upMbps)
            put("isMetered", isMetered)
            put("isValidated", isValidated)
            put("ipv4", ipv4)
            put("ipv6", ipv6)
            put("traffic", traffic)
            put("features", features)
        }
    }

    private fun readSensorSummary(context: Context): JSONObject {
        val sm = context.getSystemService(Context.SENSOR_SERVICE) as? SensorManager
        val list = sm?.getSensorList(Sensor.TYPE_ALL) ?: emptyList()
        fun has(type: Int): Boolean = sm?.getDefaultSensor(type) != null
        val keyFlags = JSONObject().apply {
            put("加速度计", has(Sensor.TYPE_ACCELEROMETER))
            put("陀螺仪", has(Sensor.TYPE_GYROSCOPE))
            put("磁力计(指南针)", has(Sensor.TYPE_MAGNETIC_FIELD))
            put("光线传感器", has(Sensor.TYPE_LIGHT))
            put("距离传感器", has(Sensor.TYPE_PROXIMITY))
            put("气压计", has(Sensor.TYPE_PRESSURE))
            put("重力传感器", has(Sensor.TYPE_GRAVITY))
            put("线性加速度", has(Sensor.TYPE_LINEAR_ACCELERATION))
            put("旋转矢量", has(Sensor.TYPE_ROTATION_VECTOR))
            put("计步器", has(Sensor.TYPE_STEP_COUNTER))
            put("环境温度", has(Sensor.TYPE_AMBIENT_TEMPERATURE))
            put("相对湿度", has(Sensor.TYPE_RELATIVE_HUMIDITY))
        }

        val catalog = cachedSensorCatalogJson ?: JSONArray().also { arr ->
            for (s in list.take(64)) {
                arr.put(JSONObject().apply {
                    put("name", s.name ?: "")
                    put("vendor", s.vendor ?: "")
                    put("powerMa", (s.power * 100.0).roundToInt() / 100.0)
                    put("maxRange", (s.maximumRange * 100.0).roundToInt() / 100.0)
                    put("minDelayUs", s.minDelay)
                })
            }
            cachedSensorCatalogJson = arr
        }

        return JSONObject().apply {
            put("totalCount", list.size)
            put("flags", keyFlags)
            put("live", LiveSensorMonitor.snapshotJson())
            put("catalog", catalog)
        }
    }

    /**
     * Reads real-time GPU frequency (MHz), peak freq, governor, and utilization % from
     * Qualcomm Adreno KGSL, MediaTek Mali/GED, Unisoc/Exynos devfreq sysfs nodes (read-only).
     */
    fun readLiveGpuMetrics(): JSONObject {
        fun parseFreqMhz(raw: String): Int? {
            val v = raw.trim().split(Regex("\\s+")).firstOrNull()?.toLongOrNull() ?: return null
            if (v <= 0L) return null
            return when {
                v > 10_000_000L -> (v / 1_000_000L).toInt() // Hz -> MHz
                v > 10_000L -> (v / 1_000L).toInt()         // kHz -> MHz
                else -> v.toInt()                            // already MHz
            }
        }

        var curMhz: Int? = null
        var maxMhz: Int? = null
        var minMhz: Int? = null
        var loadPct: Int? = null
        var gov = ""
        var source = ""

        // 1. Qualcomm Adreno (KGSL)
        val kgslCur = parseFreqMhz(readTextTrim("/sys/class/kgsl/kgsl-3d0/gpuclk"))
            ?: parseFreqMhz(readTextTrim("/sys/class/kgsl/kgsl-3d0/devfreq/cur_freq"))
        if (kgslCur != null) {
            curMhz = kgslCur
            maxMhz = parseFreqMhz(readTextTrim("/sys/class/kgsl/kgsl-3d0/max_gpuclk"))
                ?: parseFreqMhz(readTextTrim("/sys/class/kgsl/kgsl-3d0/devfreq/max_freq"))
            minMhz = parseFreqMhz(readTextTrim("/sys/class/kgsl/kgsl-3d0/devfreq/min_freq"))
            gov = readTextTrim("/sys/class/kgsl/kgsl-3d0/devfreq/governor")
            source = "Adreno KGSL"
        }
        val busyPctStr = readTextTrim("/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage")
            .replace("%", "").trim()
        busyPctStr.toIntOrNull()?.let { loadPct = it.coerceIn(0, 100) }
        if (loadPct == null) {
            val gpubusy = readTextTrim("/sys/class/kgsl/kgsl-3d0/gpubusy").split(Regex("\\s+")).mapNotNull { it.toLongOrNull() }
            if (gpubusy.size >= 2 && gpubusy[1] > 0L) {
                loadPct = ((gpubusy[0] * 100.0) / gpubusy[1]).roundToInt().coerceIn(0, 100)
            }
        }

        // 2. MediaTek GED / ARM Mali / Unisoc utilization & frequency
        if (loadPct == null) {
            val mtkLoad = readTextTrim("/sys/module/ged/parameters/gpu_loading").toIntOrNull()
                ?: readTextTrim("/sys/class/misc/mali0/device/utilization").toIntOrNull()
                ?: readTextTrim("/sys/class/misc/mali0/device/utilisation").toIntOrNull()
                ?: readTextTrim("/sys/kernel/gpu/gpu_busy").replace("%", "").trim().toIntOrNull()
            if (mtkLoad != null && mtkLoad in 0..100) loadPct = mtkLoad
        }
        if (curMhz == null) {
            val maliCur = parseFreqMhz(readTextTrim("/sys/class/misc/mali0/device/cur_freq"))
                ?: parseFreqMhz(readTextTrim("/sys/class/misc/mali0/device/clock_rate"))
                ?: parseFreqMhz(readTextTrim("/sys/class/misc/mali0/device/gpu_freq"))
                ?: parseFreqMhz(readTextTrim("/sys/class/misc/mali0/device/gpu_cur_freq"))
                ?: parseFreqMhz(readTextTrim("/sys/kernel/gpu/gpu_clock"))
            if (maliCur != null) {
                curMhz = maliCur
                maxMhz = parseFreqMhz(readTextTrim("/sys/class/misc/mali0/device/max_freq"))
                    ?: parseFreqMhz(readTextTrim("/sys/kernel/gpu/gpu_max_clock"))
                minMhz = parseFreqMhz(readTextTrim("/sys/class/misc/mali0/device/min_freq"))
                    ?: parseFreqMhz(readTextTrim("/sys/kernel/gpu/gpu_min_clock"))
                source = "mali/kernel"
            }
        }

        // 3. Generic devfreq GPU scan (Mali, PowerVR, Unisoc W527/UMS, Exynos, MediaTek)
        if (curMhz == null) {
            try {
                val devfreq = File("/sys/class/devfreq")
                devfreq.listFiles { f ->
                    val n = f.name.lowercase()
                    f.isDirectory && (
                        n.contains("gpu") || n.contains("kgsl") || n.contains("mali") ||
                        n.contains("pvr") || n.contains("bimgpu") || n.contains("g57") ||
                        n.contains("g52") || n.contains("g77") || n.contains("sprd") ||
                        n.contains("unisoc") || n.contains("v3d") || n.contains("3d0")
                    )
                }?.forEach { dir ->
                    if (curMhz == null) {
                        val c = parseFreqMhz(readTextTrim("${dir.absolutePath}/cur_freq"))
                        if (c != null) {
                            curMhz = c
                            maxMhz = parseFreqMhz(readTextTrim("${dir.absolutePath}/max_freq"))
                            minMhz = parseFreqMhz(readTextTrim("${dir.absolutePath}/min_freq"))
                            gov = readTextTrim("${dir.absolutePath}/governor")
                            source = "devfreq:${dir.name}"
                        }
                    }
                    if (loadPct == null) {
                        val u = readTextTrim("${dir.absolutePath}/utilization").replace("%", "").trim().toIntOrNull()
                            ?: readTextTrim("${dir.absolutePath}/utilisation").replace("%", "").trim().toIntOrNull()
                            ?: readTextTrim("${dir.absolutePath}/load").substringBefore('@').replace("%", "").trim().toIntOrNull()
                        if (u != null && u in 0..100) loadPct = u
                    }
                }
            } catch (_: Exception) {}
        }

        val gpuModel = readTextTrim("/sys/kernel/gpu/gpu_model")
            .ifBlank { cachedGlInfo?.second.orEmpty() }

        return JSONObject().apply {
            put("curMHz", curMhz ?: JSONObject.NULL)
            put("maxMHz", maxMhz ?: JSONObject.NULL)
            put("minMHz", minMhz ?: JSONObject.NULL)
            put("loadPct", loadPct ?: JSONObject.NULL)
            put("gov", gov)
            put("source", source)
            put("model", gpuModel)
        }
    }

    /**
     * Fast helper for the floating overlay to grab current peak CPU MHz without parsing /proc/cpuinfo.
     */
    fun readQuickPeakCpuMhz(cores: Int): Int {
        var peak = 0
        for (i in 0 until cores.coerceAtMost(32)) {
            val khz = readTextTrim("/sys/devices/system/cpu/cpu$i/cpufreq/scaling_cur_freq")
                .ifEmpty { readTextTrim("/sys/devices/system/cpu/cpu$i/cpufreq/cpuinfo_cur_freq") }
                .toIntOrNull()
            if (khz != null && khz > 0) {
                val mhz = khz / 1000
                if (mhz > peak) peak = mhz
            }
        }
        if (peak == 0) {
            try {
                File("/sys/devices/system/cpu/cpufreq").listFiles { f ->
                    f.isDirectory && f.name.startsWith("policy")
                }?.forEach { pol ->
                    val khz = readTextTrim("${pol.absolutePath}/scaling_cur_freq").toIntOrNull()
                    if (khz != null && khz > 0) {
                        val mhz = khz / 1000
                        if (mhz > peak) peak = mhz
                    }
                }
            } catch (_: Exception) {}
        }
        return peak
    }

    fun read(context: Context): AndroidDeviceInfo {
        val (modelFull, modelSource) = getDeviceModelWithSource(context)
        val model = modelFull.take(48)
        val cores = getExactCpuCores()
        val parsedCpu = parseProcCpuInfo()
        val coreList = readDetailedCores(cores, parsedCpu)
        val (topology, coreModelsSummary) = buildTopologyStrings(coreList)

        val rawSoc = getRawSoc(parsedCpu.hardwareLine)
        val soc = resolveFriendlySoc(rawSoc)
        val combined = when {
            soc.isEmpty() -> model
            model.contains(soc, ignoreCase = true) -> model
            else -> "$model - $soc"
        }.take(80)

        val (totalMem, _) = readMemoryInfo(context)
        val ramGb = ((totalMem.toDouble() / (1024.0 * 1024.0 * 1024.0)) * 10.0).roundToInt() / 10.0
        val abi = Build.SUPPORTED_ABIS.firstOrNull() ?: "arm64-v8a"
        val androidVer = "Android ${Build.VERSION.RELEASE} (API ${Build.VERSION.SDK_INT})"
        val romName = readRomName()
        val (screenPhys, refreshHz, _) = readDisplaySummary(context)

        return AndroidDeviceInfo(
            model = model,
            modelSource = modelSource,
            soc = soc,
            rawSoc = rawSoc,
            combinedName = combined,
            cores = cores,
            cpuTopology = topology,
            coreModelsSummary = coreModelsSummary,
            ramTotalGb = ramGb,
            abi = abi,
            androidVer = androidVer,
            romName = romName,
            screenPhys = screenPhys,
            refreshHz = refreshHz
        )
    }

    /**
     * Full local-only AIDA64 + DevCheck hardware diagnostics for the "硬件设备大全" cockpit.
     * Explicitly NOT uploaded to the benchmark server.
     */
    fun readFullDiagnosticsJson(context: Context, cachedInfo: AndroidDeviceInfo): String {
        val memoryJson = readDetailedMemory(context)
        val (_, _, dispJson) = readDisplaySummary(context)
        val battery = readBatteryInfo(context)
        val storage = readStorageInfo()
        val thermalZones = readThermalZones()
        val sensors = readSensorSummary(context)
        val parsedCpu = parseProcCpuInfo()
        val detailedCores = readDetailedCores(cachedInfo.cores, parsedCpu)
        val (liveTopo, liveModels) = buildTopologyStrings(detailedCores)
        val cameras = readCameraSummary(context)
        val graphicsCodecs = readGraphicsAndCodecs(context)
        val connectivity = readConnectivityInfo(context)
        val cpuUsagePct = readCpuUsagePct()
        val caches = readCpuCaches()

        val perCoreArr = JSONArray()
        var sumCurMhz = 0
        var sumMaxMhz = 0
        var curCount = 0
        var peakLiveMhz = 0
        for (c in detailedCores) {
            if (c.curMhz != null && c.curMhz > 0) {
                sumCurMhz += c.curMhz
                curCount++
                if (c.curMhz > peakLiveMhz) peakLiveMhz = c.curMhz
            }
            if (c.maxMhz != null && c.maxMhz > 0) sumMaxMhz += c.maxMhz
            perCoreArr.put(JSONObject().apply {
                put("core", c.index)
                put("arch", c.archName)
                put("part", c.part)
                put("imp", c.implementer)
                put("curMHz", c.curMhz ?: JSONObject.NULL)
                put("maxMHz", c.maxMhz ?: JSONObject.NULL)
                put("minMHz", c.minMhz ?: JSONObject.NULL)
                put("gov", c.governor)
                put("online", c.online)
            })
        }
        val avgLiveMhz = if (curCount > 0) (sumCurMhz / curCount) else 0
        val freqLoadPct = if (sumCurMhz > 0 && sumMaxMhz > 0) ((sumCurMhz * 100.0) / sumMaxMhz).roundToInt().coerceIn(0, 100) else null

        val isaWanted = listOf(
            "asimd" to "NEON/ASIMD", "neon" to "NEON", "aes" to "AES", "pmull" to "PMULL",
            "sha1" to "SHA1", "sha2" to "SHA2", "sha3" to "SHA3", "crc32" to "CRC32",
            "atomics" to "LSE/Atomics", "fphp" to "FP16", "asimdhp" to "SIMD-FP16",
            "asimddp" to "DotProd", "i8mm" to "I8MM", "bf16" to "BF16",
            "sve" to "SVE", "sve2" to "SVE2", "sme" to "SME", "rng" to "RNG", "bti" to "BTI", "mte" to "MTE"
        )
        val featSet = parsedCpu.features.map { it.lowercase() }.toSet()
        val isaArr = JSONArray()
        for ((flag, label) in isaWanted) {
            if (featSet.contains(flag)) isaArr.put(label)
        }

        val elapsedSec = SystemClock.elapsedRealtime() / 1000L
        val awakeSec = SystemClock.uptimeMillis() / 1000L
        val deepSleepSec = (elapsedSec - awakeSec).coerceAtLeast(0L)
        val deepSleepPct = if (elapsedSec > 0) ((deepSleepSec * 100.0) / elapsedSec).roundToInt() else 0

        val socVendor = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) Build.SOC_MANUFACTURER else ""
        val skuStr = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) Build.SKU else ""
        val odmSkuStr = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) Build.ODM_SKU else ""
        val radioVer = try { Build.getRadioVersion() ?: "" } catch (_: Exception) { "" }
        val buildDateStr = try {
            SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.US).format(Date(Build.TIME))
        } catch (_: Exception) { "" }

        val rt = Runtime.getRuntime()
        val mb = 1024.0 * 1024.0
        val loadAvg = readTextTrim("/proc/loadavg").split(Regex("\\s+")).take(3).joinToString(" / ")
        val scalingDriver = readTextTrim("/sys/devices/system/cpu/cpu0/cpufreq/scaling_driver")
            .ifEmpty { readTextTrim("/sys/devices/system/cpu/cpufreq/policy0/scaling_driver") }

        return JSONObject().apply {
            put("timestampMs", System.currentTimeMillis())
            put("summary", JSONObject().apply {
                put("device", cachedInfo.combinedName)
                put("model", cachedInfo.model)
                put("modelSource", cachedInfo.modelSource)
                put("soc", cachedInfo.soc)
                put("rawSoc", cachedInfo.rawSoc)
                put("socManufacturer", socVendor)
                put("cores", cachedInfo.cores)
                put("cpuTopology", liveTopo.ifEmpty { cachedInfo.cpuTopology })
                put("coreModels", liveModels.ifEmpty { cachedInfo.coreModelsSummary })
                put("romName", cachedInfo.romName)
                put("androidVer", cachedInfo.androidVer)
            })
            put("battery", battery)
            put("thermalZones", thermalZones)
            put("cpu", JSONObject().apply {
                put("cores", cachedInfo.cores)
                put("onlineCores", Runtime.getRuntime().availableProcessors())
                put("usagePct", cpuUsagePct ?: JSONObject.NULL)
                put("freqLoadPct", freqLoadPct ?: JSONObject.NULL)
                put("avgLiveMHz", avgLiveMhz)
                put("peakLiveMHz", peakLiveMhz)
                put("topology", liveTopo.ifEmpty { cachedInfo.cpuTopology })
                put("coreModels", liveModels.ifEmpty { cachedInfo.coreModelsSummary })
                put("abis", JSONArray(Build.SUPPORTED_ABIS.toList()))
                put("is64Bit", Build.SUPPORTED_64_BIT_ABIS.isNotEmpty())
                put("isaFeatures", isaArr)
                put("caches", caches)
                put("scalingDriver", scalingDriver)
                put("loadAvg", loadAvg)
                put("arch", System.getProperty("os.arch") ?: "")
                put("hardware", Build.HARDWARE ?: "")
                put("board", Build.BOARD ?: "")
                put("platform", getSysProp("ro.board.platform"))
                put("kernel", System.getProperty("os.version") ?: "")
                put("perCoreFreqs", perCoreArr)
            })
            put("graphics", graphicsCodecs)
            put("gpuLive", readLiveGpuMetrics())
            put("memory", memoryJson)
            put("storage", storage)
            put("display", dispJson)
            put("cameras", cameras)
            put("connectivity", connectivity)
            put("build", JSONObject().apply {
                put("brand", Build.BRAND ?: "")
                put("manufacturer", Build.MANUFACTURER ?: "")
                put("model", Build.MODEL ?: "")
                put("marketName", cachedInfo.model)
                put("modelSource", cachedInfo.modelSource)
                put("device", Build.DEVICE ?: "")
                put("product", Build.PRODUCT ?: "")
                put("board", Build.BOARD ?: "")
                put("hardware", Build.HARDWARE ?: "")
                put("sku", skuStr)
                put("odmSku", odmSkuStr)
                put("radio", radioVer)
                put("androidRelease", Build.VERSION.RELEASE ?: "")
                put("androidCodename", Build.VERSION.CODENAME ?: "")
                put("sdkInt", Build.VERSION.SDK_INT)
                put("securityPatch", Build.VERSION.SECURITY_PATCH ?: "")
                put("romName", cachedInfo.romName)
                put("buildId", Build.ID ?: "")
                put("buildType", Build.TYPE ?: "")
                put("buildTags", Build.TAGS ?: "")
                put("buildTime", buildDateStr)
                put("displayId", Build.DISPLAY ?: "")
                put("bootloader", Build.BOOTLOADER ?: "")
                put("fingerprint", Build.FINGERPRINT ?: "")
                put("uptimeSec", elapsedSec)
                put("awakeSec", awakeSec)
                put("deepSleepSec", deepSleepSec)
                put("deepSleepPct", deepSleepPct)
                put("treble", getSysProp("ro.treble.enabled"))
                put("dynamicPartitions", getSysProp("ro.boot.dynamic_partitions"))
                put("abUpdate", getSysProp("ro.build.ab_update"))
                put("slotSuffix", getSysProp("ro.boot.slot_suffix"))
                put("vndk", getSysProp("ro.vndk.version"))
                put("verifiedBoot", getSysProp("ro.boot.verifiedbootstate"))
                put("flashLocked", getSysProp("ro.boot.flash.locked"))
                put("cryptoState", getSysProp("ro.crypto.state"))
                put("vmVersion", System.getProperty("java.vm.version") ?: "")
                put("heapMaxMB", (rt.maxMemory() / mb).roundToInt())
                put("heapUsedMB", ((rt.totalMemory() - rt.freeMemory()) / mb).roundToInt())
                put("locale", Locale.getDefault().toString())
                put("timezone", TimeZone.getDefault().id)
            })
            put("sensors", sensors)
        }.toString()
    }
}
