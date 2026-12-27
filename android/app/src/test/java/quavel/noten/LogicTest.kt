// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import quavel.noten.ui.PageViewState

/** Entspricht den Prüfungen in tests/noten_test.cpp und tests/page_test.cpp. */
class LogicTest {
    private fun f(path: String) = SheetFile(path.substringAfterLast('/'), path, path.substringBeforeLast('/', ""))
    private val folder = listOf(
        "Pop/Drei-10.png", "Pop/Drei-2.png", "Pop/Drei-1.png", "Etüde 1.png", "Etüde 2.png", "Test - Vier.pdf", "Ganz anders.pdf",
        "Sturmvogel Noten Trompete.pdf", "Möwenflug.pdf", "Test - Möwenflug (Gitarre).pdf", "Pop/Noten Nebelhorn-1.png", "Pop/Noten Nebelhorn-2.png",
        "Zwei.musicxml", "Zwei.pdf", "Zweite Stimme.pdf", "Vier.exe",
    ).map(::f)

    private fun find(title: String, assigned: List<SheetFile> = emptyList()) = findSheets(folder, title, "Test", assigned)
    private fun sheet(vararg names: String, suggested: Boolean = false) = Sheet(names.map(::f), suggested)

    @Test
    fun finder() {
        val pages = sheet("Pop/Drei-1.png", "Pop/Drei-2.png", "Pop/Drei-10.png")
        assertEquals(listOf(pages), find("Drei"))
        assertEquals(listOf(sheet("Etüde 2.png")), find("Etüde 2"))
        assertEquals(listOf(sheet("Test - Vier.pdf")), find("Vier"))
        assertEquals(listOf(sheet("Zwei.pdf"), sheet("Zwei.musicxml")), find("zwei"))
        assertEquals(emptyList<Sheet>(), find(""))
        assertEquals(emptyList<Sheet>(), find("Fehlt"))
        // Zuordnung steht vorn, Bilder sind Seiten in der richtigen Reihenfolge
        assertEquals(sheet("Ganz anders.pdf"), find("Zwei", listOf(f("Ganz anders.pdf"))).first())
        assertEquals(listOf(pages), find("Fehlt", listOf(f("Pop/Drei-10.png"), f("Pop/Drei-1.png"), f("Pop/Drei-2.png"))))
    }

    @Test
    fun suggestions() {
        // Genauer Treffer vor Vorschlag, jede Datei nur einmal
        val both = find("Möwenflug")
        assertEquals(listOf(sheet("Möwenflug.pdf"), sheet("Test - Möwenflug (Gitarre).pdf", suggested = true)), both)
        val chosen = find("Möwenflug", both[1].files)
        assertEquals(listOf(sheet("Test - Möwenflug (Gitarre).pdf"), sheet("Möwenflug.pdf")), chosen)
        assertEquals(listOf(sheet("Pop/Noten Nebelhorn-1.png", "Pop/Noten Nebelhorn-2.png", suggested = true)), find("Nebelhorn"))
        assertEquals(5, findSheets(List(9) { f("$it/Sturmvogel Noten.pdf") }, "Sturmvogel", "").size)
    }

    @Test
    fun textPages() {
        fun split(text: String) = TextPages.split(text.toByteArray())
        fun bytes(vararg b: Int) = ByteArray(b.size) { b[it].toByte() }
        assertEquals(listOf("e|--0--|\n        B"), split("e|--0--|\r\n\tB\r\n\r\n"))
        assertEquals(listOf("Grüße"), split("Grüße"))
        assertEquals(listOf("Grüße"), TextPages.split("Grüße".toByteArray(Charsets.ISO_8859_1)))
        assertEquals(listOf("A"), TextPages.split(bytes(0xff, 0xfe, 'A'.code, 0)))
        assertTrue(TextPages.split(bytes('P'.code, 'K'.code, 0, 1)).isEmpty())
        assertTrue(split("x".repeat(1_000_001)).isEmpty())
        assertTrue(split(" \n\n").isEmpty())
        // Systeme aus sechs Zeilen bleiben zusammen, nichts geht verloren
        val pages = split(("|--1--|\n".repeat(6) + "\n").repeat(40))
        assertTrue(pages.size > 1)
        pages.forEach { page -> assertEquals(0, page.lines().count { it == "|--1--|" } % 6) }
        assertEquals(240, pages.sumOf { page -> page.lines().count { it == "|--1--|" } })
        for (data in listOf("x\n".repeat(400_000), "x".repeat(900_000))) assertTrue(split(data).size in 1..500)
    }

