// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.app.Application
import android.net.Uri
import android.os.Bundle
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import java.io.File
import java.io.IOException
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import quavel.noten.ui.PageViewState

/** Was statt Noten zu sehen ist. */
enum class Notice { NONE, LOADING, NO_PLAYER, WAITING, NO_TRACK, SEARCHING, NOTHING, MISSING_FILE, FOLDER_LOST, EXTERNAL, UNREADABLE }

private const val KEY_SHEET = "sheet"
private const val KEY_PAGE = "page"
private const val KEY_OPENED = "opened"

class NotenModel(app: Application) : AndroidViewModel(app) {
    val settings = Settings(app)
    val files = Files(app)
    val loader = PageLoader(app)
    private val link = PlayerLink(app)

    var player by mutableStateOf(PlayerState())
        private set
    val track: Track get() = player.track
    var sheets by mutableStateOf(emptyList<Sheet>())
        private set
    var selected by mutableStateOf(0)
        private set

    /** Unabhängig vom Lied geöffnet, bleibt beim Liedwechsel stehen. */
    var opened by mutableStateOf<SheetFile?>(null)
        private set
    var hasAssignment by mutableStateOf(false)
        private set
    var doc by mutableStateOf<SheetDoc?>(null)
        private set
    var docNotice by mutableStateOf(Notice.NONE)
        private set
    private var songNotice by mutableStateOf(Notice.WAITING)
    var theme by mutableStateOf(settings.theme)
        private set
    var darkPages by mutableStateOf(settings.darkPages)
        private set
    var sheetDir by mutableStateOf(settings.sheetDir)
        private set

    val view = PageViewState()
    val online = Online()

    private var folder: List<SheetFile>? = null
    private var folderLost = false
    private var folderTime = 0L
    private var folderLoading = false
    private var folderJob: Job? = null
    private var searchJob: Job? = null
    private var openJob: Job? = null
    private var shownFiles: List<SheetFile> = emptyList()

    /** Noten, die vor dem Beenden durch Android zu sehen waren, und ihre Seite. */
    private var resume: Pair<String, Int>? = null
    private var fresh = true

    val current: Sheet? get() = opened?.let { Sheet(listOf(it)) } ?: sheets.getOrNull(selected)
    val notice: Notice get() = if (current != null) docNotice else songNotice

    init {
        viewModelScope.launch {
            link.state.collect { state ->
                val before = player
                player = state
                if (state.track != before.track) {
                    if (!before.track.isEmpty) resume = null
                    trackChanged()
                }
                else if (state.link != before.link) updateSongNotice()
            }
        }
    }

    fun save(state: Bundle) {
        // Noch nicht wieder gefundene Noten bleiben gemerkt.
        val (uri, page) = resume ?: current?.let { it.files.first().uri to view.page } ?: return
        state.putString(KEY_SHEET, uri)
        state.putInt(KEY_PAGE, page)
        state.putString(KEY_OPENED, opened?.uri)
    }

    /** Nur nach einem Neustart der App nötig, beim Drehen lebt alles weiter. */
    fun restore(state: Bundle) {
        if (!fresh) return
        resume = state.getString(KEY_SHEET)?.let { it to state.getInt(KEY_PAGE) }
        state.getString(KEY_OPENED)?.let { openFile(Uri.parse(it)) }
    }

    fun start() {
        fresh = false
        link.connect()
        // Neue Dateien im Notenordner sollen nach der Rückkehr ohne Zutun auftauchen.
        if (sheetDir != null && System.nanoTime() - folderTime > FOLDER_AGE_NS) loadFolder()
    }

    fun stop() = link.release()

    override fun onCleared() {
        link.release()
        loader.close()
        previewFile.delete()
    }

    fun playPause() = link.playPause()
    fun rewind() = link.rewind()

    // --- Noten zum Lied ---

    private fun trackChanged() {
        sheets = emptyList()
        selected = 0
        songNotice = Notice.SEARCHING
        showCurrent()
        search()
    }

