// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.KeyboardArrowLeft
import androidx.compose.material.icons.automirrored.filled.KeyboardArrowRight
import androidx.compose.material.icons.filled.ArrowDropDown
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.FilledIconButton
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import quavel.noten.Link
import quavel.noten.Notice
import quavel.noten.Pages
import quavel.noten.PlayerState
import quavel.noten.R
import quavel.noten.Sheet
import quavel.noten.SheetDoc
import quavel.noten.SheetFile
import quavel.noten.ThemeMode

/** Alles, was der Hauptbildschirm zeigt. */
data class MainState(
    val player: PlayerState = PlayerState(),
    val sheets: List<Sheet> = emptyList(),
    val selected: Int = 0,
    val opened: SheetFile? = null,
    val doc: SheetDoc? = null,
    val notice: Notice = Notice.NONE,
    val hasSheetDir: Boolean = false,
    val hasAssignment: Boolean = false,
    val darkPages: Boolean = false,
    val theme: ThemeMode = ThemeMode.AUTO,
    val fullScreen: Boolean = false,
)

/** Alles, was sich auf dem Hauptbildschirm auslösen lässt. */
class MainActions(
    val playPause: () -> Unit = {},
    val rewind: () -> Unit = {},
    val select: (Int) -> Unit = {},
    val openFile: () -> Unit = {},
    val closeFile: () -> Unit = {},
    val assign: () -> Unit = {},
    val accept: () -> Unit = {},
    val unassign: () -> Unit = {},
    val external: () -> Unit = {},
    val chooseDir: () -> Unit = {},
    val forgetDir: () -> Unit = {},
    val online: () -> Unit = {},
    val openQuavel: () -> Unit = {},
    val darkPages: (Boolean) -> Unit = {},
    val theme: (ThemeMode) -> Unit = {},
    val fullScreen: (Boolean) -> Unit = {},
    val about: () -> Unit = {},
    val pageFailed: () -> Unit = {},
)

@Composable
fun MainScreen(state: MainState, actions: MainActions, view: PageViewState, pages: Pages) {
    Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
        BoxWithConstraints {
            // Auf Tablets passt alles in eine Leiste, die Noten bekommen dafür mehr Höhe. Das gilt auch für quer gehaltene Telefone.
            val wide = maxWidth >= 600.dp
            // Ohne Noten wäre im Vollbild nichts mehr zu bedienen.
            val bars = !state.fullScreen || state.doc == null
            Column(Modifier.fillMaxSize()) {
                if (bars) {
                    TopBar(state, actions, view, wide)
                    Hints(state, actions)
                }
                val sides = if (bars) WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal) else WindowInsets.displayCutout
                Box(Modifier.weight(1f).fillMaxWidth().windowInsetsPadding(sides)) {
                    val doc = state.doc
                    if (doc != null) {
                        SheetPages(doc, pages, state.darkPages, view, onTapCenter = { actions.fullScreen(!state.fullScreen) }, onFailed = actions.pageFailed)
                    } else {
                        NoticePage(state, actions)
                    }
                }
                if (bars && !wide) {
                    Surface(color = MaterialTheme.colorScheme.surfaceContainer) {
                        Row(
                            Modifier.fillMaxWidth().windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal + WindowInsetsSides.Bottom))
                                .padding(horizontal = 8.dp, vertical = 4.dp),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Transport(state, actions)
                            Paging(state, view)
                            FullScreenButton(state, actions)
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun TopBar(state: MainState, actions: MainActions, view: PageViewState, wide: Boolean) {
    Surface(color = MaterialTheme.colorScheme.surfaceContainer) {
        Row(
            Modifier.fillMaxWidth().windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal + WindowInsetsSides.Top))
                .heightIn(min = 56.dp).padding(start = 16.dp, end = 4.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(Modifier.weight(1f)) {
                val track = state.player.track
                Text(
                    track.title.ifBlank { "Quavel Noten" }, style = MaterialTheme.typography.titleMedium,
                    maxLines = 1, overflow = TextOverflow.Ellipsis,
                )
                if (track.artist.isNotBlank()) {
                    Text(
                        track.artist, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
                        maxLines = 1, overflow = TextOverflow.Ellipsis,
                    )
                }
            }
            if (wide) {
                Transport(state, actions)
                Paging(state, view)
                FullScreenButton(state, actions)
            }
            Menu(state, actions)
        }
    }
}

@Composable
private fun Transport(state: MainState, actions: MainActions) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        IconButton(actions.rewind, enabled = state.player.link == Link.CONNECTED && !state.player.track.isEmpty) {
            Icon(painterResource(R.drawable.ic_rewind), "5 Sekunden zurück")
        }
        FilledIconButton(actions.playPause, enabled = state.player.link != Link.MISSING) {
            if (state.player.playing) Icon(painterResource(R.drawable.ic_pause), "Pause") else Icon(Icons.Default.PlayArrow, "Abspielen")
        }
    }
}

