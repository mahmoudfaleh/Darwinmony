package moe.n4tsu.ash

import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.setValue
import moe.shizuku.api.BinderContainer
import rikka.shizuku.Shizuku
import rikka.shizuku.ShizukuProvider
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

/** Optional multi-process Shizuku bridge backed by RikkaApps/Shizuku-API. */
object ShizukuBridge {
    const val SHIZUKU_PKG = "moe.shizuku.privileged.api"
    const val SHIZUKU_URL = "https://github.com/HSSkyBoy/Shizuku"
    private const val EXTRA_BINDER = "moe.shizuku.privileged.api.intent.extra.BINDER"
    private const val REQ_CODE = 0x5348

    enum class Status { NOT_INSTALLED, NOT_RUNNING, NEEDS_PERMISSION, READY }

    @Volatile private var app: Context? = null
    @Volatile private var primary = false
    @Volatile private var initialized = false
    @Volatile private var receiverRegistered = false
    @Volatile private var service: IPrivilegedService? = null
    @Volatile private var binding: CountDownLatch? = null
    private val lock = Any()
    private val syncLock = Any()
    private val mainHandler = Handler(Looper.getMainLooper())

    /** Incremented whenever binder or permission state changes so Compose pages recompose. */
    var version by mutableIntStateOf(0)
        private set

    private val receivedListener = Shizuku.OnBinderReceivedListener { bump() }
    private val deadListener = Shizuku.OnBinderDeadListener {
        synchronized(lock) { service = null }
        bump()
    }
    private val permListener = Shizuku.OnRequestPermissionResultListener { code, _ ->
        if (code == REQ_CODE) bump()
    }

