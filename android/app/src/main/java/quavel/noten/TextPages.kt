// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import java.nio.ByteBuffer
import java.nio.charset.CharacterCodingException
import java.nio.charset.Charset

/** Tabs und Akkorde als Text, in Seiten zerlegt. Entspricht src/textpage.cpp im Desktop-Programm. */
object TextPages {
    const val MAX_BYTES = 1_000_000
    const val MIN_COLUMNS = 72
    private const val MAX_COLUMNS = 140 // Längere Zeilen werden umbrochen
    private const val MAX_PAGES = 500
    private const val LINES = 64 // Zeilen je Seite

    /** Leer, wenn die Datei leer, zu groß oder kein Text ist. */
    fun split(data: ByteArray): List<String> {
        if (data.size > MAX_BYTES) return emptyList()
        val lines = lines(decode(data) ?: return emptyList())
        val pages = mutableListOf<String>()
        var start = 0
        while (start < lines.size && pages.size < MAX_PAGES) {
            var end = minOf(start + LINES, lines.size)
            // Möglichst an einer Leerzeile trennen, damit Systeme zusammenbleiben.
            if (end < lines.size) end = (end downTo start + LINES * 2 / 3 + 1).firstOrNull { lines[it].isBlank() } ?: end
            pages += lines.subList(start, end).joinToString("\n")
            start = end
            while (start < lines.size && lines[start].isBlank()) ++start
        }
        return pages
    }

    private fun decode(data: ByteArray): String? {
        fun starts(vararg bytes: Int) = data.size >= bytes.size && bytes.indices.all { data[it] == bytes[it].toByte() }
        if (starts(0xef, 0xbb, 0xbf)) return String(data, 3, data.size - 3, Charsets.UTF_8)
        if (starts(0xff, 0xfe) || starts(0xfe, 0xff)) return String(data, Charsets.UTF_16)
        // Ohne diese Angabe enthält Text keine Nullbytes, andere Dateien fast immer.
        if (data.any { it == 0.toByte() }) return null
        return try {
            Charsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(data)).toString()
        } catch (_: CharacterCodingException) {
            String(data, Charset.forName("ISO-8859-1"))
        }
    }

    private fun lines(text: String): List<String> {
        val lines = mutableListOf<String>()
        val line = StringBuilder()
        for (c in text.replace("\r\n", "\n").replace('\r', '\n')) {
            if (c == '\n' || line.length >= MAX_COLUMNS) {
                lines += line.toString()
                line.clear()
                if (c == '\n') continue
            }
            if (c == '\t') repeat(8 - line.length % 8) { line.append(' ') }
            // Auch Steuerzeichen für die Schreibrichtung fallen weg, sie würden die Spalten verschieben.
            else if (c.category != CharCategory.CONTROL && c.category != CharCategory.FORMAT) line.append(c)
        }
        if (line.isNotEmpty()) lines += line.toString()
        return lines.dropLastWhile { it.isBlank() }
    }
}
