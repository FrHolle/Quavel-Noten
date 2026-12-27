// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.FilterChip
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.InputChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import quavel.noten.OnlineHit
import quavel.noten.OnlineQuery
import quavel.noten.OnlineSource
import quavel.noten.Pages
import quavel.noten.SheetDoc
import quavel.noten.Track

data class OnlineState(
    val song: Track? = null,
    val query: OnlineQuery = OnlineQuery(),
    val sources: Map<OnlineSource, Boolean> = emptyMap(),
    val hits: List<OnlineHit> = emptyList(),
    val errors: List<String> = emptyList(),
    val searching: Boolean = false,
    val searched: Boolean = false,
    val canSearch: Boolean = false,
    val hit: OnlineHit? = null,
    val accepted: Boolean = false,
    val preview: SheetDoc? = null,
    val loading: Boolean = false,
    val status: String = "",
    val darkPages: Boolean = false,
)

class OnlineActions(
    val close: () -> Unit = {},
    val detach: () -> Unit = {},
    val edit: (OnlineQuery) -> Unit = {},
    val toggle: (OnlineSource) -> Unit = {},
    val search: () -> Unit = {},
    val select: (OnlineHit?) -> Unit = {},
    val preview: () -> Unit = {},
    val accept: () -> Unit = {},
    val browser: () -> Unit = {},
    val import: () -> Unit = {},
)

