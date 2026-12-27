// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Typeface
import android.net.Uri
import android.os.IBinder
import android.os.ParcelFileDescriptor
import android.os.RemoteException
import android.system.ErrnoException
import android.system.Os
import android.system.OsConstants
import android.util.LruCache
import java.io.File
import java.io.IOException
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.TimeoutCancellationException
import kotlinx.coroutines.async
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeout
import kotlinx.coroutines.withTimeoutOrNull

/** Ein geöffnetes Notenblatt. [text] ist bei Textdateien gefüllt und enthält dann die Seiten. */
data class SheetDoc(val files: List<SheetFile>, val pageCount: Int, val text: List<String> = emptyList())

/** Liefert die Seiten eines Blattes als Bild. */
interface Pages {
    suspend fun page(doc: SheetDoc, page: Int, width: Int, dark: Boolean): Bitmap?
}

class PageLoader(private val context: Context) : Pages {

    private data class Key(val uri: String, val page: Int, val width: Int, val dark: Boolean)

    private val cache = object : LruCache<Key, Bitmap>((Runtime.getRuntime().maxMemory() / 3).coerceAtMost(192L shl 20).toInt()) {
        override fun sizeOf(key: Key, value: Bitmap) = value.allocationByteCount
    }
    private val lock = Mutex()

    init {
        // Reste, falls Android die App mitten im Kopieren beendet hat.
        context.cacheDir.listFiles { file -> file.name.startsWith("seite") && file.name.endsWith(".tmp") }?.forEach { it.delete() }
    }

    private var connection: ServiceConnection? = null
    private var service = CompletableDeferred<IPageRenderer>()

    private suspend fun renderer(): IPageRenderer? {
        if (connection == null) {
            val ready = CompletableDeferred<IPageRenderer>().also { service = it }
            val c = object : ServiceConnection {
                override fun onServiceConnected(name: ComponentName, binder: IBinder) {
                    ready.complete(IPageRenderer.Stub.asInterface(binder))
                }

                override fun onServiceDisconnected(name: ComponentName) = drop(this)
                override fun onBindingDied(name: ComponentName) = drop(this)
            }
            connection = c
            if (!context.bindService(Intent(context, RenderService::class.java), c, Context.BIND_AUTO_CREATE)) {
                drop(c)
                return null
            }
        }
        return withTimeoutOrNull(10_000) { service.await() }
    }

    /** Nach einem Absturz des Zeichenprozesses beim nächsten Mal neu verbinden. */
    private fun drop(c: ServiceConnection) {
        if (connection !== c) return
        connection = null
        runCatching { context.unbindService(c) }
    }

    fun close() {
        connection?.let(::drop)
        cache.evictAll()
    }

    // Unabhängig vom Aufrufer: Lesen aus anderen Apps lässt sich nicht unterbrechen und darf niemanden aufhalten.
    private val reading = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    @OptIn(ExperimentalCoroutinesApi::class)
    private suspend fun openInTime(file: SheetFile): ParcelFileDescriptor? {
        val job = reading.async { open(file) }
        try {
            return withTimeout(READ_TIMEOUT_MS) { job.await() }
        } catch (e: CancellationException) {
            // Kommt die Datei später doch noch, wird sie gleich wieder geschlossen.
            job.invokeOnCompletion { if (it == null) runCatching { job.getCompleted()?.close() } }
            if (e is TimeoutCancellationException) return null
            throw e
        }
    }

    private suspend fun <T> call(file: SheetFile, work: (IPageRenderer, ParcelFileDescriptor) -> T): T? = openInTime(file)?.use { fd ->
        lock.withLock {
            val renderer = withContext(Dispatchers.Main.immediate) { renderer() } ?: return@withLock null
            coroutineScope {
                // Der Dienst beendet sich nach 20 Sekunden selbst, das hier ist die zweite Sicherung.
                val guard = launch(Dispatchers.Main.immediate) {
                    delay(RENDER_TIMEOUT_MS)
                    connection?.let(::drop)
                }
                try {
                    withContext(Dispatchers.IO) { work(renderer, fd) }
                } catch (e: CancellationException) {
                    throw e
                } catch (_: RemoteException) {
                    withContext(Dispatchers.Main.immediate) { connection?.let(::drop) }
                    null
                } catch (_: RuntimeException) {
                    // Auch Fehler im Dienst kommen hier an.
                    null
                } finally {
                    guard.cancel()
                }
            }
        }
    }

