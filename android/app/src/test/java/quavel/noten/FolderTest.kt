// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.content.ContentProvider
import android.content.ContentValues
import android.database.Cursor
import android.database.MatrixCursor
import android.net.Uri
import android.os.Bundle
import android.provider.DocumentsContract
import android.provider.DocumentsContract.Document
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/** Ein Ordner, dessen Inhalt wie bei Cloud-Apps erst bei der zweiten Abfrage vollständig ist. */
class SlowFolder : ContentProvider() {
    private var queries = 0

    override fun onCreate() = true
    override fun query(uri: Uri, projection: Array<String>?, selection: String?, args: Array<String>?, order: String?): Cursor {
        val loading = queries++ == 0
        val cursor = MatrixCursor(projection!!)
        cursor.addRow(arrayOf("1", "Lied.pdf", "application/pdf"))
        cursor.addRow(arrayOf("2", "Bild.zip", "application/zip"))
        if (!loading) cursor.addRow(arrayOf("3", "Neu.pdf", "application/pdf"))
        cursor.extras = Bundle().apply { putBoolean(DocumentsContract.EXTRA_LOADING, loading) }
        return cursor
    }

    override fun getType(uri: Uri) = Document.MIME_TYPE_DIR
    override fun insert(uri: Uri, values: ContentValues?): Uri? = null
    override fun delete(uri: Uri, selection: String?, args: Array<String>?) = 0
    override fun update(uri: Uri, values: ContentValues?, selection: String?, args: Array<String>?) = 0
}

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class FolderTest {
    @Test
    fun loadingFolder() = runBlocking<Unit> {
        Robolectric.setupContentProvider(SlowFolder::class.java, "slow")
        val files = Files(RuntimeEnvironment.getApplication())
        val tree = DocumentsContract.buildTreeDocumentUri("slow", "root")
        val first = files.list(tree)!!
        assertTrue(first.loading)
        assertEquals(listOf("Lied.pdf"), first.files.map { it.name })
        val second = files.list(tree)!!
        assertFalse(second.loading)
        assertEquals(listOf("Lied.pdf", "Neu.pdf"), second.files.map { it.name })
    }
}