    private val conn = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName?, binder: IBinder?) {
            val svc = if (binder != null && binder.pingBinder()) IPrivilegedService.Stub.asInterface(binder) else null
            synchronized(lock) {
                service = svc
                binding?.countDown()
                binding = null
            }
            android.util.Log.i("msh", "shizuku user service connected: ${svc != null}")
        }

        override fun onServiceDisconnected(name: ComponentName?) {
            synchronized(lock) {
                service = null
                binding?.countDown()
                binding = null
            }
            android.util.Log.i("msh", "shizuku user service disconnected")
        }
    }

    private fun bump() {
        val inc = Runnable { try { version++ } catch (_: Throwable) { } }
        if (Looper.myLooper() == Looper.getMainLooper()) inc.run() else mainHandler.post(inc)
    }

    @JvmStatic fun init(context: Context, isPrimary: Boolean) {
        if (initialized) return
        val appCtx = context.applicationContext ?: context
        synchronized(lock) {
            if (initialized) return
            initialized = true
            app = appCtx
            primary = isPrimary
            try {
                Shizuku.addBinderReceivedListenerSticky(receivedListener)
                Shizuku.addBinderDeadListener(deadListener)
                Shizuku.addRequestPermissionResultListener(permListener)
            } catch (e: Throwable) {
                android.util.Log.w("msh", "shizuku init: $e")
            }
        }
        if (!isPrimary) syncBinder(appCtx)
    }

    /**
     * Pulls the Shizuku binder into non-provider processes (such as :home) without gating on PackageManager
     * visibility (so Hide My Applist, Sui, and OEM app-list restrictions cannot block binder delivery) and
     * registers ShizukuProvider's broadcast receiver at most once to avoid receiver leaks.
     */
    @JvmStatic fun syncBinder(context: Context) {
        if (primary || Shizuku.pingBinder()) return
        val appCtx = context.applicationContext ?: context
        synchronized(syncLock) {
            if (Shizuku.pingBinder()) return
            try {
                if (!receiverRegistered) {
                    ShizukuProvider.requestBinderForNonProviderProcess(appCtx)
                    receiverRegistered = true
                    if (Shizuku.pingBinder()) bump()
                } else {
                    pullBinder(appCtx)
                }
            } catch (e: Throwable) {
                android.util.Log.w("msh", "shizuku syncBinder: $e")
            }
        }
    }

    @Suppress("DEPRECATION", "RestrictedApi")
    private fun pullBinder(context: Context) {
        val uri = Uri.parse("content://${context.packageName}.shizuku")
        val reply = try {
            context.contentResolver.call(uri, ShizukuProvider.METHOD_GET_BINDER, null, Bundle())
        } catch (_: Throwable) {
            null
        } ?: return
        reply.classLoader = BinderContainer::class.java.classLoader
        val container = if (Build.VERSION.SDK_INT >= 33) {
            reply.getParcelable(EXTRA_BINDER, BinderContainer::class.java)
        } else {
            reply.getParcelable(EXTRA_BINDER)
        }
        val binder = container?.binder ?: return
        if (binder.pingBinder()) {
            Shizuku.onBinderReceived(binder, context.packageName)
            bump()
        }
    }

    @JvmStatic fun isInstalled(context: Context): Boolean {
        val pm = context.packageManager
        try { if (pm.getPackageInfo(SHIZUKU_PKG, 0) != null) return true } catch (_: Throwable) { }
        try { if (pm.getApplicationInfo(SHIZUKU_PKG, 0) != null) return true } catch (_: Throwable) { }
        try { if (pm.getPermissionInfo(ShizukuProvider.PERMISSION, 0) != null) return true } catch (_: Throwable) { }
        return false
    }

    @JvmStatic fun peekStatus(context: Context): Status = try {
        if (Shizuku.pingBinder() && !Shizuku.isPreV11()) {
            if (Shizuku.checkSelfPermission() == PackageManager.PERMISSION_GRANTED) Status.READY else Status.NEEDS_PERMISSION
        } else if (isInstalled(context)) {
            Status.NOT_RUNNING
        } else {
            Status.NOT_INSTALLED
        }
    } catch (e: Throwable) {
        android.util.Log.w("msh", "shizuku status: $e")
        if (isInstalled(context)) Status.NOT_RUNNING else Status.NOT_INSTALLED
    }

    @JvmStatic fun status(context: Context): Status {
        if (!Shizuku.pingBinder()) syncBinder(context)
        return peekStatus(context)
    }

    @JvmStatic fun isReady(): Boolean = try {
        val ctx = app
        if (!primary && ctx != null && !Shizuku.pingBinder()) syncBinder(ctx)
        Shizuku.pingBinder() && !Shizuku.isPreV11() && Shizuku.checkSelfPermission() == PackageManager.PERMISSION_GRANTED
    } catch (_: Throwable) {
        false
    }

    @JvmStatic fun requestPermission() {
        try {
            if (Shizuku.pingBinder() && !Shizuku.isPreV11() && Shizuku.checkSelfPermission() != PackageManager.PERMISSION_GRANTED) {
                Shizuku.requestPermission(REQ_CODE)
            }
        } catch (e: Throwable) {
            android.util.Log.w("msh", "shizuku requestPermission: $e")
        }
    }

    @JvmStatic fun openShizuku(context: Context) {
        val launch = try { context.packageManager.getLaunchIntentForPackage(SHIZUKU_PKG) } catch (_: Throwable) { null }
        val intent = launch ?: Intent(Intent.ACTION_VIEW, Uri.parse(SHIZUKU_URL))
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        try { context.startActivity(intent) } catch (e: Throwable) { android.util.Log.w("msh", "openShizuku: $e") }
    }

    fun ensureService(): IPrivilegedService? {
        if (!isReady()) return null
        val ctx = app ?: return null
        val latch: CountDownLatch
        synchronized(lock) {
            val cur = service
            if (cur != null && cur.asBinder().pingBinder()) return cur
            service = null
            val existing = binding
            if (existing != null) {
                latch = existing
            } else {
                latch = CountDownLatch(1)
                binding = latch
                val vc = try { ctx.packageManager.getPackageInfo(ctx.packageName, 0).longVersionCode.toInt() } catch (_: Throwable) { 1 }
                val args = Shizuku.UserServiceArgs(ComponentName(ctx.packageName, PrivilegedService::class.java.name))
                    .daemon(false)
                    .processNameSuffix("shizuku")
                    .debuggable(false)
                    .version(vc)
                try {
                    Shizuku.bindUserService(args, conn)
                } catch (e: Throwable) {
                    binding = null
                    android.util.Log.w("msh", "shizuku bindUserService: $e")
                    return null
                }
            }
        }
        val ok = try { latch.await(6, TimeUnit.SECONDS) } catch (_: InterruptedException) { false }
        synchronized(lock) {
            if (!ok && service == null && binding === latch) {
                binding = null
                android.util.Log.w("msh", "shizuku user service bind timeout")
            }
            return service
        }
    }

    fun <T> withService(block: (IPrivilegedService) -> T): T? {
        val svc = ensureService() ?: return null
        return try {
            block(svc)
        } catch (e: Throwable) {
            android.util.Log.w("msh", "shizuku service call: $e")
            synchronized(lock) { service = null }
            null
        }
    }

    @JvmStatic fun unbind() {
        val ctx = app ?: return
        synchronized(lock) {
            if (service == null && binding == null) return
            service = null
            binding?.countDown()
            binding = null
        }
        try {
            if (Shizuku.pingBinder()) {
                val args = Shizuku.UserServiceArgs(ComponentName(ctx.packageName, PrivilegedService::class.java.name))
                    .processNameSuffix("shizuku")
                Shizuku.unbindUserService(args, conn, true)
            }
        } catch (_: Throwable) { }
    }
}
