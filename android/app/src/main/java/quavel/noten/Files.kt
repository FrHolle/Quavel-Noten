// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.content.ContentResolver
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.DocumentsContract
import android.provider.DocumentsContract.Document
import android.provider.OpenableColumns
import android.webkit.MimeTypeMap
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.text.Normalizer
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.withContext

fun copyLimited(input: InputStream, out: OutputStream, max: Int) {
    val buffer = ByteArray(64 shl 10)
    var size = 0L
    while (true) {
        val n = input.read(buffer)
        if (n < 0) return
        size += n
        if (size > max) throw IOException("zu groß")
        out.write(buffer, 0, n)
    }
}

/** Liest höchstens ein Byte mehr als erlaubt, daran ist eine zu große Datei erkennbar. */
fun readLimited(input: InputStream, max: Int): ByteArray {
    val out = ByteArrayOutputStream()
    val buffer = ByteArray(64 shl 10)
    while (out.size() <= max) {
        val n = input.read(buffer, 0, minOf(buffer.size, max + 1 - out.size()))
        if (n < 0) break
        out.write(buffer, 0, n)
    }
    return out.toByteArray()
}

private val SLASH = Regex("\\s*[/\\\\|]\\s*")
private val FORBIDDEN = Regex("[<>:\"?*\\p{C}]")
private val EDGES = Regex("^[\\s.]+|[\\s.]+$")
private val SPACES = Regex("\\s+")

/** Dateiname, den jedes Dateisystem annimmt. Leer, wenn nichts übrig bleibt. */
fun safeName(name: String): String {
    var safe = Normalizer.normalize(name.take(200), Normalizer.Form.NFC).replace(SLASH, " - ").replace(FORBIDDEN, "")
    safe = safe.replace(SPACES, " ").replace(EDGES, "")
    // Dateisysteme zählen Bytes, dazu kommen noch Endung und Nummer.
    while (safe.toByteArray().size > 200) safe = safe.dropLast(1)
    if (safe.lastOrNull()?.isHighSurrogate() == true) safe = safe.dropLast(1)
    return safe.trim()
}

/** Name für Anzeige und Vergleich, die Endung bleibt erhalten. */
fun shortName(name: String): String {
    if (name.length <= 255) return singleLine(name, 255)
    val suffix = name.takeLast(20).substringAfterLast('.', "")
    return singleLine(name, 200) + if (suffix.isEmpty()) "" else "." + singleLine(suffix, 20)
}

/** Inhalt des Notenordners. [loading]: Der Anbieter, etwa eine Cloud-App, holt noch Dateien nach. */
class Folder(val files: List<SheetFile>, val loading: Boolean)

/** Zugriff auf Dateien und Ordner, die der Nutzer im Auswahlfenster von Android freigegeben hat. */
class Files(private val context: Context) {
    private val resolver: ContentResolver get() = context.contentResolver

    /** Schutz vor versehentlich gewählten Riesenordnern. */
    private val maxFiles = 50_000

