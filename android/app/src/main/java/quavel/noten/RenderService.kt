// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.app.Service
import android.content.Intent
import android.content.res.AssetFileDescriptor
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.ImageDecoder
import android.graphics.pdf.PdfRenderer
import android.os.IBinder
import android.os.ParcelFileDescriptor
import android.os.Process
import java.util.concurrent.Callable
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

/**
 * Zeichnet Seiten in einem abgeschotteten Prozess ohne eigene Rechte. Noten können von überall stammen:
 * Eine beschädigte oder bösartige Datei erreicht so weder andere Dateien noch das Netz und reißt die App nicht mit.
 */
class RenderService : Service() {

    private val watchdog = Executors.newSingleThreadScheduledExecutor()

    private fun <T> guarded(file: ParcelFileDescriptor?, failed: T, work: (ParcelFileDescriptor) -> T): T {
        file ?: return failed
        // Ein hängender Decoder lässt sich nicht abbrechen, nur mitsamt dem Prozess beenden.
        val kill = watchdog.schedule({ Process.killProcess(Process.myPid()) }, TIMEOUT_S, TimeUnit.SECONDS)
        return try {
            file.use(work)
        } catch (_: Exception) {
            failed
        } catch (_: OutOfMemoryError) {
            failed
        } finally {
            kill.cancel(false)
        }
    }

    private val binder = object : IPageRenderer.Stub() {
        override fun pageCount(file: ParcelFileDescriptor?): Int = guarded(file, 0) { fd -> PdfRenderer(fd.dup()).use { it.pageCount } }

        override fun render(file: ParcelFileDescriptor?, pdf: Boolean, page: Int, width: Int): Bitmap? =
            guarded(file, null) { fd -> if (pdf) renderPdf(fd, page, width) else renderImage(fd, width) }
    }

    private fun renderPdf(file: ParcelFileDescriptor, number: Int, width: Int): Bitmap? = PdfRenderer(file.dup()).use { pdf ->
        pdf.openPage(number).use { page ->
            val (w, h) = PageImage.size(page.width, page.height, width) ?: return null
            val bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
            bitmap.eraseColor(Color.WHITE)
            page.render(bitmap, null, null, PdfRenderer.Page.RENDER_MODE_FOR_DISPLAY)
            bitmap
        }
    }

    private fun renderImage(file: ParcelFileDescriptor, width: Int): Bitmap? {
        val source = ImageDecoder.createSource(Callable { AssetFileDescriptor(file.dup(), 0, AssetFileDescriptor.UNKNOWN_LENGTH) })
        // Dreht Handyfotos nach der Exif-Angabe.
        val image = ImageDecoder.decodeBitmap(source) { decoder, info, _ ->
            decoder.allocator = ImageDecoder.ALLOCATOR_SOFTWARE
            val (w, h) = PageImage.size(info.size.width, info.size.height, width) ?: throw IllegalArgumentException()
            decoder.setTargetSize(w, h)
        }
        // Exportierte Noten haben oft einen durchsichtigen Hintergrund.
        if (!image.hasAlpha()) return image
        val page = Bitmap.createBitmap(image.width, image.height, Bitmap.Config.ARGB_8888)
        page.eraseColor(Color.WHITE)
        Canvas(page).drawBitmap(image, 0f, 0f, null)
        return page
    }

    override fun onBind(intent: Intent): IBinder = binder

    override fun onDestroy() {
        watchdog.shutdownNow()
        super.onDestroy()
    }

    private companion object {
        const val TIMEOUT_S = 20L
    }
}