@Composable
fun OnlineScreen(state: OnlineState, actions: OnlineActions, view: PageViewState, pages: Pages) {
    Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
        BoxWithConstraints(Modifier.windowInsetsPadding(WindowInsets.safeDrawing)) {
            val wide = maxWidth >= 840.dp
            Column(Modifier.fillMaxSize()) {
                // Auf schmalen Geräten liegt der Treffer über der Liste, zurück führt dann erst zu ihr.
                val detail = !wide && state.hit != null
                Row(Modifier.fillMaxWidth().heightIn(min = 56.dp), verticalAlignment = Alignment.CenterVertically) {
                    IconButton({ if (detail) actions.select(null) else actions.close() }) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Zurück") }
                    Text("Noten online suchen", style = MaterialTheme.typography.titleLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
                if (wide) {
                    Row(Modifier.fillMaxSize()) {
                        SearchPane(state, actions, Modifier.width(420.dp).fillMaxHeight())
                        DetailPane(state, actions, view, pages, Modifier.weight(1f).fillMaxHeight())
                    }
                } else if (detail) {
                    DetailPane(state, actions, view, pages, Modifier.fillMaxSize())
                } else {
                    SearchPane(state, actions, Modifier.fillMaxSize())
                }
            }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun SearchPane(state: OnlineState, actions: OnlineActions, modifier: Modifier) {
    val focus = LocalFocusManager.current
    val search = {
        focus.clearFocus()
        actions.search()
    }
    LazyColumn(modifier.padding(horizontal = 16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        item {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                if (state.song != null) {
                    InputChip(
                        true, actions.detach,
                        { Text("Für das Lied: ${state.song.title}", maxLines = 1, overflow = TextOverflow.Ellipsis) },
                        trailingIcon = { Icon(Icons.Default.Close, "Ohne Lied suchen", Modifier.size(18.dp)) },
                    )
                }
                @Composable
                fun field(label: String, value: String, change: (String) -> Unit) = OutlinedTextField(
                    value, { change(it.take(150)) }, Modifier.fillMaxWidth(), label = { Text(label) }, singleLine = true,
                    keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search), keyboardActions = KeyboardActions(onSearch = { search() }),
                )
                field("Titel", state.query.title) { actions.edit(state.query.copy(title = it)) }
                field("Interpret", state.query.artist) { actions.edit(state.query.copy(artist = it)) }
                field("Komponist (hilft bei Klassik)", state.query.composer) { actions.edit(state.query.copy(composer = it)) }
                FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OnlineSource.entries.forEach { source -> FilterChip(state.sources[source] == true, { actions.toggle(source) }, { Text(source.label) }) }
                }
                Button(search, Modifier.fillMaxWidth(), enabled = state.canSearch) { Text("Suchen") }
                Text(
                    "Gesucht wird nur auf Klick. Die gewählten Quellen erhalten Titel und Interpret oder Komponist sowie Name und Version der App und sehen deine IP-Adresse.",
                    style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                if (state.searching) {
                    Row(horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
                        CircularProgressIndicator(Modifier.size(24.dp))
                        Text("Die Quellen werden gefragt …")
                    }
                } else if (state.searched && state.hits.isEmpty()) {
                    Text(
                        "Nichts gefunden. Oft hilft ein kürzerer Titel, bei Klassik der Komponist und die Werknummer statt des Interpreten." +
                            if (state.sources[OnlineSource.SONGSTERR] == true) "" else " Tabs zu aktuellen Liedern findet Songsterr, die Quelle lässt sich oben einschalten.",
                    )
                }
                state.errors.forEach { Text(it, color = MaterialTheme.colorScheme.error) }
            }
        }
        items(state.hits, key = { it.source.name + it.page }) { hit ->
            val selected = hit == state.hit
            val colors = MaterialTheme.colorScheme
            Card(
                { actions.select(hit) }, Modifier.fillMaxWidth(),
                colors = CardDefaults.cardColors(if (selected) colors.primaryContainer else colors.surfaceContainer),
            ) {
                Column(Modifier.padding(12.dp)) {
                    Text(hit.title, style = MaterialTheme.typography.titleSmall)
                    if (hit.person.isNotEmpty()) Text(hit.person, style = MaterialTheme.typography.bodyMedium)
                    Text(
                        listOf(hit.source.label, hit.instruments, hit.license).filter { it.isNotEmpty() }.joinToString(" · "),
                        style = MaterialTheme.typography.bodySmall, maxLines = 2, overflow = TextOverflow.Ellipsis,
                    )
                }
            }
        }
        item { Text("", Modifier.padding(bottom = 8.dp)) }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun DetailPane(state: OnlineState, actions: OnlineActions, view: PageViewState, pages: Pages, modifier: Modifier) {
    Column(modifier.padding(horizontal = 16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        val hit = state.hit
        if (hit == null) {
            Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                Text(
                    if (state.hits.isEmpty()) "Hier erscheint die Vorschau" else "Wähle einen Treffer",
                    color = MaterialTheme.colorScheme.onSurfaceVariant, textAlign = TextAlign.Center,
                )
            }
            return@Column
        }
        Text(hit.title, style = MaterialTheme.typography.titleMedium, maxLines = 2, overflow = TextOverflow.Ellipsis)
        Text(
            when {
                hit.pdf != null -> "Freie Noten, Lizenz: ${hit.license.ifEmpty { "siehe Seite der Quelle" }}. Ob ein Werk frei ist, kann je nach Land verschieden sein."
                hit.source == OnlineSource.SONGSTERR -> "Diese Tabs zeigt nur die Seite selbst, deshalb öffnet sich der Browser."
                else -> "Diese Quelle erlaubt das Laden nur im Browser. Lade dort eine passende Ausgabe und wähle sie danach mit „Geladene Datei“ aus. Achte auf den Hinweis zum Urheberrecht."
            },
            style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            if (hit.pdf != null) {
                Button(actions.accept, enabled = !state.loading && !state.accepted) { Text(if (state.accepted) "Übernommen" else "Übernehmen") }
                if (state.preview == null) OutlinedButton(actions.preview, enabled = !state.loading) { Text("Vorschau") }
                OutlinedButton(actions.browser) { Text("Im Browser") }
            } else {
                Button(actions.browser) { Text("Im Browser öffnen") }
                if (hit.source != OnlineSource.SONGSTERR) OutlinedButton(actions.import) { Text("Geladene Datei …") }
            }
        }
        if (state.status.isNotEmpty()) Text(state.status, style = MaterialTheme.typography.bodyMedium)
        Box(Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center) {
            if (state.preview != null) SheetPages(state.preview, pages, state.darkPages, view, twoPages = false)
            else if (state.loading) CircularProgressIndicator()
        }
    }
}