@Composable
private fun Paging(state: MainState, view: PageViewState) {
    if (state.doc == null) return
    Row(verticalAlignment = Alignment.CenterVertically) {
        IconButton(view::back) { Icon(Icons.AutoMirrored.Filled.KeyboardArrowLeft, "Zurückblättern") }
        val last = minOf(view.page + view.perView, view.pageCount)
        val now = if (last > view.page + 1) "${view.page + 1}–$last" else "${view.page + 1}"
        Text("$now / ${state.doc.pageCount}", style = MaterialTheme.typography.labelLarge, maxLines = 1)
        IconButton(view::forward) { Icon(Icons.AutoMirrored.Filled.KeyboardArrowRight, "Weiterblättern") }
    }
}

@Composable
private fun FullScreenButton(state: MainState, actions: MainActions) {
    IconButton({ actions.fullScreen(true) }, enabled = state.doc != null) { Icon(painterResource(R.drawable.ic_fullscreen), "Vollbild") }
}

/** Leisten über den Noten: einzeln geöffnete Datei, Vorschlag, Auswahl bei mehreren Treffern. */
@Composable
private fun Hints(state: MainState, actions: MainActions) {
    val sheet = state.sheets.getOrNull(state.selected)
    when {
        state.opened != null -> Hint("Einzeln geöffnet: ${state.opened.name}", false) { TextButton(actions.closeFile) { Text("Zum Lied") } }
        sheet == null || (state.sheets.size == 1 && !sheet.suggested) -> Unit
        else -> Hint(if (sheet.suggested) "Vorschlag: ${sheet.label}" else sheet.label, sheet.suggested) {
            if (sheet.suggested) TextButton(actions.accept) { Text("Passt") }
            if (state.sheets.size > 1) {
                var open by remember { mutableStateOf(false) }
                Box {
                    TextButton({ open = true }) {
                        Text("${state.selected + 1} von ${state.sheets.size}")
                        Icon(Icons.Default.ArrowDropDown, "Andere Noten wählen")
                    }
                    DropdownMenu(open, { open = false }) {
                        state.sheets.forEachIndexed { i, other ->
                            DropdownMenuItem(
                                { Text(if (other.suggested) "Vorschlag: ${other.label}" else other.label) },
                                { open = false; actions.select(i) },
                                trailingIcon = { if (i == state.selected) Icon(Icons.Default.Check, "Ausgewählt") },
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun Hint(text: String, accent: Boolean, buttons: @Composable () -> Unit) {
    val colors = MaterialTheme.colorScheme
    Surface(color = if (accent) colors.tertiaryContainer else colors.secondaryContainer) {
        Row(
            Modifier.fillMaxWidth().windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal)).padding(start = 16.dp, end = 4.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(text, Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium, maxLines = 1, overflow = TextOverflow.MiddleEllipsis)
            buttons()
        }
    }
}

@Composable
private fun Menu(state: MainState, actions: MainActions) {
    var open by remember { mutableStateOf(false) }
    Box {
        IconButton({ open = true }) { Icon(Icons.Default.MoreVert, "Menü") }
        DropdownMenu(open, { open = false }) {
            @Composable
            fun item(text: String, enabled: Boolean = true, checked: Boolean? = null, action: () -> Unit) = DropdownMenuItem(
                { Text(text) }, { open = false; action() }, enabled = enabled,
                trailingIcon = if (checked == true) ({ Icon(Icons.Default.Check, "Eingeschaltet") }) else null,
            )
            val song = !state.player.track.isEmpty
            item("Datei öffnen …", action = actions.openFile)
            item("Dem Lied zuordnen …", enabled = song, action = actions.assign)
            item("Zuordnung aufheben", enabled = song && state.hasAssignment, action = actions.unassign)
            item("Noten online suchen …", action = actions.online)
            item("Extern öffnen", enabled = state.opened != null || state.sheets.isNotEmpty(), action = actions.external)
            HorizontalDivider()
            item(if (state.hasSheetDir) "Notenordner ändern …" else "Notenordner wählen …", action = actions.chooseDir)
            if (state.hasSheetDir) item("Notenordner nicht mehr verwenden", action = actions.forgetDir)
            HorizontalDivider()
            item("Dunkle Notenblätter", checked = state.darkPages) { actions.darkPages(!state.darkPages) }
            ThemeMode.entries.forEach { mode -> item("Design: ${mode.label}", checked = state.theme == mode) { actions.theme(mode) } }
            HorizontalDivider()
            item("Über Quavel Noten", action = actions.about)
        }
    }
}

@Composable
private fun NoticePage(state: MainState, actions: MainActions) {
    val name = state.opened?.name ?: state.sheets.getOrNull(state.selected)?.files?.first()?.name.orEmpty()
    val (title, text) = when (state.notice) {
        Notice.NONE -> "" to ""
        Notice.LOADING -> "Noten werden geladen …" to ""
        Notice.SEARCHING -> "Noten werden gesucht …" to ""
        Notice.NO_PLAYER -> "Quavel ist nicht installiert" to "Mit der Quavel-App erscheinen hier die Noten zum laufenden Lied. Einzelne Noten und Tabs lassen sich auch ohne sie öffnen."
        Notice.WAITING -> "Keine Verbindung zu Quavel" to "Starte Quavel und spiele ein Lied ab."
        Notice.NO_TRACK -> "Kein Lied ausgewählt" to "Spiele in Quavel ein Lied ab, dann erscheinen hier die Noten dazu."
        Notice.NOTHING ->
            if (state.hasSheetDir) "Keine Noten gefunden" to "Im Notenordner passt kein Dateiname zu diesem Lied."
            else "Noch kein Notenordner" to "Wähle den Ordner mit deinen Noten. Die App findet darin die passenden zum laufenden Lied."
        Notice.MISSING_FILE -> "Zugeordnete Datei nicht gefunden" to "Sie wurde verschoben, gelöscht oder der Zugriff ist abgelaufen."
        Notice.FOLDER_LOST -> "Notenordner nicht erreichbar" to "Er wurde verschoben oder gelöscht, oder der Zugriff ist abgelaufen."
        Notice.EXTERNAL -> "Dieses Format zeigt nur ein anderes Programm" to name
        Notice.UNREADABLE -> "Die Datei lässt sich nicht anzeigen" to name
    }
    Column(
        Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(24.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp, Alignment.CenterVertically),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        if (state.notice == Notice.LOADING || state.notice == Notice.SEARCHING) CircularProgressIndicator()
        else Icon(painterResource(R.drawable.ic_note), null, Modifier.size(56.dp), tint = MaterialTheme.colorScheme.outline)
        Text(title, style = MaterialTheme.typography.titleLarge, textAlign = TextAlign.Center)
        if (text.isNotEmpty()) {
            Text(
                text, Modifier.widthIn(max = 420.dp), style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant, textAlign = TextAlign.Center,
            )
        }
        val wide = Modifier.widthIn(min = 240.dp)
        when (state.notice) {
            Notice.WAITING, Notice.NO_TRACK -> Button(actions.openQuavel, wide) { Text("Quavel öffnen") }
            Notice.NOTHING, Notice.MISSING_FILE, Notice.FOLDER_LOST -> {
                if (!state.hasSheetDir || state.notice == Notice.FOLDER_LOST) Button(actions.chooseDir, wide) { Text("Notenordner wählen") }
                OutlinedButton(actions.assign, wide) { Text("Dem Lied zuordnen") }
                OutlinedButton(actions.online, wide) { Text("Online suchen") }
            }
            Notice.EXTERNAL, Notice.UNREADABLE -> Button(actions.external, wide) { Text("Extern öffnen") }
            else -> Unit
        }
        if (state.notice in setOf(Notice.NO_PLAYER, Notice.WAITING, Notice.NO_TRACK)) OutlinedButton(actions.openFile, wide) { Text("Datei öffnen") }
    }
}
