// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.graphics.Bitmap
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.roundToInt
import kotlin.math.sqrt

/** Größen und dunkle Fassung der Seiten. Entspricht src/pageimage.cpp im Desktop-Programm. */
object PageImage {
    // Notendateien können von überall stammen. Kein Seitenverhältnis darf die App deshalb überlasten.
    private const val MAX_HEIGHT = 8000
    private const val MAX_PIXELS = 12_000_000.0

    /** Größe der Seite bei der gewünschten Breite, im selben Verhältnis kleiner, wenn sie die Grenzen sprengt. Null bei ungültigen Vorlagen. */
    fun size(sourceWidth: Int, sourceHeight: Int, width: Int): Pair<Int, Int>? {
        if (sourceWidth <= 0 || sourceHeight <= 0 || width < 1) return null
        val ratio = sourceHeight.toDouble() / sourceWidth
        val target = min(width.toDouble(), min(MAX_HEIGHT / ratio, sqrt(MAX_PIXELS / ratio)))
        return max(1, target.toInt()) to (target * ratio).toInt().coerceIn(1, MAX_HEIGHT)
    }

    /** Hält sich ein geliefertes Bild an die Grenzen von [size]? */
    fun isPage(bitmap: Bitmap, width: Int) = bitmap.config == Bitmap.Config.ARGB_8888 && bitmap.width in 1..width && bitmap.height in 1..MAX_HEIGHT &&
        bitmap.width.toLong() * bitmap.height <= MAX_PIXELS * 1.01

    private const val PAPER = 0.118f // #1e1e1e
    private const val INK = 0.95f
    private const val CELLS = 32 // Raster für die Helligkeit des Papiers, je Richtung

    private fun red(p: Int) = p shr 16 and 0xff
    private fun green(p: Int) = p shr 8 and 0xff
    private fun blue(p: Int) = p and 0xff
    private fun luma(r: Float, g: Float, b: Float) = 0.299f * r + 0.587f * g + 0.114f * b
    private fun luma(p: Int) = luma(red(p).toFloat(), green(p).toFloat(), blue(p).toFloat()) / 255f

    /** Helligkeit, über der nur noch der angegebene Anteil der Punkte liegt. */
    private fun percentile(histogram: IntArray, count: Int, share: Float): Float {
        var rest = (count * share).toInt()
        for (i in 255 downTo 1) {
            rest -= histogram[i]
            if (rest < 0) return i / 255f
        }
        return 0f
    }

    /** [color]: Farbton des Papiers, hellster Kanal 1. [level]: Helligkeit im Ganzen. [cells]: Helligkeit im Raster. */
    private class Paper(val color: FloatArray, val level: Float, val cells: FloatArray)

    private fun neighbours(i: Int) = buildList {
        val column = i % CELLS
        if (column > 0) add(i - 1)
        if (column + 1 < CELLS) add(i + 1)
        if (i >= CELLS) add(i - CELLS)
        if (i + CELLS < CELLS * CELLS) add(i + CELLS)
    }

    /**
     * Ein Schatten wird von Zelle zu Zelle allmählich dunkler, ein Bild oder schwarzer Balken schlagartig.
     * Zellen ohne sichtbares Papier übernehmen den Wert ihrer Nachbarn.
     */
    private fun fillCells(cells: FloatArray, level: Float) {
        val known = BooleanArray(cells.size) { cells[it] >= level * 0.9f }
        val queue = cells.indices.filterTo(ArrayList()) { known[it] }
        var next = 0
        while (next < queue.size) {
            val i = queue[next++]
            for (n in neighbours(i)) {
                if (known[n] || cells[n] < cells[i] * 0.8f) continue
                known[n] = true
                queue += n
            }
        }
        next = 0
        while (next < queue.size) {
            val i = queue[next++]
            for (n in neighbours(i)) {
                if (known[n]) continue
                known[n] = true
                cells[n] = cells[i]
                queue += n
            }
        }
    }

