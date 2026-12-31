// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.annotation.SuppressLint
import android.content.ActivityNotFoundException
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.view.KeyEvent
import android.view.WindowManager
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import quavel.noten.ui.MainActions
import quavel.noten.ui.MainScreen
import quavel.noten.ui.MainState
import quavel.noten.ui.NotenTheme
import quavel.noten.ui.OnlineActions
import quavel.noten.ui.OnlineScreen
import quavel.noten.ui.OnlineState
import quavel.noten.ui.isDark

private const val SOURCE_URL = "https://github.com/FrHolle/Quavel-Noten"

class MainActivity : ComponentActivity() {
    private val model: NotenModel by viewModels()

    /** Tasten gelten nur, solange die Noten zu sehen sind, sonst fehlten sie beim Tippen in der Online-Suche. */
    private var onSheets = true

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        if (savedInstanceState == null) open(intent) else model.restore(savedInstanceState)
        setContent {
            val dark = isDark(model.theme)
            LaunchedEffect(dark) {
                val style = if (dark) SystemBarStyle.dark(0) else SystemBarStyle.light(0, 0)
                enableEdgeToEdge(style, style)
            }
            NotenTheme(dark) { Content() }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        open(intent)
    }

    private fun open(intent: Intent?) {
        val uri = intent?.data ?: return
        if (intent.action == Intent.ACTION_VIEW && uri.scheme == "content") model.openFile(uri)
    }

    override fun onStart() {
        super.onStart()
        model.start()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        model.save(outState)
    }

    override fun onStop() {
        model.stop()
        super.onStop()
    }

