// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.assertIsNotEnabled
import androidx.compose.ui.test.captureToImage
import androidx.compose.ui.test.click
import androidx.compose.ui.test.doubleClick
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithContentDescription
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.onRoot
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.test.swipeLeft
import androidx.compose.ui.test.swipeRight
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import quavel.noten.ui.MainActions
import quavel.noten.ui.MainScreen
import quavel.noten.ui.MainState
import quavel.noten.ui.NotenTheme
import quavel.noten.ui.OnlineActions
import quavel.noten.ui.OnlineScreen
import quavel.noten.ui.OnlineState
import quavel.noten.ui.PageViewState

private const val PHONE = "w411dp-h891dp-xhdpi"
private const val PHONE_LAND = "w891dp-h411dp-land-xhdpi"
private const val TABLET = "w1280dp-h800dp-land-hdpi"
private const val TABLET_PORT = "w800dp-h1280dp-port-hdpi"

/** Gezeichnete Beispielseiten. PDF-Dateien liest erst ein echtes Gerät. */
private object FakePages : Pages {
    override suspend fun page(doc: SheetDoc, page: Int, width: Int, dark: Boolean): Bitmap {
        val bitmap = Bitmap.createBitmap(width, width * 1414 / 1000, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bitmap)
        canvas.drawColor(Color.WHITE)
        val u = width / 100f
        val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { textSize = 5 * u; strokeWidth = u / 6 }
        canvas.drawText("Beispielseite ${page + 1}", 10 * u, 12 * u, paint)
        for (system in 0..6) for (line in 0..4) canvas.drawLine(8 * u, (22 + system * 17 + line * 1.6f) * u, 92 * u, (22 + system * 17 + line * 1.6f) * u, paint)
        for (note in 0..60) canvas.drawCircle((14 + note % 9 * 9) * u, (22 + note / 9 * 17 + note * 7 % 8) * u, 1.1f * u, paint)
        if (dark) {
            val pixels = IntArray(bitmap.width * bitmap.height)
            bitmap.getPixels(pixels, 0, width, 0, 0, width, bitmap.height)
            PageImage.darken(pixels, width, bitmap.height)
            bitmap.setPixels(pixels, 0, width, 0, 0, width, bitmap.height)
        }
        return bitmap
    }
}

@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = PHONE)
class ScreenTest {
    @get:Rule
    val rule = createComposeRule()

    private val file = SheetFile("Die Seebären - Grüne Straße.pdf", "a")
    private val other = SheetFile("Grüne Straße Klavier Noten.pdf", "b")
    private val doc = SheetDoc(listOf(file), 5)
    private val playing = PlayerState(Link.CONNECTED, Track("1", "Grüne Straße", "Die Seebären"), playing = true)
    private val view = PageViewState()
    private var state by mutableStateOf(MainState(playing, listOf(Sheet(listOf(file)), Sheet(listOf(other), true)), 0, null, doc, hasSheetDir = true))

    private fun shot(name: String) {
        rule.waitForIdle()
        // Bilder zum Ansehen gibt es nur auf Wunsch.
        val dir = File(System.getenv("NOTEN_SCREENSHOT") ?: return).apply { mkdirs() }
        File(dir, "$name.png").outputStream().use { rule.onRoot().captureToImage().asAndroidBitmap().compress(Bitmap.CompressFormat.PNG, 100, it) }
    }

    private fun main(dark: Boolean = false, actions: MainActions = MainActions(fullScreen = { state = state.copy(fullScreen = it) })) {
        rule.setContent { NotenTheme(dark) { MainScreen(state, actions, view, FakePages) } }
        rule.waitForIdle()
    }

    @Test
    fun phone() {
        main()
        rule.onNodeWithText("1 / 5").assertIsDisplayed()
        assertEquals(1, view.perView)
        shot("handy")
        rule.onNodeWithContentDescription("Menü").performClick()
        rule.onNodeWithText("Noten online suchen …").assertIsDisplayed()
        rule.onNodeWithText("Zuordnung aufheben").assertIsNotEnabled()
    }

