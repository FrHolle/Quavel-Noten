// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten.ui

import android.graphics.Bitmap
import androidx.compose.animation.core.AnimationState
import androidx.compose.animation.core.animateDecay
import androidx.compose.animation.core.exponentialDecay
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.calculateCentroid
import androidx.compose.foundation.gestures.calculatePan
import androidx.compose.foundation.gestures.calculateZoom
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.input.pointer.PointerEventType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.input.pointer.positionChanged
import androidx.compose.ui.input.pointer.util.VelocityTracker
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import kotlin.math.abs
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull
import quavel.noten.Pages
import quavel.noten.SheetDoc

/** Ab dieser Breite und Höhe stehen im Querformat zwei Seiten nebeneinander. Auf quer gehaltenen Telefonen wären sie zu klein zum Lesen. */
private val TWO_PAGES = 840.dp
private val TWO_PAGES_HEIGHT = 480.dp

/** Die gezeichneten Seiten samt der Angabe, wozu sie gehören. */
private class Shown(val doc: SheetDoc, val page: Int, val bitmaps: List<Bitmap>)

/**
 * Zeigt ein Notenblatt. Tippen am Rand blättert, in der Mitte schaltet [onTapCenter] um, Doppeltippen vergrößert,
 * Wischen blättert oder rollt. [twoPages] erlaubt zwei Seiten nebeneinander.
 */
