// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.net.Uri
import android.text.Html
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URI
import java.net.URL
import java.text.Normalizer
import java.util.Locale
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.TimeoutCancellationException
import kotlinx.coroutines.async
import kotlinx.coroutines.delay
import kotlinx.coroutines.runInterruptible
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeout
import org.json.JSONException
import org.json.JSONObject

enum class OnlineSource(val label: String, val host: String, val description: String) {
    MUTOPIA("Mutopia", "www.mutopiaproject.org", "Freie Noten als PDF, vor allem Klassik"),
    IMSLP("IMSLP", "imslp.org", "Große Sammlung freier Noten, vor allem Klassik, Laden im Browser"),
    SONGSTERR("Songsterr", "www.songsterr.com", "Tabs für Gitarre, Bass und Schlagzeug, nur im Browser"),
}

/** [page] ist für den Browser, [pdf] gibt es nur, wenn die Quelle das Laden durch Programme erlaubt. */
data class OnlineHit(
    val source: OnlineSource,
    val title: String,
    val person: String = "",
    val instruments: String = "",
    val license: String = "",
    val page: String = "",
    val pdf: String? = null,
)

data class OnlineQuery(val title: String = "", val artist: String = "", val composer: String = "")

/** Fehler mit einem Text für den Nutzer. */
class OnlineException(message: String) : IOException(message)

/** Suche bei den Notenquellen. Entspricht src/onlinesearch.cpp im Desktop-Programm. */
object OnlineSearch {
    private const val TIMEOUT_MS = 20_000L
    private const val DOWNLOAD_TIMEOUT_MS = 120_000L
    private const val MAX_ANSWER = 4 shl 20
    private const val MAX_PDF = 80 shl 20
    private const val MAX_HITS = 30
    private const val MAX_TEXT = 200

    // Eine präparierte Seite könnte sonst das Zerlegen lähmen.
    private const val MAX_TABLES = 60
    private const val MAX_TABLE = 8000

    /** Die Quellen sind kostenlose Angebote, deshalb eine Pause zwischen zwei Anfragen an dieselbe. */
    private const val PAUSE_MS = 2000L

    fun isAllowed(url: String, host: String): Boolean {
        val uri = runCatching { URI(url) }.getOrNull() ?: return false
        return uri.scheme == "https" && uri.host == host && uri.port == -1 && uri.rawUserInfo == null
    }

    private val CONTROL = Regex("\\p{C}")
    private val SPACES = Regex("[\\s\\u00a0]+")
    private val MARKS = Regex("\\p{M}")

    private fun simplified(text: String) = text.replace(SPACES, " ").trim()

    /** Text aus dem Netz: eine Zeile, begrenzt, ohne Steuerzeichen. */
    private fun clean(text: String) = simplified(text.take(MAX_TABLE).replace(CONTROL, " ")).take(MAX_TEXT)

    private fun plainText(html: String) = clean(Html.fromHtml(html, Html.FROM_HTML_MODE_LEGACY).toString())

    // --- Suchtext ---

    private const val VERSION_WORDS = "remaster(ed)?|live|version|edit|mix|remix|mono|stereo"
    private val VERSION = Regex("\\s*[(\\[][^)\\]]*\\b($VERSION_WORDS|feat\\.?|ft\\.?|bonus|demo|explicit)\\b[^)\\]]*[)\\]]", RegexOption.IGNORE_CASE)
    private val DASH_VERSION = Regex("\\s+[-–]\\s+[^-–]*\\b($VERSION_WORDS)\\b[^-–]*$", RegexOption.IGNORE_CASE)
    private val MOVEMENT = Regex("\\s*[:,–-]\\s*[IVX]+\\.\\s.*$")
    private val SEVERAL = Regex("\\s*[/;&]\\s*")
    private val SUFFIX = Regex("\\s+(jr\\.?|sr\\.?|[IVX]+)$", RegexOption.IGNORE_CASE)
    private val YEARS = Regex("\\s*\\(.*$")

