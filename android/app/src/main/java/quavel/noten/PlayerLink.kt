// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten

import android.content.ComponentName
import android.content.Context
import android.content.pm.PackageManager
import android.media.MediaMetadata
import android.media.browse.MediaBrowser
import android.media.session.MediaController
import android.media.session.PlaybackState
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/** Das laufende Lied. Ohne [id] und [title] ist keines ausgewählt. */
data class Track(val id: String = "", val title: String = "", val artist: String = "") {
    val isEmpty: Boolean get() = id.isEmpty() && title.isBlank()
}

enum class Link { MISSING, WAITING, CONNECTED }

data class PlayerState(val link: Link = Link.WAITING, val track: Track = Track(), val playing: Boolean = false)

/**
 * Verbindung zum Player der Quavel-App, mit den Bordmitteln von Android.
 * Quavel zeigt anderen Apps nur das laufende Lied und lässt sich steuern.
 */
class PlayerLink(private val context: Context) {
    private val flow = MutableStateFlow(PlayerState())
    val state: StateFlow<PlayerState> = flow

    private var browser: MediaBrowser? = null
    private var controller: MediaController? = null
    private var playWhenConnected = false

    private val listener = object : MediaController.Callback() {
        override fun onMetadataChanged(metadata: MediaMetadata?) = update()
        override fun onPlaybackStateChanged(state: PlaybackState?) = update()
        override fun onSessionDestroyed() = release()
    }

    fun connect() {
        if (browser != null) return
        val service = service(context.packageManager)
        if (service == null) {
            flow.value = PlayerState(Link.MISSING)
            return
        }
        if (flow.value.link == Link.MISSING) flow.value = PlayerState()
        var own: MediaBrowser? = null
        val callback = object : MediaBrowser.ConnectionCallback() {
            override fun onConnected() {
                val b = own?.takeIf { it === browser } ?: return
                controller = MediaController(context, b.sessionToken).also { it.registerCallback(listener, Handler(Looper.getMainLooper())) }
                update()
                if (playWhenConnected) controller?.transportControls?.play()
                playWhenConnected = false
            }

            override fun onConnectionSuspended() {
                if (own === browser) release()
            }

            override fun onConnectionFailed() {
                if (own !== browser) return
                release()
                flow.value = PlayerState()
            }
        }
        own = MediaBrowser(context, service, callback, null)
        browser = own
        own.connect()
    }

    /** Das Lied bleibt bekannt, damit die Noten nach dem Zurückkehren nicht neu aufgebaut werden. */
    fun release() {
        controller?.unregisterCallback(listener)
        controller = null
        browser?.disconnect()
        browser = null
        playWhenConnected = false
        if (flow.value.link != Link.MISSING) flow.value = flow.value.copy(link = Link.WAITING, playing = false)
    }

    private fun update() {
        val c = controller ?: return
        flow.value = PlayerState(Link.CONNECTED, c.metadata?.let(::track) ?: Track(), isPlaying(c.playbackState))
    }

    fun playPause() {
        // Wurde Quavel inzwischen beendet, startet der Knopf es neu. Von selbst soll es nicht neu starten.
        val c = controller
        if (c == null) {
            connect()
            playWhenConnected = browser != null
            return
        }
        if (isPlaying(c.playbackState)) c.transportControls.pause() else c.transportControls.play()
    }

    fun rewind() {
        val c = controller ?: return
        val now = c.playbackState ?: return
        if (now.position < 0) return
        // Gemeldet wird die Stelle beim letzten Wechsel, bis jetzt ist sie weitergelaufen.
        val since = if (now.state == PlaybackState.STATE_PLAYING) SystemClock.elapsedRealtime() - now.lastPositionUpdateTime else 0
        c.transportControls.seekTo((now.position + (since * now.playbackSpeed).toLong() - REWIND_S * 1000).coerceAtLeast(0))
    }

    companion object {
        /** App-Kennungen von Quavel, die aktuelle zuerst. Die zweite galt bis 0.11.2. */
        val QUAVEL = listOf("quavel.android", "strawberrytag.android")

        /** Die Klasse heißt unter beiden Kennungen gleich. */
        const val SERVICE = "strawberrytag.android.playback.PlaybackService"
        const val REWIND_S = 5

        /** Der Player der installierten Quavel-App. Sind beide installiert, gilt die aktuelle. */
        fun service(packages: PackageManager): ComponentName? = QUAVEL.map { ComponentName(it, SERVICE) }.firstOrNull {
            try {
                packages.getServiceInfo(it, 0)
                true
            } catch (_: PackageManager.NameNotFoundException) {
                false
            }
        }

        fun track(meta: MediaMetadata): Track {
            fun text(key: String) = meta.getText(key)?.let { singleLine(it.toString(), MAX_NAME) }.orEmpty()
            return Track(
                meta.getString(MediaMetadata.METADATA_KEY_MEDIA_ID).orEmpty().take(MAX_NAME),
                text(MediaMetadata.METADATA_KEY_TITLE).ifEmpty { text(MediaMetadata.METADATA_KEY_DISPLAY_TITLE) },
                text(MediaMetadata.METADATA_KEY_ARTIST),
            )
        }

        fun isPlaying(state: PlaybackState?) = when (state?.state) {
            PlaybackState.STATE_PLAYING, PlaybackState.STATE_BUFFERING, PlaybackState.STATE_CONNECTING -> true
            else -> false
        }
    }
}