    /** Alle Noten im Ordner mit Unterordnern. Null, wenn der Ordner nicht mehr erreichbar ist. */
    suspend fun list(tree: Uri): Folder? = withContext(Dispatchers.IO) {
        val root = try {
            DocumentsContract.getTreeDocumentId(tree)
        } catch (_: IllegalArgumentException) {
            return@withContext null
        }
        val files = mutableListOf<SheetFile>()
        val dirs = ArrayDeque(listOf(root))
        val seen = hashSetOf(root)
        var count = 0
        var loading = false
        while (dirs.isNotEmpty() && count < maxFiles) {
            ensureActive()
            val dir = dirs.removeFirst()
            val children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, dir)
            val columns = arrayOf(Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE)
            val ok = try {
                resolver.query(children, columns, null, null, null)?.use { cursor ->
                    if (cursor.extras?.getBoolean(DocumentsContract.EXTRA_LOADING) == true) loading = true
                    while (cursor.moveToNext() && ++count <= maxFiles) {
                        val id = cursor.getString(0) ?: continue
                        if (cursor.getString(2) == Document.MIME_TYPE_DIR) {
                            if (seen.add(id)) dirs += id
                            continue
                        }
                        val file = SheetFile(shortName(cursor.getString(1) ?: continue), DocumentsContract.buildDocumentUriUsingTree(tree, id).toString(), dir)
                        if (file.isSheet) files += file
                    }
                    true
                } ?: false
            } catch (_: RuntimeException) {
                false
            }
            if (!ok && dir == root) return@withContext null
        }
        Folder(files, loading)
    }

    /** Null, wenn es die Datei nicht mehr gibt oder der Zugriff fehlt. */
    suspend fun describe(uri: Uri): SheetFile? = withContext(Dispatchers.IO) {
        try {
            resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { cursor ->
                if (!cursor.moveToFirst()) return@use null
                val name = cursor.getString(0) ?: return@use null
                SheetFile(withSuffix(shortName(name), resolver.getType(uri)), uri.toString())
            }
        } catch (_: RuntimeException) {
            null
        }
    }

    /** Manche Apps nennen beim Weitergeben nur einen Titel ohne Endung. */
    private fun withSuffix(name: String, type: String?): String {
        if (SheetFile(name, "").isSheet) return name
        val suffix = type?.let { MimeTypeMap.getSingleton().getExtensionFromMimeType(it) } ?: return name
        return "$name.$suffix".takeIf { SheetFile(it, "").isSheet } ?: name
    }

    fun keepAccess(uri: Uri, write: Boolean = false) {
        val flags = Intent.FLAG_GRANT_READ_URI_PERMISSION or if (write) Intent.FLAG_GRANT_WRITE_URI_PERMISSION else 0
        try {
            resolver.takePersistableUriPermission(uri, flags)
        } catch (_: SecurityException) {
            // Der Anbieter erlaubt keinen dauerhaften Zugriff, die Datei gilt dann nur bis zum Neustart.
        }
    }

    fun releaseAccess(uri: Uri) {
        for (permission in resolver.persistedUriPermissions) {
            if (permission.uri != uri) continue
            val flags = (if (permission.isReadPermission) Intent.FLAG_GRANT_READ_URI_PERMISSION else 0) or
                (if (permission.isWritePermission) Intent.FLAG_GRANT_WRITE_URI_PERMISSION else 0)
            runCatching { resolver.releasePersistableUriPermission(uri, flags) }
        }
    }

    /** Legt eine neue Datei im Notenordner an. Vorhandene überschreibt Android nicht, es hängt eine Nummer an. */
    suspend fun save(tree: Uri, name: String, suffix: String, write: (OutputStream) -> Unit): SheetFile? = withContext(Dispatchers.IO) {
        val safe = safeName(name).ifEmpty { return@withContext null }
        var target: Uri? = null
        try {
            val dir = DocumentsContract.buildDocumentUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree))
            val type = if (suffix == "pdf") "application/pdf" else "application/octet-stream"
            target = DocumentsContract.createDocument(resolver, dir, type, if (suffix.isEmpty()) safe else "$safe.$suffix") ?: return@withContext null
            (resolver.openOutputStream(target) ?: throw IOException()).use(write)
            describe(target) ?: throw IOException()
        } catch (e: Exception) {
            // Keine halbe Datei zurücklassen.
            target?.let { runCatching { DocumentsContract.deleteDocument(resolver, it) } }
            if (e is kotlinx.coroutines.CancellationException) throw e
            null
        }
    }

    /** Übernimmt eine gewählte Datei in den Notenordner. Was dort schon liegt, bleibt, wo es ist. */
    suspend fun import(tree: Uri, folder: List<SheetFile>, source: Uri): SheetFile? {
        val id = runCatching { DocumentsContract.getDocumentId(source) }.getOrNull()
        if (id != null && source.authority == tree.authority) {
            folder.firstOrNull { DocumentsContract.getDocumentId(Uri.parse(it.uri)) == id }?.let { return it }
        }
        val file = describe(source)?.takeIf { it.isSheet } ?: return null
        return save(tree, file.base, file.suffix) { out ->
            (resolver.openInputStream(source) ?: throw IOException()).use { copyLimited(it, out, MAX_IMPORT) }
        }
    }

    private companion object {
        const val MAX_IMPORT = 300 shl 20
    }
}
