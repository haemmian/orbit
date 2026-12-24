package ch.haemmian.orbit_app

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.os.Handler
import android.util.Log
import java.util.UUID

/**
 * The music link to Orbit: its own Bluetooth connection, next to the one the
 * app's screens use (Android shares the radio link between them). It works with
 * the app closed. See protocol/BLE.md, "Music".
 *
 * Orbit switches Bluetooth off while its screen is dark. While something plays,
 * this link stays "waiting" (Android's autoConnect, which costs the phone very
 * little) and is back as soon as Orbit wakes up. With nothing playing for a few
 * minutes it lets go completely.
 *
 * Everything runs on [handler] (the main thread); Bluetooth callbacks are
 * posted there first. One Bluetooth operation at a time, the next one starts
 * when the last one is done.
 */
@SuppressLint("MissingPermission") // checked in canUseBluetooth()
class OrbitMusicLink(
    private val ctx: Context,
    private val handler: Handler,
    private val onButton: (String) -> Unit,
) {
    data class Track(val state: Int, val title: String, val artist: String, val artKey: Long, val art: ByteArray?) {
        /** What goes into the MUSIC characteristic. */
        fun text(): String = "p=$state\nt=${clean(title)}\na=${clean(artist)}\nk=$artKey"
        private fun clean(s: String) = s.replace('\n', ' ').take(120)
    }

    companion object {
        const val TAG = "OrbitMusic"
        val SERVICE: UUID = UUID.fromString("4f520001-3508-4858-912b-5322d6695a8f")
        val COMMAND: UUID = UUID.fromString("4f520003-3508-4858-912b-5322d6695a8f")
        val MUSIC: UUID = UUID.fromString("4f520006-3508-4858-912b-5322d6695a8f")
        val ART: UUID = UUID.fromString("4f520007-3508-4858-912b-5322d6695a8f")
        val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
        const val LET_GO_MS = 3 * 60_000L // nothing playing this long: stop waiting for Orbit
    }

    private var gatt: BluetoothGatt? = null
    private var ready = false
    private var closed = false
    private var mtu = 23
    private var want: Track? = null
    private var sentText: String? = null
    private var sentArtKey = 0L

    private val ops = ArrayDeque<() -> Boolean>()
    private var busy = false

    fun setTrack(t: Track) {
        if (closed) return
        want = t
        handler.removeCallbacks(letGo)
        if (t.state >= 0) connect() else handler.postDelayed(letGo, LET_GO_MS)
        if (ready) push()
    }

    fun close() {
        closed = true
        handler.removeCallbacks(letGo)
        drop()
    }

    private val letGo = Runnable { if ((want?.state ?: -1) < 0) drop() }

    // ---- connection ------------------------------------------------------------

    private fun canUseBluetooth(): Boolean =
        Build.VERSION.SDK_INT < 31 ||
            ctx.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) == PackageManager.PERMISSION_GRANTED

    /** The Orbit and code the app's screens saved (shared_preferences). */
    private fun saved(): Pair<String, String>? {
        val p = ctx.getSharedPreferences("FlutterSharedPreferences", Context.MODE_PRIVATE)
        val id = p.getString("flutter.orbit.device", null) ?: return null
        val pin = p.getString("flutter.orbit.pin", null) ?: return null
        return id to pin
    }

    private fun connect() {
        if (gatt != null || closed) return
        val (id, _) = saved() ?: return            // the app never met an Orbit yet
        if (!canUseBluetooth()) return
        val adapter = ctx.getSystemService(BluetoothManager::class.java)?.adapter ?: return
        if (!adapter.isEnabled) return
        val device = try {
            adapter.getRemoteDevice(id)
        } catch (e: IllegalArgumentException) {
            return
        }
        Log.i(TAG, "waiting for Orbit $id")
        gatt = device.connectGatt(ctx, true, callback, BluetoothDevice.TRANSPORT_LE)
    }

    private fun drop() {
        ready = false
        ops.clear()
        busy = false
        try {
            gatt?.disconnect()
            gatt?.close()
        } catch (_: Exception) {
        }
        gatt = null
    }

    private fun onConnected(g: BluetoothGatt) {
        Log.i(TAG, "Orbit is here")
        ready = false
        sentText = null
        sentArtKey = 0L
        if (!g.requestMtu(247)) g.discoverServices()
    }

    private fun onLost() {
        Log.i(TAG, "Orbit went to sleep")
        drop()
        // Wait again (a fresh autoConnect) while something plays
        if (!closed && (want?.state ?: -1) >= 0) handler.postDelayed({ connect() }, 1000)
    }

    private fun onServices(g: BluetoothGatt) {
        val svc = g.getService(SERVICE)
        val music = svc?.getCharacteristic(MUSIC)
        val cmd = svc?.getCharacteristic(COMMAND)
        if (svc == null || music == null || cmd == null) {
            Log.w(TAG, "this Orbit has no music yet (old firmware)")
            return
        }
        val pin = saved()?.second ?: return
        // Orbit's buttons come back as notifications
        op {
            g.setCharacteristicNotification(music, true)
            val d = music.getDescriptor(CCCD) ?: return@op false
            write(g, d, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
        }
        op { write(g, cmd, "pin=$pin,q".toByteArray(), BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) }
        op { ready = true; push(); false }
    }

    /** Send what changed: the song text, then the cover in pieces. */
    private fun push() {
        val g = gatt ?: return
        val t = want ?: return
        val svc = g.getService(SERVICE) ?: return
        val music = svc.getCharacteristic(MUSIC) ?: return
        val text = t.text()
        if (text != sentText) {
            sentText = text
            val bytes = text.toByteArray(Charsets.UTF_8).let { if (it.size > 390) it.copyOf(390) else it }
            op { write(g, music, bytes, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) }
        }
        val art = t.art
        val artChr = svc.getCharacteristic(ART)
        if (art != null && t.artKey != 0L && t.artKey != sentArtKey && artChr != null && art.size <= 96 * 1024) {
            sentArtKey = t.artKey
            val key = t.artKey.toInt()
            op { write(g, artChr, byteArrayOf('B'.code.toByte()) + le(key) + le(art.size), BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) }
            val piece = (mtu - 3 - 5).coerceIn(15, 240)
            var off = 0
            var n = 0
            while (off < art.size) {
                val start = off
                val end = minOf(art.size, off + piece)
                // Every 16th piece waits for Orbit's answer, so the phone never runs ahead
                val type = if (++n % 16 == 0) BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
                    else BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
                op {
                    write(g, artChr, byteArrayOf('D'.code.toByte()) + le(start) + art.copyOfRange(start, end), type)
                }
                off = end
            }
            op { write(g, artChr, byteArrayOf('E'.code.toByte()) + le(key), BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) }
        }
    }

    private fun le(v: Int) = byteArrayOf(v.toByte(), (v shr 8).toByte(), (v shr 16).toByte(), (v shr 24).toByte())

    // ---- one operation at a time ------------------------------------------------

    /** [start] returns true if it started a Bluetooth operation (wait for its callback). */
    private fun op(start: () -> Boolean) {
        ops.addLast(start)
        if (!busy) next()
    }

    private fun next() {
        busy = false
        while (!busy && ops.isNotEmpty()) {
            val o = ops.removeFirst()
            val started = try {
                o()
            } catch (e: Exception) {
                Log.w(TAG, "op failed", e); false
            }
            if (started) busy = true
        }
    }

    @Suppress("DEPRECATION")
    private fun write(g: BluetoothGatt, c: BluetoothGattCharacteristic, v: ByteArray, type: Int): Boolean =
        if (Build.VERSION.SDK_INT >= 33) {
            g.writeCharacteristic(c, v, type) == BluetoothGatt.GATT_SUCCESS
        } else {
            c.writeType = type
            c.value = v
            g.writeCharacteristic(c)
        }

    @Suppress("DEPRECATION")
    private fun write(g: BluetoothGatt, d: BluetoothGattDescriptor, v: ByteArray): Boolean =
        if (Build.VERSION.SDK_INT >= 33) {
            g.writeDescriptor(d, v) == BluetoothGatt.GATT_SUCCESS
        } else {
            d.value = v
            g.writeDescriptor(d)
        }

    private fun onNotify(c: BluetoothGattCharacteristic, v: ByteArray) {
        if (c.uuid != MUSIC) return
        val s = String(v, Charsets.UTF_8)
        if (s.startsWith("btn=")) onButton(s.substring(4).trim())
    }

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            handler.post {
                if (g != gatt) return@post
                if (newState == BluetoothProfile.STATE_CONNECTED) onConnected(g) else onLost()
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, newMtu: Int, status: Int) {
            handler.post {
                if (g != gatt) return@post
                if (status == BluetoothGatt.GATT_SUCCESS) mtu = newMtu
                g.discoverServices()
            }
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
            handler.post { if (g == gatt && status == BluetoothGatt.GATT_SUCCESS) onServices(g) }
        }

        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
            handler.post { if (g == gatt) next() }
        }

        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) {
            handler.post { if (g == gatt) next() }
        }

        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) {
            handler.post { onNotify(c, value) }
        }

        @Deprecated("Android 12 and older")
        @Suppress("DEPRECATION")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            if (Build.VERSION.SDK_INT >= 33) return // the other one is called there
            val v = c.value ?: return
            handler.post { onNotify(c, v) }
        }
    }
}