    @Test
    fun pageSizes() {
        assertEquals(1000 to 1414, PageImage.size(1000, 1414, 1000))
        for ((w, h) in listOf(1 to 1_000_000, 1_000_000 to 1, 30_000 to 30_000)) {
            val (width, height) = PageImage.size(w, h, 4000)!!
            assertTrue(width >= 1 && height in 1..8000 && width.toLong() * height <= 12_100_000)
        }
        assertEquals(null, PageImage.size(0, 5, 100))
    }

    private fun luma(p: Int) = ((p shr 16 and 255) * 299 + (p shr 8 and 255) * 587 + (p and 255) * 114) / 1000

    @Test
    fun darkPages() {
        fun gray(v: Int) = (255 shl 24) or (v shl 16) or (v shl 8) or v
        val size = 200
        // Weißes, graues und schattiges Papier werden gleich dunkel, die Noten hell.
        for (paper in listOf<(Int) -> Int>({ 255 }, { 200 }, { 230 - it / 4 })) {
            val page = IntArray(size * size) { i -> if (i / size % 20 == 0) gray(20) else gray(paper(i % size)) }
            PageImage.darken(page, size, size)
            for (x in listOf(5, 100, 195)) {
                assertTrue("Papier ${luma(page[10 * size + x])}", luma(page[10 * size + x]) in 25..50)
                assertTrue("Note ${luma(page[20 * size + x])}", luma(page[20 * size + x]) > 200)
            }
        }
        // Rot bleibt rot, schon dunkle Vorlagen bleiben unverändert.
        val red = IntArray(size * size) { if (it % 10 == 0) 0xffc00000.toInt() else gray(255) }
        PageImage.darken(red, size, size)
        assertTrue((red[0] shr 16 and 255) > (red[0] and 255) + 60)
        val black = IntArray(size * size) { gray(if (it % 10 == 0) 240 else 10) }
        val copy = black.copyOf()
        PageImage.darken(black, size, size)
        assertTrue(black.contentEquals(copy))
    }

    @Test
    fun paging() {
        val view = PageViewState()
        view.layout(5, 1000f, 1000f, 1)
        view.placed(1500f)
        assertFalse(view.hasBack)
        // Erst die Seite hinunter, dann zur nächsten. Zurück beginnt am Ende der vorigen.
        view.forward()
        assertEquals(-500f, view.y)
        view.forward()
        assertEquals(1, view.page)
        view.placed(1500f)
        assertEquals(0f, view.y)
        view.back()
        assertEquals(0, view.page)
        view.placed(1500f)
        assertEquals(-500f, view.y)
        view.back()
        view.back()
        assertEquals(0, view.page)
        // Passt die Seite ganz hinein, steht sie in der Mitte und blättert sofort.
        view.placed(600f)
        assertEquals(200f, view.y)
        view.forward()
        assertEquals(1, view.page)
        // Drehen des Tablets: zwei Seiten, links immer eine ungerade Seitenzahl
        view.layout(5, 2000f, 1000f, 2)
        view.placed(1000f)
        assertEquals(0, view.page)
        view.forward()
        view.forward()
        assertEquals(4, view.page)
        assertFalse(view.hasForward)
        view.forward()
        assertEquals(4, view.page)
        view.back()
        assertEquals(2, view.page)
    }

    @Test
    fun zooming() {
        val view = PageViewState()
        view.layout(1, 1000f, 1000f, 1)
        view.placed(1000f)
        view.toggleZoom(1000f, 1000f)
        assertEquals(2f, view.scale)
        assertEquals(-1000f, view.x)
        view.moveBy(5000f, 5000f)
        assertEquals(0f, view.x)
        view.zoomBy(100f, 0f, 0f)
        assertEquals(PageViewState.MAX_SCALE, view.scale)
        view.toggleZoom(0f, 0f)
        assertEquals(1f, view.scale)
        assertEquals(0f, view.x)
    }

    @Test
    fun names() {
        assertEquals("AC - DC - Was", safeName("AC/DC | Was?."))
        assertEquals("", safeName(" .. "))
        assertTrue(safeName("ü".repeat(300)).toByteArray().size <= 200)
        assertEquals(Settings.key(Track("1", "Lied", "Test")), Settings.key(Track("2", "lied ", "Test")))
        assertTrue(Settings.key(Track("1", "", "")) != Settings.key(Track("2", "", "")))
    }

    @Test
    fun resumedPage() {
        val view = PageViewState()
        view.reset(3)
        view.layout(5, 1000f, 1000f, 1)
        assertEquals(3, view.page)
        // Inzwischen zwei Seiten nebeneinander, oder die Datei ist kürzer geworden
        view.reset(3)
        view.layout(5, 2000f, 1000f, 2)
        assertEquals(2, view.page)
        view.reset(9)
        view.layout(4, 2000f, 1000f, 2)
        assertEquals(2, view.page)
        view.reset()
        assertEquals(0, view.page)
    }
}
