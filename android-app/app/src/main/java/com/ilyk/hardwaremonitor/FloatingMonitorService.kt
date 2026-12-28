package com.ilyk.hardwaremonitor

import android.animation.ValueAnimator
import android.annotation.SuppressLint
import android.app.ActivityManager
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PixelFormat
import android.graphics.Shader
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.LayerDrawable
import android.net.TrafficStats
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.SystemClock
import android.provider.Settings
import android.util.TypedValue
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.view.animation.DecelerateInterpolator
import android.view.animation.OvershootInterpolator
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.math.abs
import kotlin.math.roundToInt

/**
 * OutlinedTextView: Renders crisp stroked outline ("白字包黑边" / "黑字包白边") on Android Canvas.
 */
class OutlinedTextView(context: Context) : TextView(context) {
    var outlineEnabled: Boolean = false
    var outlineColor: Int = Color.argb(225, 0, 0, 0)
    var outlineWidthPx: Float = 3.0f

    override fun onDraw(canvas: Canvas) {
        if (outlineEnabled && outlineWidthPx > 0.2f) {
            val savedColor = currentTextColor
            val p = paint
            p.style = Paint.Style.STROKE
            p.strokeWidth = outlineWidthPx
            p.strokeJoin = Paint.Join.ROUND
            setTextColor(outlineColor)
            super.onDraw(canvas)

            p.style = Paint.Style.FILL
            setTextColor(savedColor)
            super.onDraw(canvas)
        } else {
            super.onDraw(canvas)
        }
    }
}

/**
 * Lightweight live sparkline view with gradient area fill for the floating overlay.
 */
class OverlaySparklineView(context: Context) : View(context) {
    private val samples = FloatArray(28) { 0.15f }
    private var accentColor: Int = Color.parseColor("#38BDF8")
    private val linePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
        strokeWidth = 3.2f
    }
    private val fillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.FILL
    }
    private val dotPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.FILL
        color = Color.WHITE
    }
    private val linePath = Path()
    private val fillPath = Path()

    fun setAccent(color: Int) {
        accentColor = color
        linePaint.color = color
        invalidate()
    }

    fun pushSample(normalized: Float) {
        val v = normalized.coerceIn(0.02f, 1.0f)
        System.arraycopy(samples, 1, samples, 0, samples.size - 1)
        samples[samples.size - 1] = v
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val w = width.toFloat()
        val h = height.toFloat()
        if (w < 8f || h < 6f) return

        val pad = 4f
        val usableH = (h - pad * 2f).coerceAtLeast(2f)
        val step = (w - pad * 2f) / (samples.size - 1).coerceAtLeast(1)

        linePath.reset()
        fillPath.reset()
        var lastX = pad
        var lastY = h - pad

        for (i in samples.indices) {
            val x = pad + i * step
            val y = pad + usableH * (1f - samples[i])
            if (i == 0) {
                linePath.moveTo(x, y)
                fillPath.moveTo(x, h - 1f)
                fillPath.lineTo(x, y)
            } else {
                linePath.lineTo(x, y)
                fillPath.lineTo(x, y)
            }
            lastX = x
            lastY = y
        }
        fillPath.lineTo(lastX, h - 1f)
        fillPath.close()

        val r = Color.red(accentColor)
        val g = Color.green(accentColor)
        val b = Color.blue(accentColor)
        fillPaint.shader = LinearGradient(
            0f, 0f, 0f, h,
            Color.argb(95, r, g, b),
            Color.argb(6, r, g, b),
            Shader.TileMode.CLAMP
        )
        canvas.drawPath(fillPath, fillPaint)
        canvas.drawPath(linePath, linePaint)
        canvas.drawCircle(lastX, lastY, 4.2f, dotPaint)
    }
}

class FloatingMonitorService : Service() {

    companion object {
        const val ACTION_START = "com.ilyk.hardwaremonitor.ACTION_OVERLAY_START"
        const val ACTION_STOP = "com.ilyk.hardwaremonitor.ACTION_OVERLAY_STOP"
        const val ACTION_UPDATE_CONFIG = "com.ilyk.hardwaremonitor.ACTION_OVERLAY_UPDATE"
        const val ACTION_UNLOCK_TOUCH = "com.ilyk.hardwaremonitor.ACTION_OVERLAY_UNLOCK"

        private const val NOTIF_CHANNEL_ID = "ilyk_overlay_channel_v2"
        private const val NOTIF_ID = 4601

        @Volatile
        var isRunning: Boolean = false
            private set

        @Volatile
        var onRunningStateChanged: ((Boolean) -> Unit)? = null

        fun canDrawOverlays(context: Context): Boolean {
            return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
                Settings.canDrawOverlays(context)
            } else true
        }

