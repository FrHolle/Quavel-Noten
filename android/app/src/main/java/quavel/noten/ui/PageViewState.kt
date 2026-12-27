// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten.ui

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue

/**
 * Lage der Seite im Fenster: Blättern, Rollen und Vergrößern. Angaben in Bildpunkten.
 * Mit [perView] = 2 stehen zwei Seiten nebeneinander.
 */
class PageViewState {
    var page by mutableStateOf(0)
        private set
    var pageCount by mutableStateOf(0)
        private set
    var perView by mutableStateOf(1)
        private set
    var scale by mutableStateOf(1f)
        private set
    var x by mutableStateOf(0f)
        private set
    var y by mutableStateOf(0f)
        private set

    private var width = 0f
    private var height = 0f

    /** Höhe der Seite bei einfacher Größe, 0 solange sie noch lädt. */
    private var contentHeight = 0f
    private var toEnd = false

    val zoomed: Boolean get() = scale > 1.01f
    val hasBack: Boolean get() = page > 0
    val hasForward: Boolean get() = page + perView < pageCount

    /** Neue Noten, auf Wunsch gleich ab der Seite [start]. */
    fun reset(start: Int = 0) {
        page = start.coerceAtLeast(0)
        pageCount = 0
        scale = 1f
        x = 0f
        y = 0f
        contentHeight = 0f
        toEnd = false
    }

    fun layout(count: Int, viewWidth: Float, viewHeight: Float, pagesPerView: Int) {
        pageCount = count
        width = viewWidth
        height = viewHeight
        page = page.coerceAtMost((count - 1).coerceAtLeast(0))
        if (perView != pagesPerView) {
            perView = pagesPerView
            scale = 1f
        }
        // Zu zweit steht links immer eine ungerade Seitenzahl.
        page -= page % perView
        moveTo(x, y)
    }

    /** Die Seite ist da. Erst jetzt ist bekannt, wo ihr Ende liegt. */
    fun placed(pageHeight: Float) {
        contentHeight = pageHeight
        moveTo(x, if (toEnd) -Float.MAX_VALUE else y)
        toEnd = false
    }

    private fun clamp(value: Float, content: Float, view: Float) = if (content <= view) (view - content) / 2 else value.coerceIn(view - content, 0f)

    fun moveTo(newX: Float, newY: Float) {
        x = clamp(newX, width * scale, width)
        y = clamp(newY, contentHeight * scale, height)
    }

    fun moveBy(dx: Float, dy: Float) = moveTo(x + dx, y + dy)

    /** Vergrößert um den Punkt unter den Fingern. */
    fun zoomBy(factor: Float, centerX: Float, centerY: Float) {
        val next = (scale * factor).coerceIn(1f, MAX_SCALE)
        val ratio = next / scale
        scale = next
        moveTo(centerX - (centerX - x) * ratio, centerY - (centerY - y) * ratio)
    }

    fun toggleZoom(centerX: Float, centerY: Float) = zoomBy(if (zoomed) 1f / scale else 2f, centerX, centerY)

    fun go(to: Int, end: Boolean = false) {
        val target = to - to.mod(perView)
        if (target !in 0 until pageCount || target == page) return
        page = target
        toEnd = end
        moveTo(0f, 0f)
    }

    /** Erst die Seite hinunter, dann zur nächsten. */
    fun forward() {
        val bottom = height - contentHeight * scale
        if (y > bottom + 1 && contentHeight * scale > height) moveBy(0f, -height * STEP) else go(page + perView)
    }

    fun back() {
        if (y < -1) moveBy(0f, height * STEP) else go(page - perView, end = true)
    }

    fun nextPage() = go(page + perView)
    fun previousPage() = go(page - perView)

    companion object {
        const val MAX_SCALE = 4f
        private const val STEP = 0.9f
    }
}