    private fun measure(page: IntArray, width: Int, height: Int): Paper {
        val all = IntArray(256)
        val histograms = Array(CELLS * CELLS) { IntArray(256) }
        val counts = IntArray(CELLS * CELLS)
        var count = 0
        val step = max(1, min(width, height) / 800)
        for (y in 0 until height step step) {
            val row = (y.toLong() * CELLS / height).toInt()
            for (x in 0 until width step step) {
                val cell = row * CELLS + (x.toLong() * CELLS / width).toInt()
                val value = (luma(page[y * width + x]) * 255f).toInt().coerceIn(0, 255)
                ++all[value]
                ++histograms[cell][value]
                ++counts[cell]
                ++count
            }
        }
        val level = percentile(all, count, 0.3f)

        // Farbton aus den Punkten nahe der Papierhelligkeit
        var r = 0.0
        var g = 0.0
        var b = 0.0
        for (y in 0 until height step step) for (x in 0 until width step step) {
            val p = page[y * width + x]
            if (abs(luma(p) - level) > 0.06f) continue
            r += red(p)
            g += green(p)
            b += blue(p)
        }
        val highest = maxOf(r, g, b, 1.0)
        val color = floatArrayOf(max(r / highest, 0.5).toFloat(), max(g / highest, 0.5).toFloat(), max(b / highest, 0.5).toFloat())
        val cells = FloatArray(CELLS * CELLS) { if (counts[it] > 0) percentile(histograms[it], counts[it], 0.3f) else 0f }
        fillCells(cells, level)
        return Paper(color, level, cells)
    }

    // Potenzen sind auf dem Telefon teuer, 1024 Stufen genügen für 256 Helligkeiten.
    private val DARKNESS = FloatArray(1025) { (it / 1024f).pow(0.65f) }

    /**
     * Dunkle Fassung an Ort und Stelle: Papier dunkelgrau, Noten hell, Farbtöne bleiben erhalten.
     * Graues oder ungleich beleuchtetes Papier von Scans und Fotos wird vorher ausgeglichen.
     */
    fun darken(page: IntArray, width: Int, height: Int) {
        if (width < 1 || height < 1) return
        val paper = measure(page, width, height)
        // Schon dunkle Vorlagen bleiben, wie sie sind.
        if (paper.level < 0.4f) return
        val clean = paper.level > 0.99f
        fun cell(row: Int, column: Int) = paper.cells[row.coerceIn(0, CELLS - 1) * CELLS + column.coerceIn(0, CELLS - 1)]

        for (y in 0 until height) {
            val fy = (y + 0.5f) * CELLS / height - 0.5f
            val row = floor(fy).toInt()
            val wy = fy - row
            for (x in 0 until width) {
                val i = y * width + x
                val p = page[i]
                if (clean && p and 0xffffff == 0xffffff) {
                    page[i] = 0xff1e1e1e.toInt()
                    continue
                }
                var r = red(p) / 255f
                var g = green(p) / 255f
                var b = blue(p) / 255f
                if (!clean) {
                    val fx = (x + 0.5f) * CELLS / width - 0.5f
                    val column = floor(fx).toInt()
                    val wx = fx - column
                    val level = (cell(row, column) * (1 - wx) + cell(row, column + 1) * wx) * (1 - wy) +
                        (cell(row + 1, column) * (1 - wx) + cell(row + 1, column + 1) * wx) * wy
                    // Etwas unter dem Papierwert ist auch noch Papier, sonst bleibt Rauschen stehen.
                    val gain = 1f / (max(level, 0.2f) * 0.94f)
                    r = min(1f, r * gain / paper.color[0])
                    g = min(1f, g * gain / paper.color[1])
                    b = min(1f, b * gain / paper.color[2])
                }
                // Wahrgenommene Helligkeit umkehren und anheben, damit dünne Linien und graue Schrift deutlich bleiben.
                // Der Farbton bleibt, Textmarker werden zu dunklen Flächen, auf denen helle Noten lesbar sind.
                val light = luma(r, g, b)
                val highest = max(r, max(g, b)) - light
                val lowest = light - min(r, min(g, b))
                val dark = DARKNESS[((1 - light).coerceIn(0f, 1f) * 1024f).toInt()]
                // Kräftige Farben etwas dunkler, sonst wären sie fast weiß.
                val target = PAPER + dark * (INK - PAPER) - 0.25f * (highest + lowest) * dark
                var scale = 1f
                if (highest > 0) scale = min(scale, (1 - target) / highest)
                if (lowest > 0) scale = min(scale, target / lowest)
                fun channel(value: Float) = ((target + (value - light) * scale).coerceIn(0f, 1f) * 255f).roundToInt()
                page[i] = (0xff shl 24) or (channel(r) shl 16) or (channel(g) shl 8) or channel(b)
            }
        }
    }
}