    /** Entfernt Zusätze wie "(Remastered 2009)" oder den Satz eines Werks, damit die Suche mehr findet. */
    fun searchTitle(title: String): String {
        val short = title.take(MAX_TEXT)
        return simplified(short.replace(VERSION, "").replace(DASH_VERSION, "").replace(MOVEMENT, "")).ifEmpty { simplified(short) }
    }

    /** Nur der Nachname, die Quellen schreiben Vornamen sehr verschieden. */
    private fun lastName(person: String): String {
        val name = simplified(person.take(MAX_TEXT).split(SEVERAL).first().replace(YEARS, ""))
        return if (',' in name) name.substringBefore(',').trim() else name.replace(SUFFIX, "").substringAfterLast(' ')
    }

    /** Der Text, der an die Quelle geht. Mehr wird nicht übertragen. */
    fun searchText(source: OnlineSource, query: OnlineQuery): String {
        // Die Sammlungen freier Noten kennen Komponisten, die Tabs dagegen Interpreten.
        val person = if (source == OnlineSource.SONGSTERR) query.artist.take(MAX_TEXT) else lastName(query.composer.ifEmpty { query.artist })
        val text = simplified("${query.title.take(MAX_TEXT)} $person").take(MAX_TEXT)
        // Mutopia findet nur Schreibweisen ohne Akzente, "fur elise" statt "für elise".
        return if (source == OnlineSource.MUTOPIA) Normalizer.normalize(text, Normalizer.Form.NFD).replace(MARKS, "").replace("ß", "ss") else text
    }

    fun searchUrl(source: OnlineSource, text: String): String {
        val encoded = Uri.encode(text)
        return "https://${source.host}" + when (source) {
            OnlineSource.MUTOPIA -> "/cgibin/make-table.cgi?searchingfor=$encoded"
            OnlineSource.IMSLP -> "/api.php?action=query&list=search&srnamespace=0&srlimit=20&format=json&srsearch=$encoded"
            OnlineSource.SONGSTERR -> "/api/search?size=20&pattern=$encoded"
        }
    }

    // --- Antworten ---

    /** Liest fremde Daten. Adressen außerhalb der jeweiligen Quelle werden verworfen. Null, wenn das Format nicht stimmt. */
    fun parse(source: OnlineSource, data: String): List<OnlineHit>? = try {
        when (source) {
            OnlineSource.MUTOPIA -> parseMutopia(data)
            OnlineSource.IMSLP -> parseImslp(data)
            OnlineSource.SONGSTERR -> parseSongsterr(data)
        }?.distinctBy { it.page }
    } catch (_: JSONException) {
        null
    } catch (_: StackOverflowError) {
        // Absichtlich tief verschachteltes JSON
        null
    }

    /** Inhalt der Tabellenzellen, in einem Durchgang gelesen. */
    private fun cells(table: String): List<String> {
        val cells = mutableListOf<String>()
        var next = 0
        while (true) {
            val tag = table.indexOf("<td", next, ignoreCase = true)
            val start = if (tag < 0) -1 else table.indexOf('>', tag)
            val end = if (start < 0) -1 else table.indexOf("</td>", start, ignoreCase = true)
            if (end < 0) return cells
            cells += table.substring(start + 1, end)
            next = end + 5
        }
    }

    private val LINK = Regex("href=\"([^\"]+)\"", RegexOption.IGNORE_CASE)