    private fun updateSongNotice() {
        songNotice = when {
            player.link == Link.MISSING -> Notice.NO_PLAYER
            track.isEmpty -> if (player.link == Link.CONNECTED) Notice.NO_TRACK else Notice.WAITING
            sheets.isNotEmpty() -> Notice.NONE
            searchJob?.isActive == true || folderJob?.isActive == true && (folder == null || folderLoading) -> Notice.SEARCHING
            folderLost -> Notice.FOLDER_LOST
            hasAssignment -> Notice.MISSING_FILE
            else -> Notice.NOTHING
        }
    }

    private fun loadFolder() {
        folderJob?.cancel()
        val dir = sheetDir
        folderJob = viewModelScope.launch {
            // Cloud-Apps liefern zuerst, was sie schon kennen, und holen den Rest nach. Bis dahin gilt das Vorhandene.
            for (wait in FOLDER_WAITS_MS) {
                delay(wait)
                val list = dir?.let { files.list(Uri.parse(it)) }
                folderLost = dir != null && list == null
                folder = list?.files
                folderTime = System.nanoTime()
                folderLoading = list?.loading == true
                if (!folderLoading) break
                search()
            }
            folderJob = null
            search()
        }
    }

    private fun search() {
        searchJob?.cancel()
        val song = track
        val stored = if (song.isEmpty) emptyList() else settings.assigned(song)
        hasAssignment = stored.isNotEmpty()
        if (song.isEmpty) {
            searchJob = null
            updateSongNotice()
            return
        }
        searchJob = viewModelScope.launch {
            val assigned = stored.mapNotNull { files.describe(Uri.parse(it.uri)) }
            val found = withContext(Dispatchers.Default) { findSheets(folder.orEmpty(), song.title, song.artist, assigned) }
            searchJob = null
            if (found != sheets) {
                // Bleibt das gezeigte Blatt dabei, bleibt es auch ausgewählt, außer eine neue Zuordnung steht jetzt vorn.
                val keep = sheets.getOrNull(selected)?.files
                val index = found.indexOfFirst { it.files == keep }
                sheets = found
                selected = if (index > 0 && assigned.isEmpty()) index else 0
                val last = found.indexOfFirst { it.files.first().uri == resume?.first }
                if (last >= 0) selected = last
            }
            updateSongNotice()
            showCurrent()
        }
    }

    fun select(index: Int) {
        if (index !in sheets.indices) return
        resume = null
        selected = index
        showCurrent()
    }

    private fun showCurrent() {
        val sheet = current
        val wanted = sheet?.files.orEmpty()
        // Beim Zuordnen des gezeigten Vorschlags bleibt die Seite stehen.
        if (wanted == shownFiles) return
        shownFiles = wanted
        openJob?.cancel()
        doc = null
        val last = resume?.takeIf { it.first == wanted.firstOrNull()?.uri }
        if (last != null) resume = null
        view.reset(last?.second ?: 0)
        if (sheet == null) return
        if (!wanted.first().isShown) {
            docNotice = Notice.EXTERNAL
            return
        }
        docNotice = Notice.LOADING
        openJob = viewModelScope.launch {
            val result = loader.open(wanted)
            doc = result
            docNotice = if (result == null) Notice.UNREADABLE else Notice.NONE
        }
    }

    /** Eine Seite ließ sich nicht zeichnen. */
    fun pageFailed() {
        doc = null
        docNotice = Notice.UNREADABLE
    }

    fun openFile(uri: Uri) {
        viewModelScope.launch {
            opened = files.describe(uri) ?: return@launch
            showCurrent()
        }
    }

    fun closeFile() {
        opened = null
        showCurrent()
    }