        fun startOverlay(context: Context) {
            if (!canDrawOverlays(context)) return
            val intent = Intent(context, FloatingMonitorService::class.java).apply { action = ACTION_START }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                context.startForegroundService(intent)
            } else {
                context.startService(intent)
            }
        }

        fun stopOverlay(context: Context) {
            if (!isRunning) return
            val intent = Intent(context, FloatingMonitorService::class.java).apply { action = ACTION_STOP }
            context.startService(intent)
        }

        fun notifyConfigUpdated(context: Context) {
            if (!isRunning) return
            val intent = Intent(context, FloatingMonitorService::class.java).apply { action = ACTION_UPDATE_CONFIG }
            context.startService(intent)
        }
    }

    private data class LiveSample(
        val rxKbps: Double = 0.0,
        val txKbps: Double = 0.0,
        val powerW: Double? = null,
        val absMa: Int? = null,
        val voltageMv: Int = 0,
        val isCharging: Boolean = false,
        val tempC: Double? = null,
        val batPct: Int = -1,
        val cpuPeakMhz: Int = 0,
        val gpuMhz: Int = -1,
        val gpuLoad: Int = -1,
        val ramUsedGb: Double = 0.0,
        val ramTotalGb: Double = 0.0,
        val ramPct: Int = 0,
        val clockStr: String = "00:00"
    )

    private lateinit var windowManager: WindowManager
    private lateinit var rootContainer: FrameLayout
    private lateinit var mainCard: FrameLayout
    private lateinit var cardBody: LinearLayout
    private lateinit var quickToolbar: LinearLayout
    private lateinit var dockedPill: LinearLayout
    private lateinit var dockedDot: View
    private lateinit var dockedMiniTv: OutlinedTextView
    private lateinit var resizeGrip: TextView

    private lateinit var layoutParams: WindowManager.LayoutParams

    private val handler = Handler(Looper.getMainLooper())
    private var cfg = OverlayConfig()
    private var cachedCores = 8
    private var prevRxBytes = -1L
    private var prevTxBytes = -1L
    private var prevTimeMs = 0L
    private var latestSample = LiveSample()

    private var isDocked = false
    private var dockedOnRight = true
    private var toolbarVisible = false
    private var lastResizeTapMs = 0L
    private val clockFmt = SimpleDateFormat("HH:mm:ss", Locale.US)

    // Dynamic metric views inside current layout
    private val rowValues = mutableMapOf<String, OutlinedTextView>()
    private val rowLabels = mutableMapOf<String, OutlinedTextView>()
    private var orbHeroLabel: OutlinedTextView? = null
    private var orbHeroValue: OutlinedTextView? = null
    private var orbSubValue: OutlinedTextView? = null
    private var sparklineView: OverlaySparklineView? = null

    private val hideToolbarRunnable = Runnable {
        if (toolbarVisible) {
            toolbarVisible = false
            quickToolbar.visibility = View.GONE
        }
    }

    private val updateRunnable = object : Runnable {
        override fun run() {
            if (!isRunning) return
            refreshMetrics()
            handler.postDelayed(this, cfg.refreshMs.coerceIn(200, 5000).toLong())
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        windowManager = getSystemService(Context.WINDOW_SERVICE) as WindowManager
        cachedCores = DeviceHardwareReader.getExactCpuCores()
        cfg = OverlayConfig.load(this)
        startAsForeground()
        buildAndAttachOverlay()
        isRunning = true
        onRunningStateChanged?.invoke(true)
        handler.post(updateRunnable)
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_STOP -> {
                stopSelf()
                return START_NOT_STICKY
            }
            ACTION_UNLOCK_TOUCH -> {
                cfg = cfg.copy(touchThrough = false)
                OverlayConfig.save(this, cfg)
                applyOverlayConfig()
                updateNotification()
            }
            ACTION_UPDATE_CONFIG -> {
                cfg = OverlayConfig.load(this)
                applyOverlayConfig()
                updateNotification()
                handler.removeCallbacks(updateRunnable)
                handler.post(updateRunnable)
            }
        }
        return START_STICKY
    }

    private fun buildNotification(): Notification {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
            val ch = NotificationChannel(
                NOTIF_CHANNEL_ID,
                "iLyk 悬浮窗实时监控",
                NotificationManager.IMPORTANCE_LOW
            ).apply {
                description = "保持液态玻璃硬件监控悬浮窗运行"
                setShowBadge(false)
            }
            nm.createNotificationChannel(ch)
        }

        val piFlags = PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        val openPi = PendingIntent.getActivity(
            this, 1,
            Intent(this, MainActivity::class.java).apply {
                flags = Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP
            },
            piFlags
        )
        val stopPi = PendingIntent.getService(
            this, 2,
            Intent(this, FloatingMonitorService::class.java).apply { action = ACTION_STOP },
            piFlags
        )
        val unlockPi = PendingIntent.getService(
            this, 3,
            Intent(this, FloatingMonitorService::class.java).apply { action = ACTION_UNLOCK_TOUCH },
            piFlags
        )

        val builder = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            Notification.Builder(this, NOTIF_CHANNEL_ID)
        } else {
            @Suppress("DEPRECATION")
            Notification.Builder(this)
        }
        builder.setContentTitle("iLyk 硬件监控悬浮窗运行中")
            .setContentText(if (cfg.touchThrough) "已开启防误触穿透（点击下方解锁）" else "点击悬浮窗可快速切换形态或贴边隐藏")
            .setSmallIcon(R.mipmap.ic_launcher)
            .setContentIntent(openPi)
            .setOngoing(true)

        if (cfg.touchThrough) {
            builder.addAction(Notification.Action.Builder(null, "解锁触摸", unlockPi).build())
        }
        builder.addAction(Notification.Action.Builder(null, "关闭悬浮窗", stopPi).build())
        return builder.build()
    }

    private fun startAsForeground() {
        val notif = buildNotification()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            startForeground(NOTIF_ID, notif, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE)
        } else {
            startForeground(NOTIF_ID, notif)
        }
    }

    private fun updateNotification() {
        val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        nm.notify(NOTIF_ID, buildNotification())
    }

    private fun dp(v: Float): Int = TypedValue.applyDimension(
        TypedValue.COMPLEX_UNIT_DIP, v, resources.displayMetrics
    ).roundToInt()

    private fun dpF(v: Float): Float = TypedValue.applyDimension(
        TypedValue.COMPLEX_UNIT_DIP, v, resources.displayMetrics
    )

    private fun screenW(): Int = resources.displayMetrics.widthPixels
    private fun screenH(): Int = resources.displayMetrics.heightPixels

    private fun parseAccent(): Int = try { Color.parseColor(cfg.accentHex) } catch (_: Exception) { Color.parseColor("#38BDF8") }

    private data class Palette(
        val bgTop: Int,
        val bgBottom: Int,
        val borderColor: Int,
        val primaryText: Int,
        val secondaryText: Int,
        val outlineEnabled: Boolean,
        val outlineColor: Int,
        val accent: Int
    )

    private fun resolvePalette(): Palette {
        val a = (cfg.alphaPct * 255 / 100).coerceIn(60, 250)
        val accent = parseAccent()
        val isLight = (cfg.theme == OverlayTheme.FROSTED_LIGHT)

        val (bgTop, bgBot, border) = when (cfg.theme) {
            OverlayTheme.LIQUID_DARK -> Triple(
                Color.argb(a, 18, 28, 48),
                Color.argb((a * 0.92f).roundToInt(), 10, 16, 30),
                Color.argb((a * 0.65f).roundToInt().coerceAtLeast(110), 210, 232, 255)
            )
            OverlayTheme.FROSTED_LIGHT -> Triple(
                Color.argb(a, 246, 250, 255),
                Color.argb((a * 0.94f).roundToInt(), 228, 238, 252),
                Color.argb(180, 160, 185, 220)
            )
            OverlayTheme.OBSIDIAN -> Triple(
                Color.argb(a.coerceAtLeast(180), 8, 10, 16),
                Color.argb(a.coerceAtLeast(195), 4, 6, 10),
                Color.argb(150, 255, 255, 255)
            )
            OverlayTheme.CYBER_NEON -> Triple(
                Color.argb(a, 16, 12, 34),
                Color.argb(a, 9, 20, 36),
                Color.argb(215, Color.red(accent), Color.green(accent), Color.blue(accent))
            )
            OverlayTheme.EMERALD -> Triple(
                Color.argb(a, 8, 26, 24),
                Color.argb(a, 6, 18, 20),
                Color.argb(175, 52, 211, 153)
            )
        }

        val (pText, sText, outOn, outCol) = when (cfg.strokeMode) {
            TextStrokeMode.WHITE_BLACK_STROKE -> Quad(
                Color.WHITE, Color.parseColor("#E2E8F0"), true, Color.argb(230, 0, 0, 0)
            )
            TextStrokeMode.BLACK_WHITE_STROKE -> Quad(
                Color.parseColor("#0B1120"), Color.parseColor("#1E293B"), true, Color.argb(235, 255, 255, 255)
            )
            TextStrokeMode.AUTO -> if (isLight) {
                Quad(Color.parseColor("#0F172A"), Color.parseColor("#334155"), true, Color.argb(215, 255, 255, 255))
            } else {
                Quad(Color.WHITE, Color.parseColor("#CBD5E1"), true, Color.argb(210, 0, 0, 0))
            }
            TextStrokeMode.OFF -> if (isLight) {
                Quad(Color.parseColor("#0F172A"), Color.parseColor("#334155"), false, 0)
            } else {
                Quad(Color.WHITE, Color.parseColor("#CBD5E1"), false, 0)
            }
        }
        return Palette(bgTop, bgBot, border, pText, sText, outOn, outCol, accent)
    }

    private data class Quad<A, B, C, D>(val a: A, val b: B, val c: C, val d: D)

    @SuppressLint("ClickableViewAccessibility")
    private fun buildAndAttachOverlay() {
        val sp = getSharedPreferences(OverlayConfig.PREFS_NAME, Context.MODE_PRIVATE)
        val savedX = sp.getInt("posX", dp(14f))
        val savedY = sp.getInt("posY", dp(110f))

        val overlayType = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
        } else {
            @Suppress("DEPRECATION")
            WindowManager.LayoutParams.TYPE_PHONE
        }

        layoutParams = WindowManager.LayoutParams(
            WindowManager.LayoutParams.WRAP_CONTENT,
            WindowManager.LayoutParams.WRAP_CONTENT,
            overlayType,
            computeFlags(),
            PixelFormat.TRANSLUCENT
        ).apply {
            gravity = Gravity.TOP or Gravity.START
            x = savedX.coerceIn(0, (screenW() - dp(80f)).coerceAtLeast(0))
            y = savedY.coerceIn(dp(24f), (screenH() - dp(120f)).coerceAtLeast(dp(24f)))
        }

        rootContainer = FrameLayout(this)
        mainCard = FrameLayout(this)
        cardBody = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
        }

        // Hidden-by-default sleek quick-action toolbar (toggled on single tap!)
        quickToolbar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            visibility = View.GONE
            setPadding(dp(4f), dp(2f), dp(4f), dp(4f))
        }

        fun makeActionChip(symbol: String, colorHex: String, onClick: () -> Unit): TextView {
            return TextView(this).apply {
                text = symbol
                setTextColor(Color.parseColor(colorHex))
                textSize = 11.5f
                typeface = Typeface.DEFAULT_BOLD
                gravity = Gravity.CENTER
                setPadding(dp(7f), dp(2f), dp(7f), dp(2f))
                background = GradientDrawable().apply {
                    cornerRadius = dpF(8f)
                    setColor(Color.argb(65, 255, 255, 255))
                }
                val lp = LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT)
                lp.marginEnd = dp(4f)
                layoutParams = lp
                setOnClickListener {
                    scheduleToolbarAutoHide()
                    onClick()
                }
            }
        }

        quickToolbar.addView(makeActionChip("◈", "#38BDF8") {
            val next = OverlayStyle.entries[(cfg.style.ordinal + 1) % OverlayStyle.entries.size]
            cfg = cfg.copy(style = next)
            OverlayConfig.save(this, cfg)
            applyOverlayConfig()
        })
        quickToolbar.addView(makeActionChip("◧", "#34D399") {
            val centerX = layoutParams.x + (rootContainer.width.takeIf { it > 0 } ?: dp(140f)) / 2
            dockToEdge(centerX >= screenW() / 2)
        })
        quickToolbar.addView(makeActionChip("⚙", "#E2E8F0") {
            startActivity(Intent(this, MainActivity::class.java).apply {
                flags = Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP
                putExtra("openTab", 3)
            })
        })
        quickToolbar.addView(makeActionChip("✕", "#FB7185") {
            stopSelf()
        })

        mainCard.addView(
            cardBody,
            FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.WRAP_CONTENT)
        )

        resizeGrip = TextView(this).apply {
            text = "◢"
            setTextColor(Color.argb(120, 56, 189, 248))
            textSize = 10f
            setPadding(dp(10f), dp(8f), dp(4f), dp(2f))
        }
        mainCard.addView(
            resizeGrip,
            FrameLayout.LayoutParams(FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM or Gravity.END)
        )

        // Docked luminous edge capsule
        dockedPill = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            visibility = View.GONE
            setPadding(dp(3f), dp(8f), dp(3f), dp(8f))
        }
        dockedDot = View(this).apply {
            layoutParams = LinearLayout.LayoutParams(dp(5f), dp(18f)).apply { bottomMargin = dp(4f) }
        }
        dockedMiniTv = OutlinedTextView(this).apply {
            text = "iL"
            textSize = 8.5f
            typeface = Typeface.MONOSPACE
            gravity = Gravity.CENTER
        }
        dockedPill.addView(dockedDot)
        dockedPill.addView(dockedMiniTv)

        rootContainer.addView(mainCard, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT))
        rootContainer.addView(dockedPill, FrameLayout.LayoutParams(dp(26f), dp(72f)))

        setupDragListener()
        setupResizeListener()
        setupDockedListener()

        applyOverlayConfig()
        windowManager.addView(rootContainer, layoutParams)
    }

    private fun computeFlags(): Int {
        var flags = WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
        if (cfg.touchThrough) flags = flags or WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && cfg.glassBlurEnabled && cfg.glassBlurRadiusPx > 0) {
            flags = flags or WindowManager.LayoutParams.FLAG_BLUR_BEHIND
        }
        return flags
    }

    private fun scheduleToolbarAutoHide() {
        handler.removeCallbacks(hideToolbarRunnable)
        handler.postDelayed(hideToolbarRunnable, 4200L)
    }

    private fun applyOverlayConfig() {
        val pal = resolvePalette()
        val sc = cfg.scalePct / 100f
        layoutParams.flags = computeFlags()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val blurOk = runCatching { windowManager.isCrossWindowBlurEnabled }.getOrDefault(false)
            layoutParams.blurBehindRadius = if (cfg.glassBlurEnabled && blurOk) cfg.glassBlurRadiusPx.coerceIn(0, 120) else 0
        }

        val radiusPx = when (cfg.style) {
            OverlayStyle.NEON_PILL -> dpF(26f)
            OverlayStyle.MINI_ORB -> dpF(50f)
            else -> dpF(cfg.cornerRadiusDp.toFloat())
        }

        val baseGlass = GradientDrawable(
            GradientDrawable.Orientation.TOP_BOTTOM,
            intArrayOf(pal.bgTop, pal.bgBottom)
        ).apply {
            shape = GradientDrawable.RECTANGLE
            cornerRadius = radiusPx
        }
        val specularSheen = GradientDrawable(
            GradientDrawable.Orientation.TL_BR,
            intArrayOf(
                Color.argb(if (cfg.theme == OverlayTheme.FROSTED_LIGHT) 110 else 64, 255, 255, 255),
                Color.argb(8, 255, 255, 255),
                Color.argb(if (cfg.theme == OverlayTheme.FROSTED_LIGHT) 40 else 24, 160, 220, 255)
            )
        ).apply {
            shape = GradientDrawable.RECTANGLE
            cornerRadius = radiusPx
        }
        val rimHighlight = GradientDrawable().apply {
            shape = GradientDrawable.RECTANGLE
            cornerRadius = radiusPx
            setColor(Color.TRANSPARENT)
            setStroke(dp(1.25f).coerceAtLeast(1), Color.argb(150, 255, 255, 255))
        }
        val accentRim = GradientDrawable().apply {
            shape = GradientDrawable.RECTANGLE
            cornerRadius = (radiusPx - dpF(1f)).coerceAtLeast(0f)
            setColor(Color.TRANSPARENT)
            setStroke(dp(0.8f).coerceAtLeast(1), pal.borderColor)
        }
        val inset = dp(1f)
        mainCard.background = LayerDrawable(arrayOf(baseGlass, specularSheen, rimHighlight, accentRim)).apply {
            setLayerInset(3, inset, inset, inset, inset)
        }

        // Rebuild body content cleanly for current style
        cardBody.removeAllViews()
        rowValues.clear()
        rowLabels.clear()
        orbHeroLabel = null
        orbHeroValue = null
        orbSubValue = null
        sparklineView = null

        val padH = dp(11f * sc).coerceAtLeast(dp(6f))
        val padV = dp(8f * sc).coerceAtLeast(dp(5f))
        cardBody.setPadding(padH, padV, padH, padV)

        // Attach toggleable toolbar at top of non-orb views
        if (quickToolbar.parent != null) (quickToolbar.parent as? LinearLayout)?.removeView(quickToolbar)
        if (cfg.style != OverlayStyle.MINI_ORB) {
            cardBody.addView(quickToolbar)
        }

        val strokeW = dpF(2.2f * sc).coerceAtLeast(1.8f)

        fun makeOutlinedTv(sp: Float, bold: Boolean, color: Int, mono: Boolean = false): OutlinedTextView {
            return OutlinedTextView(this).apply {
                setTextSize(TypedValue.COMPLEX_UNIT_SP, sp * sc)
                setTextColor(color)
                typeface = when {
                    mono && bold -> Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
                    mono -> Typeface.MONOSPACE
                    bold -> Typeface.DEFAULT_BOLD
                    else -> Typeface.DEFAULT
                }
                outlineEnabled = pal.outlineEnabled
                outlineColor = pal.outlineColor
                outlineWidthPx = strokeW
                setSingleLine(true)
            }
        }

        val enabledMetrics = mutableListOf<Triple<String, String, Int>>()
        if (cfg.showNet) enabledMetrics += Triple("net", "网速", Color.parseColor("#34D399"))
        if (cfg.showPower) enabledMetrics += Triple("power", "功耗", Color.parseColor("#FBBF24"))
        if (cfg.showTemp) enabledMetrics += Triple("temp", "温电", Color.parseColor("#38BDF8"))
        if (cfg.showCpu) enabledMetrics += Triple("cpu", "CPU", Color.parseColor("#60A5FA"))
        if (cfg.showGpu) enabledMetrics += Triple("gpu", "GPU", Color.parseColor("#A78BFA"))
        if (cfg.showRam) enabledMetrics += Triple("ram", "内存", Color.parseColor("#2DD4BF"))
        if (cfg.showClock) enabledMetrics += Triple("clock", "时间", Color.parseColor("#F472B6"))
        if (enabledMetrics.isEmpty()) enabledMetrics += Triple("power", "功耗", pal.accent)

        when (cfg.style) {
            OverlayStyle.GLASS_CARD, OverlayStyle.CYBER_HUD -> {
                val isCyber = (cfg.style == OverlayStyle.CYBER_HUD)
                resizeGrip.visibility = View.VISIBLE

                for ((key, title, dotCol) in enabledMetrics) {
                    val row = LinearLayout(this).apply {
                        orientation = LinearLayout.HORIZONTAL
                        gravity = Gravity.CENTER_VERTICAL
                        val lp = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT)
                        lp.topMargin = dp(2.5f * sc)
                        layoutParams = lp
                    }

                    val dot = View(this).apply {
                        val w = if (isCyber) dp(3f) else dp(6f * sc).coerceAtLeast(4)
                        val h = if (isCyber) dp(12f * sc).coerceAtLeast(8) else dp(6f * sc).coerceAtLeast(4)
                        layoutParams = LinearLayout.LayoutParams(w, h).apply { marginEnd = dp(6f) }
                        background = GradientDrawable().apply {
                            cornerRadius = dpF(4f)
                            setColor(dotCol)
                        }
                    }
                    val lbl = makeOutlinedTv(10.5f, false, pal.secondaryText, isCyber).apply {
                        text = title
                        layoutParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT).apply {
                            marginEnd = dp(8f)
                        }
                    }
                    val valTv = makeOutlinedTv(11.2f, true, pal.primaryText, true).apply {
                        text = "--"
                        gravity = Gravity.END
                        layoutParams = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f)
                    }
                    row.addView(dot)
                    row.addView(lbl)
                    row.addView(valTv)
                    cardBody.addView(row)
                    rowLabels[key] = lbl
                    rowValues[key] = valTv
                }

                if (cfg.showSparkline) {
                    sparklineView = OverlaySparklineView(this).apply {
                        setAccent(pal.accent)
                        layoutParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(22f * sc)).apply {
                            topMargin = dp(5f * sc)
                        }
                    }
                    cardBody.addView(sparklineView)
                }
            }

            OverlayStyle.NEON_PILL -> {
                resizeGrip.visibility = View.GONE
                val pillRow = LinearLayout(this).apply {
                    orientation = LinearLayout.HORIZONTAL
                    gravity = Gravity.CENTER_VERTICAL
                }
                val shown = enabledMetrics.take(4)
                shown.forEachIndexed { idx, (key, _, dotCol) ->
                    if (idx > 0) {
                        val sep = View(this).apply {
                            layoutParams = LinearLayout.LayoutParams(dp(1f), dp(12f * sc)).apply {
                                marginStart = dp(6f)
                                marginEnd = dp(6f)
                            }
                            setBackgroundColor(Color.argb(70, 255, 255, 255))
                        }
                        pillRow.addView(sep)
                    }
                    val dot = View(this).apply {
                        layoutParams = LinearLayout.LayoutParams(dp(5f), dp(5f)).apply { marginEnd = dp(4f) }
                        background = GradientDrawable().apply {
                            shape = GradientDrawable.OVAL
                            setColor(dotCol)
                        }
                    }
                    val valTv = makeOutlinedTv(10.8f, true, pal.primaryText, true).apply { text = "--" }
                    pillRow.addView(dot)
                    pillRow.addView(valTv)
                    rowValues[key] = valTv
                }
                cardBody.addView(pillRow)
            }

            OverlayStyle.MINI_ORB -> {
                resizeGrip.visibility = View.GONE
                cardBody.gravity = Gravity.CENTER
                val lbl = makeOutlinedTv(9.5f, true, pal.accent, false).apply {
                    text = "功耗"
                    gravity = Gravity.CENTER
                }
                val hero = makeOutlinedTv(16.5f, true, pal.primaryText, true).apply {
                    text = "--"
                    gravity = Gravity.CENTER
                }
                val sub = makeOutlinedTv(9.0f, false, pal.secondaryText, true).apply {
                    text = "--"
                    gravity = Gravity.CENTER
                }
                cardBody.addView(lbl)
                cardBody.addView(hero)
                cardBody.addView(sub)
                orbHeroLabel = lbl
                orbHeroValue = hero
                orbSubValue = sub
            }
        }

        if (!isDocked) {
            when (cfg.style) {
                OverlayStyle.NEON_PILL -> {
                    layoutParams.width = WindowManager.LayoutParams.WRAP_CONTENT
                    layoutParams.height = WindowManager.LayoutParams.WRAP_CONTENT
                }
                OverlayStyle.MINI_ORB -> {
                    val d = dp(86f * sc)
                    layoutParams.width = d
                    layoutParams.height = d
                }
                else -> {
                    layoutParams.width = dp(cfg.widthDp.toFloat()).coerceAtMost(screenW() - dp(12f))
                    layoutParams.height = if (cfg.heightDp > 0) dp(cfg.heightDp.toFloat()) else WindowManager.LayoutParams.WRAP_CONTENT
                }
            }
            if (rootContainer.isAttachedToWindow) {
                try { windowManager.updateViewLayout(rootContainer, layoutParams) } catch (_: Exception) {}
            }
        } else {
            styleDockedPill(pal)
        }
        renderLatestSample()
    }

    private fun styleDockedPill(pal: Palette) {
        val r = dpF(14f)
        val radii = if (dockedOnRight) {
            floatArrayOf(r, r, 0f, 0f, 0f, 0f, r, r)
        } else {
            floatArrayOf(0f, 0f, r, r, r, r, 0f, 0f)
        }
        dockedPill.background = GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, intArrayOf(pal.bgTop, pal.bgBottom)).apply {
            shape = GradientDrawable.RECTANGLE
            cornerRadii = radii
            setStroke(dp(1f), pal.accent)
        }
        dockedDot.background = GradientDrawable().apply {
            cornerRadius = dpF(3f)
            setColor(pal.accent)
        }
        dockedMiniTv.setTextColor(pal.primaryText)
        dockedMiniTv.outlineEnabled = pal.outlineEnabled
        dockedMiniTv.outlineColor = pal.outlineColor
        dockedMiniTv.outlineWidthPx = dpF(1.8f)
    }

    private fun animateWindowX(targetX: Int, overshoot: Boolean = true) {
        val startX = layoutParams.x
        ValueAnimator.ofInt(startX, targetX).apply {
            duration = 260L
            interpolator = if (overshoot) OvershootInterpolator(0.9f) else DecelerateInterpolator()
            addUpdateListener { anim ->
                layoutParams.x = anim.animatedValue as Int
                if (rootContainer.isAttachedToWindow) {
                    try { windowManager.updateViewLayout(rootContainer, layoutParams) } catch (_: Exception) {}
                }
            }
            start()
        }
    }

    private fun dockToEdge(onRight: Boolean) {
        isDocked = true
        dockedOnRight = onRight
        toolbarVisible = false
        quickToolbar.visibility = View.GONE
        mainCard.visibility = View.GONE
        dockedPill.visibility = View.VISIBLE
        styleDockedPill(resolvePalette())

        dockedMiniTv.visibility = if (cfg.dockMetric == DockMetric.NONE) View.GONE else View.VISIBLE
        val pillW = when (cfg.dockMetric) {
            DockMetric.NONE -> dp(14f)
            DockMetric.CLOCK, DockMetric.CUSTOM, DockMetric.NET_DOWN -> dp(38f)
            else -> dp(28f)
        }
        val pillH = dp(72f)
        layoutParams.width = pillW
        layoutParams.height = pillH
        layoutParams.y = layoutParams.y.coerceIn(dp(28f), (screenH() - pillH - dp(28f)).coerceAtLeast(dp(28f)))
        try { windowManager.updateViewLayout(rootContainer, layoutParams) } catch (_: Exception) {}
        animateWindowX(if (onRight) (screenW() - pillW) else 0, overshoot = false)
    }

    private fun expandFromDock() {
        isDocked = false
        dockedPill.visibility = View.GONE
        mainCard.visibility = View.VISIBLE
        applyOverlayConfig()
        val cardW = when (cfg.style) {
            OverlayStyle.MINI_ORB -> dp(86f * cfg.scalePct / 100f)
            OverlayStyle.NEON_PILL -> dp(240f)
            else -> dp(cfg.widthDp.toFloat()).coerceAtMost(screenW() - dp(12f))
        }
        val targetX = if (dockedOnRight) (screenW() - cardW - dp(10f)).coerceAtLeast(0) else dp(10f)
        animateWindowX(targetX, overshoot = true)
        savePos(targetX, layoutParams.y)
    }

    private fun savePos(x: Int, y: Int) {
        getSharedPreferences(OverlayConfig.PREFS_NAME, Context.MODE_PRIVATE).edit()
            .putInt("posX", x)
            .putInt("posY", y)
            .apply()
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setupDragListener() {
        var initX = 0
        var initY = 0
        var downRawX = 0f
        var downRawY = 0f
        var moved = false

        mainCard.setOnTouchListener { _, event ->
            when (event.action) {
                MotionEvent.ACTION_DOWN -> {
                    initX = layoutParams.x
                    initY = layoutParams.y
                    downRawX = event.rawX
                    downRawY = event.rawY
                    moved = false
                    mainCard.animate().scaleX(1.06f).scaleY(0.94f).setDuration(90).start()
                    true
                }
                MotionEvent.ACTION_MOVE -> {
                    val dx = (event.rawX - downRawX).roundToInt()
                    val dy = (event.rawY - downRawY).roundToInt()
                    if (abs(dx) > 8 || abs(dy) > 8) moved = true
                    val cardW = rootContainer.width.takeIf { it > 0 } ?: dp(140f)
                    val cardH = rootContainer.height.takeIf { it > 0 } ?: dp(80f)
                    layoutParams.x = (initX + dx).coerceIn(-dp(24f), screenW() - cardW + dp(24f))
                    layoutParams.y = (initY + dy).coerceIn(dp(16f), (screenH() - cardH - dp(12f)).coerceAtLeast(dp(16f)))
                    try { windowManager.updateViewLayout(rootContainer, layoutParams) } catch (_: Exception) {}
                    true
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    mainCard.animate().scaleX(1f).scaleY(1f).setInterpolator(OvershootInterpolator(2.2f)).setDuration(260).start()
                    if (!moved) {
                        if (cfg.style == OverlayStyle.MINI_ORB) {
                            cfg = cfg.copy(orbMetricIndex = (cfg.orbMetricIndex + 1) % 5)
                            OverlayConfig.save(this, cfg)
                            renderLatestSample()
                        } else {
                            toolbarVisible = !toolbarVisible
                            quickToolbar.visibility = if (toolbarVisible) View.VISIBLE else View.GONE
                            if (toolbarVisible) scheduleToolbarAutoHide()
                        }
                    } else {
                        val cardW = rootContainer.width.takeIf { it > 0 } ?: dp(140f)
                        val edgeThreshold = dp(14f)
                        if (cfg.autoEdgeHide && layoutParams.x <= edgeThreshold) {
                            dockToEdge(false)
                        } else if (cfg.autoEdgeHide && layoutParams.x + cardW >= screenW() - edgeThreshold) {
                            dockToEdge(true)
                        } else {
                            savePos(layoutParams.x, layoutParams.y)
                        }
                    }
                    true
                }
                else -> false
            }
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setupResizeListener() {
        var startW = 0
        var startH = 0
        var downRawX = 0f
        var downRawY = 0f
        var resized = false

        resizeGrip.setOnTouchListener { _, event ->
            when (event.action) {
                MotionEvent.ACTION_DOWN -> {
                    startW = rootContainer.width.takeIf { it > 0 } ?: dp(cfg.widthDp.toFloat())
                    startH = rootContainer.height.takeIf { it > 0 } ?: dp(104f)
                    downRawX = event.rawX
                    downRawY = event.rawY
                    resized = false
                    true
                }
                MotionEvent.ACTION_MOVE -> {
                    val dx = (event.rawX - downRawX).roundToInt()
                    val dy = (event.rawY - downRawY).roundToInt()
                    if (abs(dx) > 5 || abs(dy) > 5) resized = true
                    val newW = (startW + dx).coerceIn(dp(132f), (screenW() - dp(12f)).coerceAtMost(dp(360f)))
                    val newH = (startH + dy).coerceIn(dp(72f), dp(360f))
                    layoutParams.width = newW
                    layoutParams.height = newH
                    val d = resources.displayMetrics.density.coerceAtLeast(1f)
                    cfg = cfg.copy(
                        widthDp = (newW / d).roundToInt().coerceIn(132, 360),
                        heightDp = (newH / d).roundToInt().coerceIn(72, 360)
                    )
                    try { windowManager.updateViewLayout(rootContainer, layoutParams) } catch (_: Exception) {}
                    true
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    if (!resized) {
                        val now = SystemClock.elapsedRealtime()
                        if (now - lastResizeTapMs < 380L) {
                            cfg = cfg.copy(widthDp = 210, heightDp = 0)
                            OverlayConfig.save(this, cfg)
                            applyOverlayConfig()
                        }
                        lastResizeTapMs = now
                    } else {
                        OverlayConfig.save(this, cfg)
                    }
                    true
                }
                else -> false
            }
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setupDockedListener() {
        var initY = 0
        var downRawX = 0f
        var downRawY = 0f
        var dragged = false

        dockedPill.setOnTouchListener { _, event ->
            when (event.action) {
                MotionEvent.ACTION_DOWN -> {
                    initY = layoutParams.y
                    downRawX = event.rawX
                    downRawY = event.rawY
                    dragged = false
                    true
                }
                MotionEvent.ACTION_MOVE -> {
                    val dx = (event.rawX - downRawX).roundToInt()
                    val dy = (event.rawY - downRawY).roundToInt()
                    if (abs(dx) > 10 || abs(dy) > 10) dragged = true
                    if ((dockedOnRight && dx < -dp(34f)) || (!dockedOnRight && dx > dp(34f))) {
                        expandFromDock()
                        return@setOnTouchListener true
                    }
                    layoutParams.y = (initY + dy).coerceIn(dp(24f), (screenH() - dp(96f)).coerceAtLeast(dp(24f)))
                    try { windowManager.updateViewLayout(rootContainer, layoutParams) } catch (_: Exception) {}
                    true
                }
                MotionEvent.ACTION_UP -> {
                    if (!dragged) expandFromDock() else savePos(layoutParams.x, layoutParams.y)
                    true
                }
                else -> false
            }
        }
    }

    private fun fmtSpeed(kbps: Double): String = if (kbps >= 1024.0) {
        String.format(Locale.US, "%.1fM", kbps / 1024.0)
    } else {
        String.format(Locale.US, "%.0fK", kbps)
    }

    private fun refreshMetrics() {
        val now = SystemClock.elapsedRealtime()
        val rx = try { TrafficStats.getTotalRxBytes() } catch (_: Exception) { -1L }
        val tx = try { TrafficStats.getTotalTxBytes() } catch (_: Exception) { -1L }
        var rxKbps = 0.0
        var txKbps = 0.0
        if (rx >= 0 && tx >= 0 && prevTimeMs > 0 && now > prevTimeMs && prevRxBytes >= 0 && prevTxBytes >= 0) {
            val dt = (now - prevTimeMs) / 1000.0
            if (dt >= 0.2) {
                rxKbps = ((rx - prevRxBytes).coerceAtLeast(0L) / 1024.0) / dt
                txKbps = ((tx - prevTxBytes).coerceAtLeast(0L) / 1024.0) / dt
            }
        }
        if (rx >= 0 && tx >= 0) {
            prevTimeMs = now
            prevRxBytes = rx
            prevTxBytes = tx
        }

        val bat = DeviceHardwareReader.readFastBatterySnapshot(this)
        val needCpu = cfg.showCpu || cfg.style == OverlayStyle.MINI_ORB || (isDocked && cfg.dockMetric == DockMetric.CPU)
        val needGpu = (cfg.showGpu && !isDocked) || (isDocked && cfg.dockMetric == DockMetric.GPU)
        val cpuMhz = if (needCpu) DeviceHardwareReader.readQuickPeakCpuMhz(cachedCores) else 0
        val gpuLive = if (needGpu) DeviceHardwareReader.readLiveGpuMetrics() else null

        val am = getSystemService(Context.ACTIVITY_SERVICE) as? ActivityManager
        val mi = ActivityManager.MemoryInfo()
        var ramUsed = 0.0
        var ramTotal = 0.0
        var ramPct = 0
        if (am != null) {
            am.getMemoryInfo(mi)
            val gb = 1024.0 * 1024.0 * 1024.0
            ramTotal = mi.totalMem / gb
            ramUsed = ((mi.totalMem - mi.availMem).coerceAtLeast(0L)) / gb
            ramPct = if (mi.totalMem > 0) ((mi.totalMem - mi.availMem) * 100 / mi.totalMem).toInt() else 0
        }

        latestSample = LiveSample(
            rxKbps = rxKbps,
            txKbps = txKbps,
            powerW = bat.powerW,
            absMa = bat.absCurrentMa,
            voltageMv = bat.voltageMv,
            isCharging = bat.isCharging,
            tempC = bat.tempC,
            batPct = bat.levelPct,
            cpuPeakMhz = cpuMhz,
            gpuMhz = gpuLive?.optInt("curMHz", -1) ?: -1,
            gpuLoad = gpuLive?.optInt("loadPct", -1) ?: -1,
            ramUsedGb = ramUsed,
            ramTotalGb = ramTotal,
            ramPct = ramPct,
            clockStr = clockFmt.format(Date())
        )

        val normWave = when {
            bat.powerW != null -> (bat.powerW / 25.0).toFloat()
            cpuMhz > 0 -> (cpuMhz / 3600.0).toFloat()
            else -> (ramPct / 100.0).toFloat()
        }
        sparklineView?.pushSample(normWave)
        renderLatestSample()
    }

    private fun renderLatestSample() {
        val s = latestSample
        val gpuFallbackLabel = rememberGpuFallbackLabel()
        if (isDocked) {
            dockedMiniTv.visibility = if (cfg.dockMetric == DockMetric.NONE) View.GONE else View.VISIBLE
            dockedMiniTv.text = when (cfg.dockMetric) {
                DockMetric.POWER -> if (s.powerW != null) String.format(Locale.US, "%.1fW", s.powerW) else "--W"
                DockMetric.NET_DOWN -> fmtSpeed(s.rxKbps)
                DockMetric.TEMP -> if (s.tempC != null) String.format(Locale.US, "%.0f°", s.tempC) else "--°"
                DockMetric.BATTERY -> if (s.batPct >= 0) "${s.batPct}%" else "--%"
                DockMetric.CPU -> if (s.cpuPeakMhz > 0) String.format(Locale.US, "%.1fG", s.cpuPeakMhz / 1000f) else "--"
                DockMetric.GPU -> when {
                    s.gpuLoad >= 0 -> "${s.gpuLoad}%"
                    s.gpuMhz > 0 -> "${s.gpuMhz}M"
                    else -> "受限"
                }
                DockMetric.RAM -> "${s.ramPct}%"
                DockMetric.CLOCK -> s.clockStr.take(5)
                DockMetric.CUSTOM -> cfg.dockCustomText.ifBlank { "iLyk" }
                DockMetric.NONE -> ""
            }
            return
        }

        val isPill = (cfg.style == OverlayStyle.NEON_PILL)
        val sign = if (s.isCharging) "+" else "-"

        rowValues["net"]?.text = if (isPill) "↓${fmtSpeed(s.rxKbps)}" else "↓${fmtSpeed(s.rxKbps)}  ↑${fmtSpeed(s.txKbps)}"
        rowValues["power"]?.text = if (s.powerW != null) {
            if (isPill) String.format(Locale.US, "%s%.1fW", sign, s.powerW)
            else String.format(Locale.US, "%s%.1fW  %s%dmA", sign, s.powerW, sign, s.absMa ?: 0)
        } else "--W"
        rowValues["temp"]?.text = buildString {
            append(if (s.tempC != null) String.format(Locale.US, "%.1f℃", s.tempC) else "--℃")
            if (!isPill && s.batPct >= 0) append(" · ${s.batPct}%")
        }
        rowValues["cpu"]?.text = if (s.cpuPeakMhz > 0) "${s.cpuPeakMhz} MHz" else "${cachedCores} 核"
        rowValues["gpu"]?.text = when {
            s.gpuMhz > 0 && s.gpuLoad >= 0 -> "${s.gpuMhz}M (${s.gpuLoad}%)"
            s.gpuMhz > 0 -> "${s.gpuMhz} MHz"
            s.gpuLoad >= 0 -> "${s.gpuLoad}%"
            else -> gpuFallbackLabel
        }
        rowValues["ram"]?.text = if (isPill) "${s.ramPct}%" else String.format(Locale.US, "%.1f/%.0fG (%d%%)", s.ramUsedGb, s.ramTotalGb, s.ramPct)
        rowValues["clock"]?.text = s.clockStr

        if (cfg.style == OverlayStyle.MINI_ORB) {
            when (cfg.orbMetricIndex % 5) {
                0 -> {
                    orbHeroLabel?.text = if (s.isCharging) "充电" else "功耗"
                    orbHeroValue?.text = if (s.powerW != null) String.format(Locale.US, "%.1fW", s.powerW) else "--W"
                    orbSubValue?.text = if (s.tempC != null) String.format(Locale.US, "%.1f℃", s.tempC) else "${s.batPct}%"
                }
                1 -> {
                    orbHeroLabel?.text = "温度"
                    orbHeroValue?.text = if (s.tempC != null) String.format(Locale.US, "%.1f°", s.tempC) else "--°"
                    orbSubValue?.text = "电量 ${s.batPct}%"
                }
                2 -> {
                    orbHeroLabel?.text = "网速"
                    orbHeroValue?.text = fmtSpeed(s.rxKbps)
                    orbSubValue?.text = "↑${fmtSpeed(s.txKbps)}"
                }
                3 -> {
                    orbHeroLabel?.text = "CPU"
                    orbHeroValue?.text = if (s.cpuPeakMhz > 0) String.format(Locale.US, "%.2fG", s.cpuPeakMhz / 1000.0) else "${cachedCores}核"
                    orbSubValue?.text = "峰值主频"
                }
                else -> {
                    orbHeroLabel?.text = "内存"
                    orbHeroValue?.text = "${s.ramPct}%"
                    orbSubValue?.text = String.format(Locale.US, "%.1fG", s.ramUsedGb)
                }
            }
        }
    }

    private var cachedGpuFallback: String? = null

    private fun rememberGpuFallbackLabel(): String {
        cachedGpuFallback?.let { return it }
        val model = runCatching { DeviceHardwareReader.queryEglRendererInfo().second }.getOrDefault("")
            .replace(Regex("\\s+"), " ").trim()
        val label = if (model.isNotBlank()) model.take(12) else "系统受限"
        cachedGpuFallback = label
        return label
    }

    override fun onDestroy() {
        isRunning = false
        onRunningStateChanged?.invoke(false)
        handler.removeCallbacksAndMessages(null)
        try {
            if (::rootContainer.isInitialized && rootContainer.isAttachedToWindow) {
                windowManager.removeView(rootContainer)
            }
        } catch (_: Exception) {}
        super.onDestroy()
    }
}