    private fun parseMutopia(html: String): List<OnlineHit>? {
        if ("outer-table" !in html) return null
        val base = URI("https://${OnlineSource.MUTOPIA.host}/cgibin/make-table.cgi")
        val hits = mutableListOf<OnlineHit>()
        for (part in html.split("result-table", limit = MAX_TABLES + 1).drop(1).take(MAX_TABLES)) {
            if (hits.size >= MAX_HITS) break
            val table = part.take(MAX_TABLE).substringBefore("</table>")
            val cells = cells(table)
            if (cells.size < 12) continue
            val opus = plainText(cells[2])
            val title = plainText(cells[0]) + if (opus.isEmpty()) "" else ", $opus"
            var page = ""
            var pdf: String? = null
            for (link in LINK.findAll(table)) {
                val url = runCatching { base.resolve(link.groupValues[1].replace("&amp;", "&")) }.getOrNull() ?: continue
                if (!isAllowed(url.toString(), OnlineSource.MUTOPIA.host)) continue
                val path = url.path.orEmpty()
                if (path.endsWith("/piece-info.cgi")) page = url.toString()
                // A4 vor dem amerikanischen Format
                else if (path.endsWith(".pdf") && (pdf == null || path.endsWith("-a4.pdf"))) pdf = url.toString()
            }
            if (title.isEmpty() || page.isEmpty()) continue
            hits += OnlineHit(
                OnlineSource.MUTOPIA, title, plainText(cells[1]).removePrefix("by "), plainText(cells[4]).removePrefix("for "),
                plainText(cells[9]), page, pdf,
            )
        }
        return hits
    }

    private val PERSON = Regex("(.+) \\(([^()]+)\\)")

    private fun parseImslp(data: String): List<OnlineHit>? {
        val results = JSONObject(data).optJSONObject("query")?.optJSONArray("search") ?: return null
        val hits = mutableListOf<OnlineHit>()
        for (i in 0 until results.length()) {
            if (hits.size >= MAX_HITS) break
            val name = results.optJSONObject(i)?.optString("title").orEmpty()
            if (name.isEmpty() || name.length > MAX_TEXT) continue
            val url = "https://${OnlineSource.IMSLP.host}/wiki/" + Uri.encode(name.replace(' ', '_'), "(),")
            val title = clean(name)
            val match = PERSON.matchEntire(title)
            if (isAllowed(url, OnlineSource.IMSLP.host)) {
                hits += OnlineHit(OnlineSource.IMSLP, match?.groupValues?.get(1) ?: title, match?.groupValues?.get(2).orEmpty(), page = url)
            }
        }
        return hits
    }

    private val DASHES = Regex("[\\s/-]+")
    private val OTHER = Regex("[^a-z0-9_-]")

    /** Schreibweise der Adressen nach der Beschreibung der Schnittstelle. Maßgeblich ist dort nur die Nummer. */
    private fun slug(text: String) = Normalizer.normalize(text, Normalizer.Form.NFD).lowercase(Locale.ROOT)
        .replace(MARKS, "").replace(DASHES, "-").replace(OTHER, "").replace(DASHES, "-").trim('-').removePrefix("the-")

    private fun parseSongsterr(data: String): List<OnlineHit>? {
        val records = JSONObject(data).optJSONArray("records") ?: return null
        val hits = mutableListOf<OnlineHit>()
        for (i in 0 until records.length()) {
            if (hits.size >= MAX_HITS) break
            val record = records.optJSONObject(i) ?: continue
            val id = record.optLong("songId")
            val title = clean(record.optString("title"))
            val artist = clean(record.optString("artist"))
            if (id <= 0 || title.isEmpty()) continue
            val instruments = LinkedHashSet<String>()
            record.optJSONArray("tracks")?.let { tracks ->
                for (t in 0 until tracks.length()) clean(tracks.optJSONObject(t)?.optString("instrument").orEmpty()).takeIf { it.isNotEmpty() }?.let(instruments::add)
            }
            if (record.optBoolean("hasChords")) instruments += "Akkorde"
            val url = "https://${OnlineSource.SONGSTERR.host}/a/wsa/${slug("$artist-$title")}-tab-s$id"
            if (isAllowed(url, OnlineSource.SONGSTERR.host)) {
                hits += OnlineHit(OnlineSource.SONGSTERR, title, artist, instruments.joinToString(", ").take(MAX_TEXT), page = url)
            }
        }
        return hits
    }