@Composable
fun SheetPages(
    doc: SheetDoc,
    pages: Pages,
    dark: Boolean,
    state: PageViewState,
    modifier: Modifier = Modifier,
    twoPages: Boolean = true,
    onTapCenter: () -> Unit = {},
    onFailed: () -> Unit = {},
) {
    BoxWithConstraints(modifier.fillMaxSize().clipToBounds(), contentAlignment = Alignment.Center) {
        val width = constraints.maxWidth
        val height = constraints.maxHeight
        val perView = if (twoPages && doc.pageCount > 1 && maxWidth >= TWO_PAGES && maxHeight >= TWO_PAGES_HEIGHT && maxWidth > maxHeight) 2 else 1
        val slot = width / perView
        SideEffect { state.layout(doc.pageCount, width.toFloat(), height.toFloat(), perView) }

        var shown by remember { mutableStateOf<Shown?>(null) }
        // Vergrößert wird schärfer nachgezeichnet, in einer Stufe, damit nicht jede Fingerbewegung neu zeichnet.
        val sharp = state.scale > 1.4f
        val first = state.page
        LaunchedEffect(doc, first, slot, height, perView, dark, sharp) {
            val count = min(perView, doc.pageCount - first)
            val bitmaps = (0 until count).map { pages.page(doc, first + it, if (sharp) slot * 2 else slot, dark) }
            if (bitmaps.any { it == null }) {
                // Reicht der Speicher nur für die scharfe Fassung nicht, bleibt die normale stehen.
                if (!sharp) onFailed()
                return@LaunchedEffect
            }
            val list = bitmaps.filterNotNull()
            shown = Shown(doc, first, list)
            state.placed(if (perView == 2) height.toFloat() else slot.toFloat() * list[0].height / list[0].width)
            // Die nächsten Seiten schon bereitlegen, damit das Blättern nicht wartet.
            if (!sharp) for (next in first + perView until min(first + 2 * perView, doc.pageCount)) pages.page(doc, next, slot, dark)
        }

        val scope = rememberCoroutineScope()
        val tapCenter by rememberUpdatedState(onTapCenter)
        val description = "Seite ${first + 1} von ${doc.pageCount}"
        val divider = MaterialTheme.colorScheme.outlineVariant
        Canvas(
            Modifier.fillMaxSize()
                .semantics { contentDescription = description }
                .pointerInput(state) {
                    awaitPointerEventScope {
                        while (true) {
                            val event = awaitPointerEvent()
                            if (event.type != PointerEventType.Scroll) continue
                            val delta = event.changes.first().scrollDelta
                            state.moveBy(-delta.x * 64.dp.toPx(), -delta.y * 64.dp.toPx())
                            event.changes.forEach { it.consume() }
                        }
                    }
                }
                .pointerInput(state) {
                    var fling: Job? = null
                    val swipe = 56.dp.toPx()
                    awaitEachGesture {
                        val down = awaitFirstDown()
                        fling?.cancel()
                        val velocity = VelocityTracker()
                        velocity.addPosition(down.uptimeMillis, down.position)
                        var totalX = 0f
                        var totalY = 0f
                        var moving = false
                        var pinched = false
                        var up = down
                        while (true) {
                            val event = awaitPointerEvent()
                            val pressed = event.changes.filter { it.pressed }
                            if (pressed.isEmpty()) {
                                up = event.changes.first()
                                break
                            }
                            if (pressed.size > 1) {
                                pinched = true
                                val center = event.calculateCentroid()
                                state.zoomBy(event.calculateZoom(), center.x, center.y)
                            }
                            val pan = event.calculatePan()
                            totalX += pan.x
                            totalY += pan.y
                            if (!moving && (pinched || max(abs(totalX), abs(totalY)) > viewConfiguration.touchSlop)) moving = true
                            if (moving) {
                                state.moveBy(if (state.zoomed) pan.x else 0f, pan.y)
                                velocity.addPosition(pressed.first().uptimeMillis, pressed.first().position)
                                event.changes.forEach { if (it.positionChanged()) it.consume() }
                            }
                        }
                        if (pinched) return@awaitEachGesture
                        if (moving) {
                            if (!state.zoomed && abs(totalX) > swipe && abs(totalX) > abs(totalY) * 1.5f) {
                                if (totalX < 0) state.nextPage() else state.previousPage()
                                return@awaitEachGesture
                            }
                            val speed = velocity.calculateVelocity()
                            fling = scope.launch {
                                var lastY = 0f
                                AnimationState(0f, speed.y).animateDecay(exponentialDecay()) {
                                    state.moveBy(0f, value - lastY)
                                    lastY = value
                                }
                            }
                            return@awaitEachGesture
                        }
                        if (up.uptimeMillis - down.uptimeMillis > viewConfiguration.longPressTimeoutMillis) return@awaitEachGesture
                        val at = down.position
                        // Am Rand zählt jeder Tipp sofort, auf Doppeltippen wird nur in der Mitte gewartet.
                        if (!state.zoomed && at.x < size.width * EDGE) return@awaitEachGesture state.back()
                        if (!state.zoomed && at.x > size.width * (1 - EDGE)) return@awaitEachGesture state.forward()
                        val second = withTimeoutOrNull(viewConfiguration.doubleTapTimeoutMillis) { awaitFirstDown() }
                        if (second == null) return@awaitEachGesture tapCenter()
                        second.consume()
                        state.toggleZoom(at.x, at.y)
                        // Bis zum Loslassen gehört alles zum Doppeltippen.
                        while (awaitPointerEvent().changes.any { it.pressed }) Unit
                    }
                },
        ) {
            val now = shown ?: return@Canvas
            // Beim Blättern bleibt die alte Seite bis zur neuen stehen, beim Wechsel des Blattes nicht.
            if (now.doc !== doc) return@Canvas
            val scale = state.scale
            now.bitmaps.forEachIndexed { i, bitmap ->
                val slotWidth = slot * scale
                val slotHeight = if (perView == 2) height * scale else slotWidth * bitmap.height / bitmap.width
                val fit = min(slotWidth / bitmap.width, slotHeight / bitmap.height)
                val w = bitmap.width * fit
                val h = bitmap.height * fit
                // Zwei Seiten stoßen in der Mitte aneinander wie im Heft.
                val left = state.x + when {
                    perView == 1 -> 0f
                    now.bitmaps.size == 1 -> (width * scale - w) / 2
                    i == 0 -> slotWidth - w
                    else -> slotWidth
                }
                drawImage(
                    bitmap.asImageBitmap(),
                    dstOffset = IntOffset(left.roundToInt(), (state.y + (slotHeight - h) / 2).roundToInt()),
                    dstSize = IntSize(w.roundToInt(), h.roundToInt()),
                    filterQuality = FilterQuality.Medium,
                )
            }
            if (now.bitmaps.size == 2) {
                val middle = state.x + slot * scale
                drawLine(divider, androidx.compose.ui.geometry.Offset(middle, 0f), androidx.compose.ui.geometry.Offset(middle, size.height), 1.dp.toPx())
            }
        }
    }
}

/** Anteil der Breite, der am Rand zum Blättern dient. */
private const val EDGE = 0.25f
