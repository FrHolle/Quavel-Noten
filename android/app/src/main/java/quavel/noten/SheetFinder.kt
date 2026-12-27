// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import java.text.Normalizer
import java.util.Locale

/** Längere Namen und Titel werden gekürzt. Dateisysteme erlauben ohnehin nur 255 Zeichen. */
const val MAX_NAME = 300

private val CONTROL = Regex("\\p{C}")

/** Text aus anderen Apps und Dateien für die Anzeige: eine Zeile ohne Steuerzeichen, begrenzt. */
fun singleLine(text: String, max: Int) = text.take(max).replace(CONTROL, " ").trim()

/** Eine Datei im Notenordner oder einzeln gewählt. [dir] unterscheidet gleichnamige Dateien in verschiedenen Unterordnern. */
data class SheetFile(val name: String, val uri: String, val dir: String = "") {
    val suffix: String get() = name.substringAfterLast('.', "").lowercase(Locale.ROOT)
    val base: String get() = name.substringBeforeLast('.')
}

/** Ein Notenblatt: eine Datei oder mehrere Bilder, die zusammen die Seiten ergeben. [suggested]: Name passt nur ungefähr. */
data class Sheet(val files: List<SheetFile>, val suggested: Boolean = false) {
    val label: String get() = files.first().name + if (files.size > 1) " (${files.size} Bilder)" else ""
}

private val IMAGES = setOf("png", "jpg", "jpeg", "webp", "bmp", "gif")
private val TEXTS = setOf("txt", "tab")

/** Zeigen nur andere Programme. TIFF kann Android nicht selbst lesen. */
private val EXTERNAL = setOf("musicxml", "mxl", "mscz", "gp", "gp3", "gp4", "gp5", "gpx", "tif", "tiff")

val SheetFile.isPdf get() = suffix == "pdf"
val SheetFile.isImage get() = suffix in IMAGES
val SheetFile.isText get() = suffix in TEXTS
val SheetFile.isShown get() = isPdf || isImage || isText
val SheetFile.isSheet get() = isShown || suffix in EXTERNAL

private const val MAX_SUGGESTIONS = 5
private val PAGE = Regex("(.+)[-_]\\d+")
private val SHORT_PAGE = Regex("(.+)[-_]\\d{1,3}")
private val SPACES = Regex("\\s+")

/** Namen vergleichbar machen: Groß- und Kleinschreibung, Unterstriche, doppelte Leerzeichen und zerlegte Umlaute. */
private fun normalized(name: String) =
    Normalizer.normalize(name, Normalizer.Form.NFC).replace('_', ' ').trim().replace(SPACES, " ").lowercase(Locale.ROOT)

/** Zahlen zählen als Zahlen: "Lied-2" steht vor "Lied-10". */
val NATURAL_ORDER = Comparator<String> { a, b ->
    var i = 0
    var j = 0
    while (i < a.length && j < b.length) {
        if (a[i] in '0'..'9' && b[j] in '0'..'9') {
            val x = a.substring(i).takeWhile { it in '0'..'9' }
            val y = b.substring(j).takeWhile { it in '0'..'9' }
            val m = x.trimStart('0')
            val n = y.trimStart('0')
            val order = if (m.length != n.length) m.length - n.length else m.compareTo(n)
            if (order != 0) return@Comparator order
            i += x.length
            j += y.length
        } else {
            val order = a[i++].lowercaseChar().compareTo(b[j++].lowercaseChar())
            if (order != 0) return@Comparator order
        }
    }
    (a.length - i) - (b.length - j)
}

private fun rank(sheet: Sheet): Int = sheet.files.first().let { if (it.isPdf) 0 else if (it.isImage) 1 else if (it.isText) 2 else 3 }

/**
 * Reihenfolge: Zuordnungen, genaue Treffer, Vorschläge. Bilder "Lied-1.png", "Lied-2.png" gelten als Seiten eines Blattes,
 * so exportieren Notenprogramme. Entspricht src/sheetfinder.cpp im Desktop-Programm.
 */
fun findSheets(folder: List<SheetFile>, title: String, artist: String, assigned: List<SheetFile> = emptyList()): List<Sheet> {
    val result = mutableListOf<Sheet>()
    // Zusammen zugeordnete Bilder sind die Seiten eines Blattes, alles andere steht für sich.
    val (images, others) = assigned.sortedWith(compareBy(NATURAL_ORDER) { it.name }).partition { it.isImage }
    if (images.isNotEmpty()) result += Sheet(images)
    others.forEach { result += Sheet(listOf(it)) }
    if (title.isBlank()) return result

    val song = title.take(MAX_NAME)
    val person = artist.take(MAX_NAME)
    val names = setOf(normalized(song), normalized("$person - $song"))
    val matcher = NameMatcher(song, person)
    val files = folder.filter { it.isSheet && it.name.length <= MAX_NAME }.sortedWith(compareBy(NATURAL_ORDER) { it.name })

    fun group(file: SheetFile, base: String) = "${file.dir}/$base.${file.suffix}"
    val exact = LinkedHashMap<String, MutableList<SheetFile>>()
    val scored = LinkedHashMap<String, Pair<Int, MutableList<SheetFile>>>()
    for (file in files) {
        val page = if (file.isImage) PAGE.matchEntire(file.base)?.groupValues?.get(1) else null
        if (normalized(file.base) in names) exact[file.uri] = mutableListOf(file)
        else if (page != null && normalized(page) in names) exact.getOrPut(group(file, page)) { mutableListOf() } += file

        val shortPage = if (file.isImage) SHORT_PAGE.matchEntire(file.base)?.groupValues?.get(1) else null
        val pageScore = shortPage?.let(matcher::score) ?: 0
        if (pageScore > 0) {
            scored.getOrPut(group(file, shortPage!!)) { pageScore to mutableListOf() }.second += file
        } else {
            val score = matcher.score(file.base)
            if (score > 0) scored[file.uri] = score to mutableListOf(file)
        }
    }

    val known = assigned.mapTo(HashSet()) { it.uri }
    fun add(sheet: Sheet): Boolean {
        if (sheet.files.all { it.uri in known }) return false
        known += sheet.files.map { it.uri }
        result += sheet
        return true
    }
    exact.values.map { Sheet(it) }.sortedBy(::rank).forEach { add(it) }
    var suggestions = 0
    for ((_, sheet) in scored.values.sortedByDescending { it.first }) {
        if (suggestions == MAX_SUGGESTIONS) break
        if (add(Sheet(sheet, suggested = true))) ++suggestions
    }
    return result
}