    fun assign(uris: List<Uri>, song: Track) {
        if (uris.isEmpty() || song.isEmpty) return
        uris.forEach { files.keepAccess(it) }
        viewModelScope.launch {
            val chosen = uris.mapNotNull { files.describe(it) }.filter { it.isSheet }
            if (chosen.isNotEmpty()) store(song, chosen)
        }
    }

    fun acceptSuggestion() {
        val sheet = sheets.getOrNull(selected) ?: return
        store(track, sheet.files)
    }

    fun unassign() = store(track, emptyList())

    private fun store(song: Track, chosen: List<SheetFile>) {
        val before = settings.assigned(song)
        settings.assign(song, chosen)
        // Android begrenzt die Zahl dauerhafter Freigaben.
        before.filter { !settings.isAssigned(it.uri) }.forEach { files.releaseAccess(Uri.parse(it.uri)) }
        if (song == track) {
            opened = null
            search()
        }
    }

    fun chooseSheetDir(uri: Uri?) {
        val before = sheetDir
        if (uri != null) files.keepAccess(uri, write = true)
        // Feste Zuordnungen zu Dateien im alten Ordner gelten weiter.
        if (before != null && before != uri?.toString() && !settings.isAssigned(before)) files.releaseAccess(Uri.parse(before))
        sheetDir = uri?.toString()
        settings.sheetDir = sheetDir
        folder = null
        loadFolder()
        updateSongNotice()
    }

    fun changeTheme(mode: ThemeMode) {
        theme = mode
        settings.theme = mode
    }

    fun changeDarkPages(dark: Boolean) {
        darkPages = dark
        settings.darkPages = dark
    }

    // --- Online-Suche ---

    private val previewFile = File(app.cacheDir, "vorschau.pdf")