    /** Netzordner liefern manchmal nur einen Datenstrom. Der PDF-Leser muss aber springen können, dann hilft eine Kopie. */
    private fun open(file: SheetFile): ParcelFileDescriptor? = try {
        val fd = context.contentResolver.openFileDescriptor(Uri.parse(file.uri), "r")
        if (fd == null || isSeekable(fd)) fd else fd.use {
            val copy = File.createTempFile("seite", null, context.cacheDir)
            try {
                ParcelFileDescriptor.AutoCloseInputStream(it).use { input -> copy.outputStream().use { out -> copyLimited(input, out, MAX_COPY) } }
                ParcelFileDescriptor.open(copy, ParcelFileDescriptor.MODE_READ_ONLY)
            } finally {
                // Der offene Zugriff bleibt gültig, die Datei verschwindet mit ihm.
                copy.delete()
            }
        }
    } catch (_: IOException) {
        null
    } catch (_: RuntimeException) {
        // Zugriff entzogen oder Anbieter abgestürzt
        null
    }

    private fun isSeekable(fd: ParcelFileDescriptor) = try {
        Os.lseek(fd.fileDescriptor, 0, OsConstants.SEEK_SET)
        true
    } catch (_: ErrnoException) {
        false
    }

    /** Null, wenn sich die Datei nicht lesen lässt. */
    suspend fun open(files: List<SheetFile>): SheetDoc? {
        val first = files.first()
        return when {
            first.isText -> {
                val job = reading.async {
                    try {
                        context.contentResolver.openInputStream(Uri.parse(first.uri))?.use { readLimited(it, TextPages.MAX_BYTES) }
                    } catch (_: IOException) {
                        null
                    } catch (_: RuntimeException) {
                        null
                    }
                }
                val data = withTimeoutOrNull(READ_TIMEOUT_MS) { job.await() } ?: return null
                val pages = withContext(Dispatchers.Default) { TextPages.split(data) }
                if (pages.isEmpty()) null else SheetDoc(files, pages.size, pages)
            }
            first.isPdf -> call(first) { renderer, fd -> renderer.pageCount(fd) }?.takeIf { it > 0 }?.let { SheetDoc(files, it) }
            else -> SheetDoc(files, files.size)
        }
    }

    override suspend fun page(doc: SheetDoc, page: Int, width: Int, dark: Boolean): Bitmap? {
        if (page !in 0 until doc.pageCount || width < 1) return null
        val pdf = doc.files.first().isPdf
        val file = if (pdf || doc.text.isNotEmpty()) doc.files.first() else doc.files[page]
        val key = Key(file.uri, page, width, dark)
        cache[key]?.let { return it }
        val light = cache[key.copy(dark = false)] ?: (
            if (doc.text.isNotEmpty()) withContext(Dispatchers.Default) { drawText(doc.text, page, width) }
            else call(file) { renderer, fd -> renderer.render(fd, pdf, if (pdf) page else 0, width) }?.takeIf { PageImage.isPage(it, width) }
            ) ?: return null
        val result = if (dark) withContext(Dispatchers.Default) { darkened(light) } else light
        cache.put(key, result)
        return result
    }

    /** Nach Änderungen an den Dateien. */
    fun forget() = cache.evictAll()

    private fun darkened(light: Bitmap): Bitmap = try {
        val pixels = IntArray(light.width * light.height)
        light.getPixels(pixels, 0, light.width, 0, 0, light.width, light.height)
        PageImage.darken(pixels, light.width, light.height)
        Bitmap.createBitmap(pixels, light.width, light.height, Bitmap.Config.ARGB_8888)
    } catch (_: OutOfMemoryError) {
        // Lieber hell als gar nicht.
        light
    }

    companion object {
        private const val READ_TIMEOUT_MS = 60_000L
        private const val RENDER_TIMEOUT_MS = 25_000L
        private const val MAX_COPY = 300 shl 20
        private const val MARGIN = 4 // Rand in Zeichenbreiten

        fun drawText(pages: List<String>, page: Int, width: Int): Bitmap? {
            // Alle Seiten in derselben Schriftgröße
            val columns = maxOf(TextPages.MIN_COLUMNS, pages.maxOf { text -> text.lineSequence().maxOf { it.length } }) + 2 * MARGIN
            val paint = Paint(Paint.ANTI_ALIAS_FLAG or Paint.SUBPIXEL_TEXT_FLAG)
            paint.typeface = Typeface.MONOSPACE
            paint.color = Color.BLACK
            paint.textSize = 100f
            val advance = paint.measureText("M") / 100f
            paint.textSize = width / (advance * columns)
            val lineHeight = paint.textSize * 1.3f
            val lines = pages[page].split('\n')
            val (w, h) = PageImage.size(width, (lineHeight * (lines.size + 4)).toInt(), width) ?: return null
            val bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
            bitmap.eraseColor(Color.WHITE)
            val canvas = Canvas(bitmap)
            canvas.scale(w.toFloat() / width, w.toFloat() / width)
            lines.forEachIndexed { i, line -> canvas.drawText(line, MARGIN * advance * paint.textSize, lineHeight * (i + 3), paint) }
            return bitmap
        }
    }
}
