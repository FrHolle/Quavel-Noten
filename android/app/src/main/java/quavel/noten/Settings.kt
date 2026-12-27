// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.content.Context
import androidx.core.content.edit
import java.security.MessageDigest
import java.text.Normalizer
import java.util.Locale
import org.json.JSONArray
import org.json.JSONObject

enum class ThemeMode(val label: String) { AUTO("Automatisch"), LIGHT("Hell"), DARK("Dunkel") }

class Settings(context: Context) {
    private val prefs = context.getSharedPreferences("quavel-noten", Context.MODE_PRIVATE)

    var sheetDir: String?
        get() = prefs.getString("sheet_dir", null)
        set(value) = prefs.edit { putString("sheet_dir", value) }

    var theme: ThemeMode
        get() = ThemeMode.entries.firstOrNull { it.name == prefs.getString("theme", null) } ?: ThemeMode.AUTO
        set(value) = prefs.edit { putString("theme", value.name) }

    var darkPages: Boolean
        get() = prefs.getBoolean("dark_pages", false)
        set(value) = prefs.edit { putBoolean("dark_pages", value) }

    /** Songsterr sperrt seine Suche in robots.txt für automatische Zugriffe, deshalb nur auf Wunsch. */
    fun isOn(source: OnlineSource) = prefs.getBoolean("online_${source.name}", source != OnlineSource.SONGSTERR)
    fun setOn(source: OnlineSource, on: Boolean) = prefs.edit { putBoolean("online_${source.name}", on) }

    fun assigned(track: Track): List<SheetFile> = read(prefs.getString(key(track), null))

    fun assign(track: Track, files: List<SheetFile>) = prefs.edit {
        if (files.isEmpty()) return@edit run { remove(key(track)) }
        val array = JSONArray()
        files.forEach { array.put(JSONObject().put("name", it.name).put("uri", it.uri)) }
        putString(key(track), array.toString())
    }

    /** Auch für einen Ordner: gibt es noch Zuordnungen zu Dateien darin? */
    fun isAssigned(uri: String) = prefs.all.any { (key, value) ->
        key.startsWith(PREFIX) && read(value as? String).any { it.uri == uri || it.uri.startsWith("$uri/") }
    }

    private fun read(json: String?): List<SheetFile> = runCatching {
        val array = JSONArray(json ?: return emptyList())
        List(array.length()) { i -> array.getJSONObject(i).let { SheetFile(it.getString("name"), it.getString("uri")) } }
    }.getOrDefault(emptyList())

    companion object {
        private const val PREFIX = "assignment_"

        /**
         * Android nennt anderen Apps den Speicherort eines Liedes nicht, deshalb gilt eine Zuordnung für Interpret und Titel.
         * Als Prüfsumme, weil die Kennung gestreamter Lieder Zugangsdaten enthalten könnte.
         */
        fun key(track: Track): String {
            val name = if (track.title.isBlank()) "id\n${track.id}" else "${track.artist.trim()}\n${track.title.trim()}"
            val bytes = Normalizer.normalize(name, Normalizer.Form.NFC).lowercase(Locale.ROOT).toByteArray()
            return PREFIX + MessageDigest.getInstance("SHA-256").digest(bytes).joinToString("") { "%02x".format(it) }
        }
    }
}