    /** Zustand der Online-Suche. Gesucht wird nur auf Klick. */
    inner class Online {
        var song by mutableStateOf<Track?>(null)
            private set
        var query by mutableStateOf(OnlineQuery())
            private set
        val sources = mutableStateMapOf<OnlineSource, Boolean>().apply { OnlineSource.entries.forEach { put(it, settings.isOn(it)) } }
        val hits = mutableStateMapOf<OnlineSource, List<OnlineHit>>()
        val errors = mutableStateMapOf<OnlineSource, String>()
        var pending by mutableStateOf(0)
            private set
        var searched by mutableStateOf(false)
            private set
        var hit by mutableStateOf<OnlineHit?>(null)
            private set
        var preview by mutableStateOf<SheetDoc?>(null)
            private set
        var loading by mutableStateOf(false)
            private set
        var status by mutableStateOf("")
        val accepted = mutableStateMapOf<String, Boolean>()
        val view = PageViewState()

        private val jobs = mutableListOf<Job>()
        private var download: Job? = null
        private var previewed: String? = null

        val shown: List<OnlineHit> get() = OnlineSource.entries.flatMap { hits[it].orEmpty() }
        val canSearch: Boolean get() = !searched && pending == 0 && query.title.isNotBlank() && sources.containsValue(true)

        /** Übernimmt das laufende Lied. Eine Suche zum selben Lied bleibt stehen. */
        fun begin() {
            val now = track.takeIf { !it.isEmpty }
            if (now == song && (now != null || query != OnlineQuery())) return
            clear()
            song = now
            query = now?.let { OnlineQuery(OnlineSearch.searchTitle(it.title), it.artist) } ?: OnlineQuery()
        }

        /** Ohne Lied: Übernommene Noten kommen dann ohne Zuordnung in den Notenordner. */
        fun detach() {
            clear()
            song = null
            query = OnlineQuery()
        }

        private fun clear() {
            cancel()
            hits.clear()
            errors.clear()
            accepted.clear()
            searched = false
            status = ""
            select(null)
        }

        private fun cancel() {
            jobs.forEach { it.cancel() }
            jobs.clear()
            pending = 0
        }

        fun edit(changed: OnlineQuery) {
            query = changed
            // Mit anderem Text darf noch einmal gesucht werden.
            if (pending == 0) searched = false
        }

        fun toggle(source: OnlineSource) {
            val on = sources[source] != true
            sources[source] = on
            settings.setOn(source, on)
            if (pending == 0) searched = false
        }

        fun search() {
            if (!canSearch) return
            cancel()
            hits.clear()
            errors.clear()
            status = ""
            select(null)
            searched = true
            for (source in OnlineSource.entries.filter { sources[it] == true }) {
                ++pending
                jobs += viewModelScope.launch {
                    try {
                        hits[source] = OnlineSearch.search(source, query)
                    } catch (e: OnlineException) {
                        errors[source] = e.message.orEmpty()
                    }
                    --pending
                }
            }
        }

        fun select(value: OnlineHit?) {
            if (value == hit) return
            hit = value
            download?.cancel()
            download = null
            loading = false
            preview = null
            view.reset()
        }

        private fun load(then: suspend (File) -> Unit) {
            val url = hit?.pdf ?: return
            if (loading) return
            loading = true
            status = "Lädt …"
            download = viewModelScope.launch {
                try {
                    if (previewed != url || !previewFile.isFile) {
                        val data = OnlineSearch.download(url)
                        previewed = null
                        withContext(Dispatchers.IO) { previewFile.writeBytes(data) }
                        previewed = url
                        // Die Vorschau hat immer denselben Namen, alte Seiten wären sonst noch im Speicher.
                        loader.forget()
                    }
                    status = ""
                    then(previewFile)
                    loading = false
                } catch (e: CancellationException) {
                    throw e
                } catch (e: OnlineException) {
                    loading = false
                    status = "Laden fehlgeschlagen: ${e.message}"
                } catch (_: IOException) {
                    loading = false
                    status = "Die Datei konnte nicht gespeichert werden."
                }
            }
        }

        fun showPreview() = load { file ->
            preview = loader.open(listOf(SheetFile(file.name, Uri.fromFile(file).toString())))
            if (preview == null) status = "Die PDF-Datei lässt sich nicht lesen."
        }

        fun accept() {
            val url = hit?.pdf ?: return
            val dir = sheetDir ?: return
            if (accepted[url] == true) return
            val target = song
            load { file ->
                val title = (target?.title ?: query.title).ifBlank { "Noten" }
                val artist = target?.artist ?: query.artist.ifBlank { query.composer }
                val name = if (artist.isBlank()) title else "$artist - $title"
                val saved = files.save(Uri.parse(dir), name, "pdf") { out -> file.inputStream().use { it.copyTo(out) } }
                if (saved == null) {
                    status = "Die Datei konnte nicht im Notenordner gespeichert werden."
                } else {
                    accepted[url] = true
                    added(target, listOf(saved))
                }
            }
        }

        /** Im Browser geladene Dateien übernehmen. */
        fun import(uris: List<Uri>) {
            val dir = Uri.parse(sheetDir ?: return)
            if (uris.isEmpty()) return
            val target = song
            viewModelScope.launch {
                val placed = uris.mapNotNull { files.import(dir, folder.orEmpty(), it) }
                if (placed.isNotEmpty()) added(target, placed)
                if (placed.size < uris.size) status = "${uris.size - placed.size} von ${uris.size} Dateien konnten nicht übernommen werden."
            }
        }

        private fun added(target: Track?, saved: List<SheetFile>) {
            val name = saved.first().name
            if (target == null) {
                status = "In den Notenordner übernommen: $name"
            } else {
                status = "Übernommen und zugeordnet: $name"
                // Vorhandene Zuordnungen bleiben, neue Noten kommen dazu.
                val before = settings.assigned(target)
                store(target, before + saved.filter { file -> before.none { it.uri == file.uri } })
            }
            loadFolder()
        }
    }

    private companion object {
        const val FOLDER_AGE_NS = 10_000_000_000L
        val FOLDER_WAITS_MS = longArrayOf(0, 1_500, 3_000, 6_000, 12_000)
    }
}
