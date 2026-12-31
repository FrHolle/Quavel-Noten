// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.content.ComponentName
import android.graphics.Bitmap
import android.media.MediaMetadata
import android.media.session.PlaybackState
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithText
import kotlin.random.Random
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import quavel.noten.ui.NotenTheme
import quavel.noten.ui.OnlineActions
import quavel.noten.ui.OnlineScreen
import quavel.noten.ui.OnlineState
import quavel.noten.ui.PageViewState

/** Ungewöhnliche Eingaben. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], qualifiers = "w411dp-h891dp-xhdpi")
class RobustTest {
    @get:Rule
    val rule = createComposeRule()

    private object NoPages : Pages {
        override suspend fun page(doc: SheetDoc, page: Int, width: Int, dark: Boolean) = null
    }

    @Test
    fun naturalOrderIsConsistent() {
        val random = Random(1)
        val signs = "019a٣९-_ Z"
        val names = List(60) { String(CharArray(random.nextInt(1, 5)) { signs[random.nextInt(signs.length)] }) }
        for (a in names) for (b in names) {
            assertEquals(Integer.signum(NATURAL_ORDER.compare(a, b)), -Integer.signum(NATURAL_ORDER.compare(b, a)))
            for (c in names) if (NATURAL_ORDER.compare(a, b) <= 0 && NATURAL_ORDER.compare(b, c) <= 0) assertTrue("$a|$b|$c", NATURAL_ORDER.compare(a, c) <= 0)
        }
    }

    @Test
    fun repeatedHits() {
        val works = """{"query":{"search":[{"title":"Lied (Kunz)"},{"title":"Lied (Kunz)"}]}}"""
        val tabs = """{"records":[{"songId":7,"title":"Lied"},{"songId":7,"title":"Lied"}]}"""
        val hits = OnlineSearch.parse(OnlineSource.IMSLP, works)!! + OnlineSearch.parse(OnlineSource.SONGSTERR, tabs)!!
        rule.setContent { NotenTheme(false) { OnlineScreen(OnlineState(hits = hits, searched = true), OnlineActions(), PageViewState(), NoPages) } }
        rule.waitForIdle()
        assertEquals(2, hits.size)
        rule.onNodeWithText("Kunz").assertExists()
    }

    @Test
    fun longNames() {
        val folder = List(300) { SheetFile("Grüne Straße Noten $it.pdf", "$it") }
        for (text in listOf("a ".repeat(200_000), "(a)".repeat(100_000), " ".repeat(200_000) + "x", "feat ".repeat(100_000), "1-".repeat(100_000), "x".repeat(500_000))) {
            val start = System.nanoTime()
            findSheets(folder, text, text)
            findSheets(listOf(SheetFile("$text.pdf", "a")), "Grüne Straße", "Kunz")
            safeName(text)
            val ms = (System.nanoTime() - start) / 1_000_000
            assertTrue("${text.take(6)}: $ms ms", ms < 2000)
        }
    }

    @Test
    fun shortNames() {
        assertEquals("Lied.pdf", shortName("Lied.pdf"))
        assertEquals("a b.pdf", shortName("a\u202eb.pdf"))
        assertTrue(SheetFile(shortName("x".repeat(100_000) + ".pdf"), "").isPdf)
        assertTrue(shortName("x".repeat(100_000)).length <= 255)
    }

    @Test
    fun playerDetails() {
        fun meta(title: String, artist: String?) = MediaMetadata.Builder().putString(MediaMetadata.METADATA_KEY_MEDIA_ID, "7")
            .putText(MediaMetadata.METADATA_KEY_TITLE, title).apply { artist?.let { putText(MediaMetadata.METADATA_KEY_ARTIST, it) } }.build()
        assertEquals(Track("7", "Lied", "Kunz"), PlayerLink.track(meta("Lied", "Kunz")))
        assertEquals(Track("7", "a b", ""), PlayerLink.track(meta("a\nb", null)))
        assertEquals(MAX_NAME, PlayerLink.track(meta("x".repeat(500_000), null)).title.length)
        assertTrue(PlayerLink.track(MediaMetadata.Builder().build()).isEmpty)
        fun playing(state: Int) = PlayerLink.isPlaying(PlaybackState.Builder().setState(state, 0, 1f).build())
        assertTrue(playing(PlaybackState.STATE_PLAYING) && playing(PlaybackState.STATE_BUFFERING))
        assertFalse(playing(PlaybackState.STATE_PAUSED) || playing(PlaybackState.STATE_NONE) || PlayerLink.isPlaying(null))
    }

    @Test
    fun missingPlayer() {
        val link = PlayerLink(RuntimeEnvironment.getApplication())
        link.connect()
        link.release()
        assertEquals(Link.MISSING, link.state.value.link)
    }

    /** Beide App-Kennungen von Quavel werden gefunden, die aktuelle geht vor. */
    @Test
    fun playerIds() {
        val packages = RuntimeEnvironment.getApplication().packageManager
        assertEquals(null, PlayerLink.service(packages))
        for (id in listOf("strawberrytag.android", "quavel.android")) {
            shadowOf(packages).addServiceIfNotPresent(ComponentName(id, "strawberrytag.android.playback.PlaybackService"))
            assertEquals(id, PlayerLink.service(packages)?.packageName)
        }
    }

    @Test
    fun pageLimits() {
        fun page(w: Int, h: Int, config: Bitmap.Config = Bitmap.Config.ARGB_8888) = PageImage.isPage(Bitmap.createBitmap(w, h, config), 100)
        assertTrue(page(100, 141))
        assertFalse(page(101, 10))
        assertFalse(page(1, 8001))
        assertFalse(page(10, 10, Bitmap.Config.RGB_565))
    }
}