    // --- Netz ---

    private val locks = OnlineSource.entries.associateWith { Mutex() }
    private val last = HashMap<OnlineSource, Long>()

    suspend fun search(source: OnlineSource, query: OnlineQuery): List<OnlineHit> = locks.getValue(source).withLock {
        val wait = synchronized(last) { last[source] }?.let { it + PAUSE_MS - System.nanoTime() / 1_000_000 } ?: 0
        if (wait > 0) delay(wait)
        try {
            val data = get(searchUrl(source, searchText(source, query)), source.host, MAX_ANSWER, TIMEOUT_MS)
            kotlinx.coroutines.withContext(Dispatchers.Default) { parse(source, String(data, Charsets.UTF_8)) }
                ?: throw OnlineException("Die Antwort war nicht lesbar.")
        } finally {
            // Auch nach einem Abbruch bleibt die Pause bis zur nächsten Anfrage.
            synchronized(last) { last[source] = System.nanoTime() / 1_000_000 }
        }
    }

    suspend fun download(url: String): ByteArray {
        if (!isAllowed(url, OnlineSource.MUTOPIA.host)) throw OnlineException("Diese Adresse wird nicht geladen.")
        val data = get(url, OnlineSource.MUTOPIA.host, MAX_PDF, DOWNLOAD_TIMEOUT_MS)
        if (!data.decodeToString(0, minOf(5, data.size)).startsWith("%PDF-")) throw OnlineException("Die Datei ist kein PDF.")
        return data
    }

    /** Begrenzt Größe und Gesamtdauer. Weiterleitungen bleiben bei derselben Quelle. */
    private suspend fun get(url: String, host: String, maxSize: Int, timeout: Long): ByteArray {
        var connection: HttpURLConnection? = null
        // Eigener Scope: Eine hängende Verbindung endet erst durch disconnect() und darf den Abbruch nicht aufhalten.
        val job = CoroutineScope(Dispatchers.IO).async {
            runInterruptible {
                var next = url
                repeat(4) {
                    if (!isAllowed(next, host)) throw OnlineException("Nicht erreichbar.")
                    val c = (URL(next).openConnection() as HttpURLConnection).also { connection = it }
                    c.instanceFollowRedirects = false
                    c.connectTimeout = TIMEOUT_MS.toInt()
                    c.readTimeout = TIMEOUT_MS.toInt()
                    // Nur Programm und Version, keine Angaben zu Gerät, Sprache oder Nutzer
                    c.setRequestProperty("User-Agent", "QuavelNoten/${BuildConfig.VERSION_NAME}")
                    c.setRequestProperty("Accept-Language", "*")
                    val code = c.responseCode
                    if (code in 301..308 && code != 304) {
                        next = URI(next).resolve(c.getHeaderField("Location").orEmpty()).toString()
                        c.disconnect()
                        return@repeat
                    }
                    if (code != 200) throw OnlineException("Nicht erreichbar.")
                    return@runInterruptible c.inputStream.use { input ->
                        val out = ByteArrayOutputStream()
                        val buffer = ByteArray(64 shl 10)
                        while (true) {
                            val n = input.read(buffer)
                            if (n < 0) break
                            if (out.size() + n > maxSize) throw OnlineException("Die Antwort ist zu groß.")
                            out.write(buffer, 0, n)
                        }
                        out.toByteArray()
                    }
                }
                throw OnlineException("Nicht erreichbar.")
            }
        }
        try {
            return withTimeout(timeout) { job.await() }
        } catch (_: TimeoutCancellationException) {
            throw OnlineException("Zeit überschritten.")
        } catch (e: OnlineException) {
            throw e
        } catch (_: IOException) {
            throw OnlineException("Nicht erreichbar.")
        } catch (_: IllegalArgumentException) {
            throw OnlineException("Nicht erreichbar.")
        } finally {
            job.cancel()
            connection?.let { c -> Thread { c.disconnect() }.start() }
        }
    }
}
