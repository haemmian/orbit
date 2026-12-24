package ch.haemmian.orbit_app

import android.content.ComponentName
import android.graphics.Bitmap
import android.media.MediaMetadata
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import android.util.Log
import java.io.ByteArrayOutputStream
import java.util.zip.CRC32

/**
 * Watches what the phone plays (YouTube Music first, any other player too) and
 * hands it to [OrbitMusicLink], which sends it to Orbit. Orbit's buttons come
 * back here and go to the player.
 *
 * Android only lets an app see other apps' music sessions while the user
 * allowed it "notification access" (Settings > Notifications > Device & app
 * notifications). This service is what that switch turns on. Android keeps it
 * running by itself, also when the Orbit app is closed.
 */
class OrbitMusicService : NotificationListenerService() {
    companion object {
        const val TAG = "OrbitMusic"
        const val YT_MUSIC = "com.google.android.apps.youtube.music"
        const val ART_SIZE = 464 // Orbit wants exactly 464 x 464, it fills the screen (protocol/BLE.md)
        const val ART_MAX = 96 * 1024 // Orbit's limit for one cover
    }

    private val handler = Handler(Looper.getMainLooper())
    private var sessions: MediaSessionManager? = null
    private var controller: MediaController? = null
    private var link: OrbitMusicLink? = null

    // The cover is only made again when the picture changes
    private var artFor: Bitmap? = null
    private var artGen = -1
    private var artJpeg: ByteArray? = null
    private var artKey = 0L

    private val me by lazy { ComponentName(this, OrbitMusicService::class.java) }

    private val sessionsChanged = MediaSessionManager.OnActiveSessionsChangedListener { list ->
        pick(list ?: emptyList())
    }

    private val callback = object : MediaController.Callback() {
        override fun onMetadataChanged(metadata: MediaMetadata?) = update()
        override fun onPlaybackStateChanged(state: PlaybackState?) = update()
        override fun onSessionDestroyed() {
            controller = null
            repick()
        }
    }

    override fun onListenerConnected() {
        Log.i(TAG, "listener connected")
        link = OrbitMusicLink(applicationContext, handler, ::onButton)
        sessions = getSystemService(MediaSessionManager::class.java)
        try {
            sessions?.addOnActiveSessionsChangedListener(sessionsChanged, me, handler)
        } catch (e: SecurityException) {
            Log.w(TAG, "no access to music sessions", e)
        }
        repick()
    }

    override fun onListenerDisconnected() {
        try {
            sessions?.removeOnActiveSessionsChangedListener(sessionsChanged)
        } catch (_: Exception) {
        }
        controller?.unregisterCallback(callback)
        controller = null
        link?.close()
        link = null
    }

    // Music apps post or update their notification when the song or the play
    // state changes; that is a good moment to check which player is playing.
    override fun onNotificationPosted(sbn: StatusBarNotification?) {
        handler.removeCallbacks(repickLater)
        handler.postDelayed(repickLater, 300)
    }

    private val repickLater = Runnable { repick() }

    private fun repick() {
        val list = try {
            sessions?.getActiveSessions(me) ?: emptyList()
        } catch (e: SecurityException) {
            emptyList()
        }
        pick(list)
    }

    private fun isPlaying(c: MediaController) = c.playbackState?.state.let {
        it == PlaybackState.STATE_PLAYING || it == PlaybackState.STATE_BUFFERING
    }

    /** YouTube Music if it plays, else whatever plays, else the last player. */
    private fun pick(list: List<MediaController>) {
        val best = list.firstOrNull { it.packageName == YT_MUSIC && isPlaying(it) }
            ?: list.firstOrNull { isPlaying(it) }
            ?: list.firstOrNull { it.packageName == YT_MUSIC }
            ?: list.firstOrNull()
        if (best?.sessionToken != controller?.sessionToken) {
            controller?.unregisterCallback(callback)
            controller = best
            best?.registerCallback(callback, handler)
        }
        update()
    }

    private fun update() {
        val l = link ?: return
        val c = controller
        val md = c?.metadata
        val title = md?.getString(MediaMetadata.METADATA_KEY_TITLE)
            ?: md?.getString(MediaMetadata.METADATA_KEY_DISPLAY_TITLE) ?: ""
        val artist = md?.getString(MediaMetadata.METADATA_KEY_ARTIST)
            ?: md?.getString(MediaMetadata.METADATA_KEY_ALBUM_ARTIST)
            ?: md?.getString(MediaMetadata.METADATA_KEY_DISPLAY_SUBTITLE) ?: ""
        val state = when {
            c == null || title.isEmpty() -> -1
            isPlaying(c) -> 1
            c.playbackState?.state == PlaybackState.STATE_PAUSED -> 0
            else -> -1
        }
        val bmp = md?.getBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART)
            ?: md?.getBitmap(MediaMetadata.METADATA_KEY_ART)
            ?: md?.getBitmap(MediaMetadata.METADATA_KEY_DISPLAY_ICON)
        makeCover(bmp)
        l.setTrack(OrbitMusicLink.Track(state, title, artist, if (bmp != null) artKey else 0L, artJpeg))
    }

    /** Square, 464 x 464, JPEG: about 25-50 KB, one to three seconds over Bluetooth. */
    private fun makeCover(bmp: Bitmap?) {
        if (bmp == null) {
            artFor = null; artJpeg = null; artKey = 0L
            return
        }
        if (bmp === artFor && bmp.generationId == artGen) return
        try {
            val src = if (Build.VERSION.SDK_INT >= 26 && bmp.config == Bitmap.Config.HARDWARE)
                bmp.copy(Bitmap.Config.ARGB_8888, false) else bmp
            val side = minOf(src.width, src.height)
            val crop = Bitmap.createBitmap(src, (src.width - side) / 2, (src.height - side) / 2, side, side)
            val small = Bitmap.createScaledBitmap(crop, ART_SIZE, ART_SIZE, true)
            var bytes = ByteArray(0)
            for (q in intArrayOf(75, 60, 45)) {   // smaller until it fits
                val out = ByteArrayOutputStream()
                small.compress(Bitmap.CompressFormat.JPEG, q, out)
                bytes = out.toByteArray()
                if (bytes.size <= ART_MAX) break
            }
            val crc = CRC32().apply { update(bytes) }.value and 0x7fffffffL
            artJpeg = bytes
            artKey = if (crc == 0L) 1L else crc
            artFor = bmp
            artGen = bmp.generationId
        } catch (e: Exception) {
            Log.w(TAG, "cover failed", e)
            artJpeg = null; artKey = 0L
        }
    }

    /** A button on Orbit. */
    private fun onButton(what: String) {
        val c = controller ?: return
        val t = c.transportControls
        when (what) {
            "next" -> t.skipToNext()
            "prev" -> t.skipToPrevious()
            "toggle" -> if (isPlaying(c)) t.pause() else t.play()
        }
    }
}