    @Test
    fun phoneGestures() {
        main()
        fun sheet() = rule.onNodeWithContentDescription("Seite ${view.page + 1} von 5")
        sheet().performTouchInput { swipeLeft() }
        rule.waitForIdle()
        assertEquals(1, view.page)
        sheet().performTouchInput { swipeRight() }
        rule.waitForIdle()
        assertEquals(0, view.page)
        repeat(3) { sheet().performTouchInput { click(Offset(width * 0.95f, centerY)) }; rule.waitForIdle() }
        assertTrue(view.page in 1..3)
        sheet().performTouchInput { doubleClick() }
        rule.waitForIdle()
        assertTrue(view.zoomed)
        assertFalse(state.fullScreen)
        sheet().performTouchInput { doubleClick() }
        rule.waitForIdle()
        assertFalse(view.zoomed)
        // Einfaches Tippen in der Mitte blendet die Leisten aus und wieder ein.
        sheet().performTouchInput { click() }
        rule.mainClock.advanceTimeBy(1000)
        rule.waitForIdle()
        assertTrue(state.fullScreen)
        rule.onNodeWithContentDescription("Menü").assertDoesNotExist()
        shot("handy-vollbild")
        sheet().performTouchInput { click() }
        rule.mainClock.advanceTimeBy(1000)
        rule.waitForIdle()
        assertFalse(state.fullScreen)
    }

    @Test
    @Config(qualifiers = PHONE_LAND)
    fun phoneLandscape() {
        state = state.copy(selected = 1)
        main(dark = true)
        assertEquals(1, view.perView)
        shot("handy-quer")
    }

    @Test
    @Config(qualifiers = TABLET)
    fun tablet() {
        main()
        assertEquals(2, view.perView)
        rule.onNodeWithText("1–2 / 5").assertIsDisplayed()
        shot("tablet-quer")
        repeat(2) { rule.onNodeWithContentDescription("Weiterblättern").performClick() }
        rule.onNodeWithText("5 / 5").assertIsDisplayed()
        shot("tablet-letzte")
    }

    @Test
    @Config(qualifiers = TABLET_PORT)
    fun tabletPortrait() {
        state = state.copy(darkPages = true, selected = 1)
        main(dark = true)
        assertEquals(1, view.perView)
        shot("tablet-hoch-dunkel")
    }

    @Test
    fun notices() {
        state = MainState(playing, notice = Notice.NOTHING)
        main()
        for (notice in Notice.entries) for (hasDir in listOf(true, false)) {
            state = MainState(playing, notice = notice, hasSheetDir = hasDir)
            rule.waitForIdle()
        }
        state = MainState(playing, notice = Notice.NOTHING)
        rule.onNodeWithText("Notenordner wählen").assertIsDisplayed()
        shot("handy-ohne-noten")
    }

    private val hits = listOf(
        OnlineHit(OnlineSource.MUTOPIA, "Für Elise, WoO 59", "L. V. Beethoven (1770–1827)", "Piano", "Public Domain", "https://a", "https://a.pdf"),
        OnlineHit(OnlineSource.IMSLP, "Für Elise, WoO 59", "Beethoven, Ludwig van", page = "https://b"),
    )
    private val online = OnlineState(
        Track("1", "Für Elise", "Eine Pianistin"), OnlineQuery("Für Elise", "Eine Pianistin", "Beethoven"),
        mapOf(OnlineSource.MUTOPIA to true, OnlineSource.IMSLP to true), hits, searched = true,
    )

    @Test
    fun onlinePhone() {
        var now by mutableStateOf(online)
        rule.setContent { NotenTheme(false) { OnlineScreen(now, OnlineActions(select = { now = now.copy(hit = it) }), view, FakePages) } }
        shot("handy-online")
        rule.onNodeWithText("L. V. Beethoven (1770–1827)").performClick()
        rule.onNodeWithText("Übernehmen").assertIsDisplayed()
        now = now.copy(preview = doc)
        shot("handy-online-treffer")
        rule.onNodeWithContentDescription("Zurück").performClick()
        rule.onNodeWithText("Komponist (hilft bei Klassik)").assertExists()
    }

    @Test
    @Config(qualifiers = TABLET)
    fun onlineTablet() {
        rule.setContent { NotenTheme(true) { OnlineScreen(online.copy(hit = hits[0], preview = doc), OnlineActions(), view, FakePages) } }
        rule.onNodeWithText("Übernehmen").assertIsDisplayed()
        rule.onNodeWithText("Titel").assertExists()
        shot("tablet-online")
    }

    @Test
    fun textPageIsDrawn() {
        val bitmap = PageLoader.drawText(listOf("e|--0--2--3--|\n".repeat(20).trim(), "kurz"), 0, 800)!!
        assertEquals(800, bitmap.width)
        val pixels = IntArray(bitmap.width * bitmap.height).also { bitmap.getPixels(it, 0, 800, 0, 0, 800, bitmap.height) }
        assertTrue(pixels.any { it and 0xff < 80 })
    }
}
