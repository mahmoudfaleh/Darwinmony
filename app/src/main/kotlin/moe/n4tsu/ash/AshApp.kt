package moe.n4tsu.ash

import android.app.Application
import android.content.Context
import rikka.shizuku.ShizukuProvider

/** Initializes multi-process Shizuku support across the default process (Main/Net) and :home (UI). */
class AshApp : Application() {
    override fun attachBaseContext(base: Context) {
        super.attachBaseContext(base)
        // Must run before ShizukuProvider.onCreate() so non-primary processes request the binder properly.
        ShizukuProvider.enableMultiProcessSupport(getProcessName() == base.packageName)
    }

    override fun onCreate() {
        super.onCreate()
        ShizukuBridge.init(this, getProcessName() == packageName)
    }
}
