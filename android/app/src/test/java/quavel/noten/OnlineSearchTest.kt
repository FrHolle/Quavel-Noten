// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** Entspricht tests/online_test.cpp. Im Test geht keine Anfrage nach draußen. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class OnlineSearchTest {
    private val mutopia = """<table class="outer-table"><tr><td><table class="table-bordered result-table">
<tr><td>F&uuml;r <b>Elise</b></td><td>by L. V. Beethoven (1770–1827)</td><td>WoO 59</td><td>&nbsp;</td></tr><tr>
<td>for Piano</td><td>1810</td><td>Classical</td><td></td></tr><tr>
<td>Breitkopf</td><td><a href="../legal.html#publicdomain">Public Domain</a></td><td><a href="piece-info.cgi?id=931">More Information</a></td><td>2015/08/18</td></tr><tr>
<td><a href="https://www.mutopiaproject.org/ftp/a/a-let.pdf">Letter</a></td><td><a href="https://www.mutopiaproject.org/ftp/a/a-a4.pdf">A4</a></td>
<td><a href="https://example.org/ftp/b-a4.pdf">fremd</a></td><td><a href="http://www.mutopiaproject.org/ftp/c-a4.pdf">unverschlüsselt</a></td></tr></table></td></tr></table>"""
    private val imslp = """{"query":{"search":[{"ns":0,"title":"Für Elise, WoO 59 (Beethoven, Ludwig van)"},{"ns":0,"title":"Ohne Klammer?/../x"}]}}"""
    private val songsterr = """{"records":[{"songId":1664,"artist":"The Änonymous","title":"Green / Sleeves!","hasChords":true,"tracks":[{"instrument":"Guitar"},{"instrument":"Guitar"},{"instrument":"Bass"}]},{"songId":0,"title":"x"}]}"""

    @Test
    fun parses() {
        assertEquals(
            listOf(
                OnlineHit(
                    OnlineSource.MUTOPIA, "Für Elise, WoO 59", "L. V. Beethoven (1770–1827)", "Piano", "Public Domain",
                    "https://www.mutopiaproject.org/cgibin/piece-info.cgi?id=931", "https://www.mutopiaproject.org/ftp/a/a-a4.pdf",
                ),
            ),
            OnlineSearch.parse(OnlineSource.MUTOPIA, mutopia),
        )
        val works = OnlineSearch.parse(OnlineSource.IMSLP, imslp)!!
        assertEquals(2, works.size)
        assertEquals("Für Elise, WoO 59", works[0].title)
        assertEquals("Beethoven, Ludwig van", works[0].person)
        assertEquals("https://imslp.org/wiki/F%C3%BCr_Elise,_WoO_59_(Beethoven,_Ludwig_van)", works[0].page)
        assertNull(works[0].pdf)
        assertTrue(works[1].page.startsWith("https://imslp.org/wiki/Ohne_Klammer%3F%2F"))
        val tabs = OnlineSearch.parse(OnlineSource.SONGSTERR, songsterr)!!
        assertEquals("Guitar, Bass, Akkorde", tabs.single().instruments)
        assertEquals("https://www.songsterr.com/a/wsa/anonymous-green-sleeves-tab-s1664", tabs.single().page)
    }

    @Test
    fun rejectsUnknownAnswers() {
        for (source in OnlineSource.entries) for (data in listOf("", "<html>Bitte warten</html>", "{\"error\":{}}", "<".repeat(5000))) {
            assertNull(OnlineSearch.parse(source, data))
        }
    }

    @Test(timeout = 5_000)
    fun manyOpenCells() {
        for (cell in listOf("<td>", "<td")) assertTrue(OnlineSearch.parse(OnlineSource.MUTOPIA, "outer-table" + ("result-table" + cell.repeat(2000)).repeat(200))!!.isEmpty())
    }

    @Test(timeout = 20_000)
    fun oversized() {
        OnlineSearch.parse(OnlineSource.MUTOPIA, "outer-table" + ("result-table" + "<td>".repeat(5000)).repeat(200))
        OnlineSearch.parse(OnlineSource.MUTOPIA, "outer-table result-table" + "<td href=\"".repeat(400_000))
        assertNull(OnlineSearch.parse(OnlineSource.IMSLP, "{\"a\":" + "[".repeat(4_000_000)))
        OnlineSearch.searchTitle("( - live [".repeat(400_000))
        OnlineSearch.searchText(OnlineSource.MUTOPIA, OnlineQuery("a ".repeat(400_000), "I ,".repeat(400_000)))
    }

    @Test
    fun searchTexts() {
        assertEquals("Greensleeves", OnlineSearch.searchTitle("Greensleeves (Remastered 2009)"))
        assertEquals("Greensleeves", OnlineSearch.searchTitle("Greensleeves - Live at Home"))
        assertEquals("Sonata No. 14, Op. 27 No. 2", OnlineSearch.searchTitle("Sonata No. 14, Op. 27 No. 2: I. Adagio sostenuto"))
        assertEquals("Lied (An die Freude)", OnlineSearch.searchTitle("Lied (An die Freude)"))
        assertEquals("(Live)", OnlineSearch.searchTitle("(Live)"))
        val query = OnlineQuery("Für Elise", "Eine Pianistin", "Ludwig van Beethoven (1770-1827)")
        assertEquals("Fur Elise Beethoven", OnlineSearch.searchText(OnlineSource.MUTOPIA, query))
        assertEquals("Für Elise Beethoven", OnlineSearch.searchText(OnlineSource.IMSLP, query))
        assertEquals("Für Elise Eine Pianistin", OnlineSearch.searchText(OnlineSource.SONGSTERR, query))
        assertEquals("a Bach", OnlineSearch.searchText(OnlineSource.IMSLP, OnlineQuery("a", "Bach, Johann Sebastian")))
        assertEquals("a Strauss", OnlineSearch.searchText(OnlineSource.IMSLP, OnlineQuery("a", "", "Johann Strauss II")))
        assertTrue(OnlineSearch.searchUrl(OnlineSource.IMSLP, "A+B & C").endsWith("srsearch=A%2BB%20%26%20C"))
    }

    @Test
    fun onlyOwnAddresses() {
        val host = OnlineSource.MUTOPIA.host
        assertTrue(OnlineSearch.isAllowed("https://$host/a.pdf", host))
        for (url in listOf("http://$host/a.pdf", "https://example.org/a.pdf", "https://$host.example.org/a.pdf", "https://x@$host/a.pdf", "https://$host:444/a", "file:///etc/hostname", "")) {
            assertFalse(url, OnlineSearch.isAllowed(url, host))
        }
    }
}