    // Notenpedale melden sich meist als Pfeil- oder Bildtasten.
    // Lint hält die öffentliche Methode wegen einer Zwischenklasse von AndroidX für gesperrt.
    @SuppressLint("RestrictedApi")
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (!onSheets) return super.dispatchKeyEvent(event)
        val action: () -> Unit = when (event.keyCode) {
            KeyEvent.KEYCODE_PAGE_DOWN, KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.KEYCODE_DPAD_DOWN -> model.view::forward
            KeyEvent.KEYCODE_PAGE_UP, KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_UP -> model.view::back
            KeyEvent.KEYCODE_SPACE -> model::playPause
            KeyEvent.KEYCODE_DEL -> model::rewind
            else -> return super.dispatchKeyEvent(event)
        }
        // Ohne Noten dienen die Pfeile wie gewohnt zum Bewegen zwischen den Knöpfen.
        if (model.doc == null && event.keyCode != KeyEvent.KEYCODE_DEL) return super.dispatchKeyEvent(event)
        if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) action()
        return true
    }

    private fun start(intent: Intent) {
        try {
            startActivity(intent)
        } catch (_: ActivityNotFoundException) {
            Toast.makeText(this, "Dafür ist keine App installiert.", Toast.LENGTH_LONG).show()
        } catch (_: SecurityException) {
            Toast.makeText(this, "Der Zugriff auf die Datei ist abgelaufen.", Toast.LENGTH_LONG).show()
        }
    }

    private fun browse(url: String) = start(Intent(Intent.ACTION_VIEW, Uri.parse(url)))

    private fun openExternal() {
        val uri = Uri.parse(model.current?.files?.first()?.uri ?: return)
        val view = Intent(Intent.ACTION_VIEW).setDataAndType(uri, contentResolver.getType(uri) ?: "application/octet-stream")
        start(Intent.createChooser(view.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION), null))
    }

    @Composable
    private fun Content() {
        var online by rememberSaveable { mutableStateOf(false) }
        var about by rememberSaveable { mutableStateOf(false) }
        var fullScreen by rememberSaveable { mutableStateOf(false) }
        // Das Lied kann wechseln, während die Auswahl offen ist.
        var assignTo by rememberSaveable(stateSaver = TrackSaver) { mutableStateOf(Track()) }
        var acceptAfterDir by rememberSaveable { mutableStateOf(false) }
        var importAfterDir by rememberSaveable { mutableStateOf(false) }

        val any = arrayOf("*/*")
        val openFile = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { it?.let(model::openFile) }
        val assign = rememberLauncherForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { model.assign(it, assignTo) }
        val import = rememberLauncherForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { model.online.import(it) }
        val chooseDir = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
            if (uri != null) {
                model.chooseSheetDir(uri)
                if (acceptAfterDir) model.online.accept()
                if (importAfterDir) import.launch(any)
            }
            acceptAfterDir = false
            importAfterDir = false
        }

        val immersive = fullScreen && !online && model.doc != null
        LaunchedEffect(immersive) {
            val bars = WindowCompat.getInsetsController(window, window.decorView)
            bars.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            if (immersive) bars.hide(WindowInsetsCompat.Type.systemBars()) else bars.show(WindowInsetsCompat.Type.systemBars())
        }
        // Beim Spielen hat niemand eine Hand frei, um den Bildschirm wach zu halten.
        val awake = !online && model.doc != null
        LaunchedEffect(awake) {
            if (awake) window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON) else window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        }
        LaunchedEffect(online) { onSheets = !online }

        if (online) {
            val search = model.online
            BackHandler { if (search.hit != null) search.select(null) else online = false }
            val state = OnlineState(
                search.song, search.query, search.sources, search.shown, search.errors.map { "${it.key.label}: ${it.value}" },
                search.pending > 0, search.searched, search.canSearch, search.hit, search.accepted[search.hit?.pdf.orEmpty()] == true,
                search.preview, search.loading, search.status, model.darkPages,
            )
            val actions = OnlineActions(
                close = { online = false }, detach = search::detach, edit = search::edit, toggle = search::toggle, search = search::search,
                select = search::select, preview = search::showPreview,
                accept = { if (model.sheetDir == null) { acceptAfterDir = true; chooseDir.launch(null) } else search.accept() },
                browser = { search.hit?.let { browse(it.page) } },
                import = { if (model.sheetDir == null) { importAfterDir = true; chooseDir.launch(null) } else import.launch(any) },
            )
            OnlineScreen(state, actions, search.view, model.loader)
        } else {
            BackHandler(immersive) { fullScreen = false }
            val state = MainState(
                model.player, model.sheets, model.selected, model.opened, model.doc, model.notice,
                model.sheetDir != null, model.hasAssignment, model.darkPages, model.theme, fullScreen,
            )
            val actions = MainActions(
                playPause = model::playPause, rewind = model::rewind, select = model::select,
                openFile = { openFile.launch(any) }, closeFile = model::closeFile,
                assign = { assignTo = model.track; assign.launch(any) }, accept = model::acceptSuggestion, unassign = model::unassign,
                external = ::openExternal,
                chooseDir = { chooseDir.launch(model.sheetDir?.let(Uri::parse)) }, forgetDir = { model.chooseSheetDir(null) },
                online = { model.online.begin(); online = true },
                openQuavel = { PlayerLink.service(packageManager)?.let { packageManager.getLaunchIntentForPackage(it.packageName) }?.let(::start) },
                darkPages = model::changeDarkPages, theme = model::changeTheme, fullScreen = { fullScreen = it }, about = { about = true },
                pageFailed = model::pageFailed,
            )
            MainScreen(state, actions, model.view, model.loader)
        }

        if (about) {
            AlertDialog(
                { about = false },
                { TextButton({ about = false }) { Text("Schließen") } },
                dismissButton = { TextButton({ browse(SOURCE_URL) }) { Text("Quelltext") } },
                title = { Text("Quavel Noten ${BuildConfig.VERSION_NAME}") },
                text = {
                    Text(
                        "Zeigt die Noten zum Lied, das gerade in Quavel läuft.\n\n" +
                            "Freie Software unter der GNU General Public License, Version 3 oder neuer, ohne jede Gewährleistung.\n\n" +
                            "Verwendet AndroidX und Kotlin (Apache-Lizenz 2.0).",
                    )
                },
            )
        }
    }

    private companion object {
        val TrackSaver = androidx.compose.runtime.saveable.listSaver<Track, String>({ listOf(it.id, it.title, it.artist) }, { Track(it[0], it[1], it[2]) })
    }
}
