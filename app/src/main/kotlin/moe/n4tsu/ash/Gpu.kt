package moe.n4tsu.ash

/** Settings for the driver HarmonyOS draws with, determined on Android's side. */
object Gpu {
    @JvmStatic private external fun supported(): Boolean
    @JvmStatic val maleoon by lazy {
        val node = java.io.File("/dev/hvgr0")
        node.canRead() && node.canWrite() && !java.io.File("/dev/mali0").exists() &&
            !java.io.File("/dev/kgsl-3d0").exists() && try {
                System.loadLibrary("malemony")
                supported()
            } catch (e: LinkageError) {
                android.util.Log.w("msh", "Malemony graphics library unavailable", e)
                false
            }
    }
    @JvmStatic fun prepare(root: java.io.File, pc: Boolean) {
        droidmony.GuestGraphics.select(root, pc, maleoon)
        if (maleoon) android.util.Log.i("msh", "Maleoon 920A experimental guest ICD selected")
    }
    @JvmStatic private external fun hint(): Int
    @JvmStatic fun environment(): Map<String, String> = if (maleoon) emptyMap() else try {
        droidmony.Graphics.environment(android.os.Build.SOC_MODEL, java.io.File("/dev/mali0").exists()) {
            System.loadLibrary("gpu"); val h = hint()
            if (h >= 0) android.util.Log.i("msh", "Adreno 740: Android's driver ${if (h == 1) "sets" else "does not set"} the hint for compressed pictures")
            h
        }
    } catch (e: Throwable) { android.util.Log.w("msh", "gpu", e); emptyMap() }
}
