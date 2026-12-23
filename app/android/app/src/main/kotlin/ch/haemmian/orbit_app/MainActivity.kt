package ch.haemmian.orbit_app

import android.content.ComponentName
import android.content.Intent
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import android.service.notification.NotificationListenerService
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel

class MainActivity : FlutterActivity() {
    private val listener by lazy { ComponentName(this, OrbitMusicService::class.java) }

    /** "Notification access" for Orbit is on: the music link may run. */
    private fun musicAllowed(): Boolean {
        val on = Settings.Secure.getString(contentResolver, "enabled_notification_listeners") ?: return false
        return on.split(':').any { ComponentName.unflattenFromString(it) == listener }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // If Android stopped the music link (e.g. after an update), start it again.
        if (musicAllowed()) NotificationListenerService.requestRebind(listener)
    }

    override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
        super.configureFlutterEngine(flutterEngine)
        MethodChannel(flutterEngine.dartExecutor.binaryMessenger, "orbit/music").setMethodCallHandler { call, result ->
            when (call.method) {
                "isAllowed" -> result.success(musicAllowed())
                "openSettings" -> {
                    // Straight to Orbit's switch where Android has that page, else the list
                    val i = if (Build.VERSION.SDK_INT >= 30)
                        Intent(Settings.ACTION_NOTIFICATION_LISTENER_DETAIL_SETTINGS)
                            .putExtra(Settings.EXTRA_NOTIFICATION_LISTENER_COMPONENT_NAME, listener.flattenToString())
                    else Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)
                    try {
                        startActivity(i)
                    } catch (_: Exception) {
                        startActivity(Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS))
                    }
                    result.success(true)
                }
                "openAppInfo" -> {
                    startActivity(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, android.net.Uri.parse("package:$packageName")))
                    result.success(true)
                }
                else -> result.notImplemented()
            }
        }
    }
}
