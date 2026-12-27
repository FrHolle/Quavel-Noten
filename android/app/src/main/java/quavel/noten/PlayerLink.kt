// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.content.ComponentName
import android.content.Context
import androidx.annotation.OptIn
import androidx.core.content.ContextCompat
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi
import androidx.media3.common.util.Util
import androidx.media3.session.MediaController
import androidx.media3.session.SessionToken
import com.google.common.util.concurrent.ListenableFuture
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/** Das laufende Lied. Ohne [id] und [title] ist keines ausgewählt. */
data class Track(val id: String = "", val title: String = "", val artist: String = "") {
    val isEmpty: Boolean get() = id.isEmpty() && title.isBlank()
}

enum class Link { MISSING, WAITING, CONNECTED }

data class PlayerState(val link: Link = Link.WAITING, val track: Track = Track(), val playing: Boolean = false)

/** Verbindung zum Player der Quavel-App. Sie zeigt anderen Apps nur das laufende Lied und lässt sich steuern. */
class PlayerLink(private val context: Context) {
    private val flow = MutableStateFlow(PlayerState())
    val state: StateFlow<PlayerState> = flow

    private var future: ListenableFuture<MediaController>? = null
    private var controller: MediaController? = null

    private val listener = object : Player.Listener {
        override fun onEvents(player: Player, events: Player.Events) = update()
    }

    fun connect() {
        if (future != null) return
        val token = try {
            SessionToken(context, ComponentName(QUAVEL, "$QUAVEL.playback.PlaybackService"))
        } catch (_: IllegalArgumentException) {
            flow.value = PlayerState(Link.MISSING)
            return
        }
        if (flow.value.link == Link.MISSING) flow.value = PlayerState()
        val f = MediaController.Builder(context, token).setListener(object : MediaController.Listener {
            override fun onDisconnected(controller: MediaController) {
                if (this@PlayerLink.controller === controller) release()
            }
        }).buildAsync()
        future = f
        f.addListener({
            if (future !== f) return@addListener
            val c = runCatching { f.get() }.getOrNull()
            if (c == null) {
                future = null
                flow.value = PlayerState()
                return@addListener
            }
            controller = c
            c.addListener(listener)
            update()
        }, ContextCompat.getMainExecutor(context))
    }

    /** Das Lied bleibt bekannt, damit die Noten nach dem Zurückkehren nicht neu aufgebaut werden. */
    fun release() {
        controller?.removeListener(listener)
        controller = null
        future?.let(MediaController::releaseFuture)
        future = null
        flow.value = flow.value.copy(link = Link.WAITING, playing = false)
    }

    @OptIn(UnstableApi::class)
    private fun update() {
        val c = controller ?: return
        val item = c.currentMediaItem
        val meta = c.mediaMetadata
        flow.value = PlayerState(
            Link.CONNECTED,
            if (item == null) Track() else Track(item.mediaId, (meta.title ?: item.mediaMetadata.title ?: "").toString(), (meta.artist ?: item.mediaMetadata.artist ?: "").toString()),
            !Util.shouldShowPlayButton(c),
        )
    }

    @OptIn(UnstableApi::class)
    fun playPause() {
        // Wurde Quavel inzwischen beendet, stellt der Knopf die Verbindung wieder her. Von selbst soll es nicht neu starten.
        controller?.let(Util::handlePlayPauseButtonAction) ?: connect()
    }

    fun rewind() {
        val c = controller ?: return
        if (c.isCommandAvailable(Player.COMMAND_SEEK_IN_CURRENT_MEDIA_ITEM)) c.seekTo((c.currentPosition - REWIND_S * 1000).coerceAtLeast(0))
    }

    companion object {
        const val QUAVEL = "strawberrytag.android"
        const val REWIND_S = 5
    }
}
