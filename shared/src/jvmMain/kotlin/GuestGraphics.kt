package droidmony

import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.nio.file.StandardCopyOption

/** Only switch the managed launcher manifest. Never add a second ICD or touch
 * the firmware copies that Firmware.adjust put aside. */
object GuestGraphics {
    private const val folder = "vendor/lib64/passthrough"
    private fun manifest(name: String, version: String) =
        """{"file_format_version":"1.0","ICD":{"library_path":"/$folder/$name","api_version":"$version"}}""" + "\n"
    private val mesa = manifest("vulkan.msh.so", "1.3.231")
    private val maleoon = manifest("libmalevk.so", "1.0.0")

    @Throws(IOException::class)
    fun select(root: File, pc: Boolean, useMaleoon: Boolean) {
        val base = root.canonicalFile
        val code = if (pc) "210" else "200"
        val file = File(base, "vendor/etc/vulkan/icd.d/vulkan_driver_v$code.json")
        if (!useMaleoon && !file.exists()) return
        if (file.canonicalFile != file.absoluteFile || !file.isFile || file.length() > 4096)
            throw IOException("Missing or invalid Vulkan manifest for this container")
        val current = file.readText()
        if (!useMaleoon && current != maleoon) return
        if (current != mesa && current != maleoon) throw IOException("Unrecognized Vulkan manifest")
        val driver = File(base, "$folder/" + if (useMaleoon) "libmalevk.so" else "vulkan.msh.so")
        if (!driver.isFile || driver.length() == 0L || driver.canonicalFile != driver.absoluteFile)
            throw IOException("Missing Vulkan driver ${driver.name}")
        val next = if (useMaleoon) maleoon else mesa
        if (current == next) return
        val temp = File.createTempFile(".graphics-", ".tmp", file.parentFile)
        try {
            temp.writeText(next)
            Files.move(temp.toPath(), file.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING)
        } finally { temp.delete() }
    }
}
