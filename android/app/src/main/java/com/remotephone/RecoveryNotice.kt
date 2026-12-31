package com.remotephone

import android.Manifest
import android.app.Activity
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import androidx.core.app.NotificationCompat

class BootReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        if (intent.action == Intent.ACTION_BOOT_COMPLETED) RecoveryNotice.show(context, boot = true)
    }
}

/** The user opens the consent activity directly. Never persist the projection result Intent. */
object RecoveryNotice {
    private const val CHANNEL = "recovery"
    private const val ID = 1002

    fun requestPermission(activity: Activity) {
        if (Build.VERSION.SDK_INT >= 33 &&
            activity.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) activity.requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 100)
    }

    fun cancel(context: Context) = context.getSystemService(NotificationManager::class.java).cancel(ID)

    fun show(context: Context, boot: Boolean = false) {
        val manager = context.getSystemService(NotificationManager::class.java)
        if (!Prefs.recovery(context) || !manager.areNotificationsEnabled() || ScreenCaptureService.isActive()) return
        if (Build.VERSION.SDK_INT >= 26) {
            manager.createNotificationChannel(NotificationChannel(
                CHANNEL, "Mirroring recovery", NotificationManager.IMPORTANCE_DEFAULT
            ))
        }
        val open = PendingIntent.getActivity(context, ID,
            Intent(context, MirrorStartActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)
        manager.notify(ID, NotificationCompat.Builder(context, CHANNEL)
            .setSmallIcon(R.drawable.ic_cast)
            .setContentTitle(if (boot) "Ready to mirror after restart" else "Mirroring was interrupted")
            .setContentText("Tap to review Android’s screen sharing request.")
            .setContentIntent(open)
            .setOnlyAlertOnce(true)
            .setAutoCancel(true)
            .build())
    }
}
