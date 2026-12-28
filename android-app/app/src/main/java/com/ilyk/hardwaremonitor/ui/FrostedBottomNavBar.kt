package com.ilyk.hardwaremonitor.ui

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlin.math.abs
import kotlin.math.roundToInt

@Immutable
data class FrostedNavTab(
    val label: String,
    val icon: ImageVector,
    val badgeCount: Int = 0
)

/**
 * 深色液态毛玻璃悬浮底部导航栏（提取自 iLykChat FrostedBottomNavBar 并适配暗夜青紫配色）：
 * - 底层：[FrostedGlassBackdropBox]（API 31+ 单趟硬件高斯模糊实时采样 + 流光边框；API 26~30 自动退化为深玻磨砂渐变）
 * - 中层：可滑动 / 长按四向放大的液态青蓝玻璃选中气泡
 * - 顶层：原生 Compose 图标、文字与可选角标
 * - 手势：支持单击切换、140ms 长按放大、横向跟手拖动切换并带触觉反馈
 */
@Composable
fun FrostedBottomNavBar(
    tabs: List<FrostedNavTab>,
    selectedIndex: Int,
    onSelectIndex: (Int) -> Unit,
    modifier: Modifier = Modifier,
    activeColor: Color = GlassPalette.Cyan,
    inactiveColor: Color = GlassPalette.TextSecondary,
    blurRadiusDp: Dp = 18.dp,
    tintAlpha: Float = 0.72f,
    pillHeightDp: Float = 60f,
    backdropColor: Color = GlassPalette.BgDark
) {
    if (tabs.isEmpty()) return

    val density = LocalDensity.current
    val haptic = LocalHapticFeedback.current
    val scope = rememberCoroutineScope()

    val safeSelectedIdx = selectedIndex.coerceIn(0, tabs.lastIndex)
    val restInsetDp = 4f
    val expandInsetDp = 1.5f
    val innerPadFrac = 0.016f
    val slotFrac = (1f - innerPadFrac * 2f) / tabs.size.toFloat()

    var pillWidthPx by remember { mutableFloatStateOf(0f) }
    val pillWidthDp = if (pillWidthPx > 0f) pillWidthPx / density.density else 320f

    var isExpanded by remember { mutableStateOf(false) }
    var isDragging by remember { mutableStateOf(false) }

    val bubbleLeftFracAnim = remember(tabs.size) { Animatable(innerPadFrac + safeSelectedIdx * slotFrac) }
    var dragLeftFrac by remember(tabs.size) { mutableFloatStateOf(innerPadFrac + safeSelectedIdx * slotFrac) }

    val expandProgress by animateFloatAsState(
        targetValue = if (isExpanded || isDragging) 1f else 0f,
        animationSpec = spring(dampingRatio = 0.65f, stiffness = 400f),
        label = "frostedBubbleExpand"
    )

    val latestSelectedIdx by rememberUpdatedState(safeSelectedIdx)
    val latestOnSelect by rememberUpdatedState(onSelectIndex)

    LaunchedEffect(safeSelectedIdx, isDragging, tabs.size) {
        if (!isDragging) {
            val targetFrac = innerPadFrac + safeSelectedIdx * slotFrac
            if (abs(bubbleLeftFracAnim.value - targetFrac) > 0.002f) {
                bubbleLeftFracAnim.animateTo(
                    targetValue = targetFrac,
                    animationSpec = spring(dampingRatio = 0.72f, stiffness = Spring.StiffnessMediumLow)
                )
            } else {
                bubbleLeftFracAnim.snapTo(targetFrac)
            }
            dragLeftFrac = targetFrac
        }
    }

    val curInsetDp = restInsetDp - (restInsetDp - expandInsetDp) * expandProgress
    val expPadFrac = (4f * expandProgress) / pillWidthDp.coerceAtLeast(100f)
    val activeLeftFrac = if (isDragging) dragLeftFrac else bubbleLeftFracAnim.value
    val bubLeftFrac = (activeLeftFrac - expPadFrac).coerceIn(0.006f, 1f - slotFrac - 0.006f)
    val bubWidthFrac = (slotFrac + expPadFrac * 2f).coerceAtMost(1f - bubLeftFrac - 0.006f)
    val bubTopFrac = curInsetDp / pillHeightDp
    val bubHeightFrac = (pillHeightDp - curInsetDp * 2f) / pillHeightDp

    val pillShape = RoundedCornerShape(999.dp)

    Box(
        modifier = modifier
            .fillMaxWidth()
            .height(pillHeightDp.dp)
            .shadow(
                elevation = 16.dp,
                shape = pillShape,
                ambientColor = Color(0x66020817),
                spotColor = activeColor.copy(alpha = 0.25f)
            )
            .clip(pillShape)
            .onGloballyPositioned { coords ->
                if (coords.size.width > 0) pillWidthPx = coords.size.width.toFloat()
            }
    ) {
        // ─── 层 1：毛玻璃背景（API 31+ 硬件高斯模糊 / API 26~30 深玻磨砂兜底） ───
        FrostedGlassBackdropBox(
            shape = pillShape,
            blurRadiusDp = blurRadiusDp,
            tintAlpha = tintAlpha,
            backdropColor = backdropColor,
            modifier = Modifier.fillMaxSize()
        )

        // ─── 层 2：可滑动 / 长按放大的液态青蓝玻璃选中气泡 ───
        if (pillWidthPx > 0f) {
            val pillHpx = with(density) { pillHeightDp.dp.toPx() }
            val bx = (bubLeftFrac * pillWidthPx).roundToInt()
            val by = (bubTopFrac * pillHpx).roundToInt()
            val bwDp = with(density) { (bubWidthFrac * pillWidthPx).toDp() }
            val bhDp = (bubHeightFrac * pillHeightDp).dp
            Box(
                modifier = Modifier
                    .offset { IntOffset(bx, by) }
                    .size(bwDp, bhDp)
                    .clip(pillShape)
                    .background(
                        Brush.linearGradient(
                            listOf(
                                activeColor.copy(alpha = if (isExpanded || isDragging) 0.34f else 0.24f),
                                GlassPalette.Violet.copy(alpha = if (isExpanded || isDragging) 0.22f else 0.14f)
                            )
                        )
                    )
                    .border(
                        width = 1.dp,
                        brush = Brush.linearGradient(
                            listOf(
                                Color.White.copy(alpha = if (isExpanded || isDragging) 0.56f else 0.36f),
                                activeColor.copy(alpha = if (isExpanded || isDragging) 0.68f else 0.44f)
                            )
                        ),
                        shape = pillShape
                    )
            )
        }

        // ─── 层 3：原生 Compose 图标与文字 ───
        val innerPadDp = with(density) { (pillWidthPx * innerPadFrac).toDp() }
        Row(
            modifier = Modifier
                .fillMaxSize()
                .padding(horizontal = innerPadDp),
            horizontalArrangement = Arrangement.SpaceAround,
            verticalAlignment = Alignment.CenterVertically
        ) {
            tabs.forEachIndexed { idx, tab ->
                val isSel = idx == safeSelectedIdx
                Column(
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.Center,
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxHeight()
                ) {
                    Box {
                        Icon(
                            imageVector = tab.icon,
                            contentDescription = tab.label,
                            tint = if (isSel) activeColor else inactiveColor,
                            modifier = Modifier.size(if (isSel && (isExpanded || isDragging)) 23.dp else 21.dp)
                        )
                        if (tab.badgeCount > 0) {
                            Box(
                                modifier = Modifier
                                    .align(Alignment.TopEnd)
                                    .offset(x = 6.dp, y = (-4).dp)
                                    .size(16.dp)
                                    .clip(CircleShape)
                                    .background(GlassPalette.Rose),
                                contentAlignment = Alignment.Center
                            ) {
                                Text(
                                    text = if (tab.badgeCount > 9) "9+" else "${tab.badgeCount}",
                                    color = Color.White,
                                    fontSize = 9.sp,
                                    fontWeight = FontWeight.Bold
                                )
                            }
                        }
                    }
                    Spacer(Modifier.height(2.dp))
                    Text(
                        text = tab.label,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        style = TextStyle(
                            fontSize = 10.sp,
                            fontWeight = if (isSel) FontWeight.ExtraBold else FontWeight.Medium,
                            color = if (isSel) Color.White else inactiveColor
                        )
                    )
                }
            }
        }

        // ─── 透明手势层（单击 / 长按放大 / 跟手拖动切换） ───
        Box(
            modifier = Modifier
                .fillMaxSize()
                .pointerInput(tabs.size) {
                    val slopPx = with(density) { 6.dp.toPx() }
                    awaitEachGesture {
                        val down = awaitFirstDown(requireUnconsumed = false)
                        val w = size.width.toFloat().coerceAtLeast(1f)
                        val startX = down.position.x
                        val startY = down.position.y
                        var liveLeft = bubbleLeftFracAnim.value

                        var dragging = false
                        var longPressed = false
                        var grabOffsetFrac = slotFrac * 0.5f
                        var lastNotifiedIdx = latestSelectedIdx

                        val longPressJob = scope.launch {
                            delay(140L)
                            longPressed = true
                            isExpanded = true
                            val downFrac = (startX / w).coerceIn(0f, 1f)
                            val targetIdx = ((downFrac - innerPadFrac) / slotFrac)
                                .toInt()
                                .coerceIn(0, tabs.lastIndex)
                            if (targetIdx != latestSelectedIdx) {
                                lastNotifiedIdx = targetIdx
                                latestOnSelect(targetIdx)
                            }
                            haptic.performHapticFeedback(HapticFeedbackType.LongPress)
                        }

                        while (true) {
                            val event = awaitPointerEvent()
                            val change = event.changes.firstOrNull { it.id == down.id } ?: break
                            if (!change.pressed) {
                                longPressJob.cancel()
                                if (!dragging && !longPressed) {
                                    val tapFrac = (change.position.x / w).coerceIn(0f, 1f)
                                    val tappedIdx = ((tapFrac - innerPadFrac) / slotFrac)
                                        .toInt()
                                        .coerceIn(0, tabs.lastIndex)
                                    if (tappedIdx != latestSelectedIdx) {
                                        haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                                        latestOnSelect(tappedIdx)
                                    }
                                }
                                break
                            }

                            val cx = change.position.x
                            val cy = change.position.y

                            if (!dragging) {
                                val dx = abs(cx - startX)
                                val dy = abs(cy - startY)
                                if (dx > slopPx && (longPressed || dx >= dy * 0.75f)) {
                                    longPressJob.cancel()
                                    dragging = true
                                    isDragging = true
                                    isExpanded = true
                                    liveLeft = bubbleLeftFracAnim.value
                                    dragLeftFrac = liveLeft
                                    val downFrac = startX / w
                                    grabOffsetFrac = if (downFrac in liveLeft..(liveLeft + slotFrac)) {
                                        downFrac - liveLeft
                                    } else {
                                        slotFrac * 0.5f
                                    }
                                    haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                                }
                            }

                            if (dragging) {
                                change.consume()
                                val minL = innerPadFrac - 0.008f
                                val maxL = (1f - innerPadFrac - slotFrac + 0.008f).coerceAtLeast(minL)
                                val targetFrac = (cx / w - grabOffsetFrac).coerceIn(minL, maxL)
                                liveLeft = targetFrac
                                dragLeftFrac = targetFrac

                                val centerFrac = targetFrac + slotFrac * 0.5f
                                val hoveredIdx = ((centerFrac - innerPadFrac) / slotFrac)
                                    .toInt()
                                    .coerceIn(0, tabs.lastIndex)
                                if (hoveredIdx != lastNotifiedIdx) {
                                    lastNotifiedIdx = hoveredIdx
                                    haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                                    latestOnSelect(hoveredIdx)
                                }
                            }
                        }

                        longPressJob.cancel()
                        if (dragging) {
                            val releaseFrac = liveLeft
                            scope.launch { bubbleLeftFracAnim.snapTo(releaseFrac) }
                        }
                        isDragging = false
                        isExpanded = false
                    }
                }
        )
    }
}
