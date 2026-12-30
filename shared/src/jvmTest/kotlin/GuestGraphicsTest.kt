package droidmony

import java.io.File
import java.io.IOException
import java.nio.file.Files
import kotlin.test.*

class GuestGraphicsTest {
    private val root = Files.createTempDirectory("malemony-icd").toFile().canonicalFile
    private val mesa = """{"file_format_version":"1.0","ICD":{"library_path":"/vendor/lib64/passthrough/vulkan.msh.so","api_version":"1.3.231"}}""" + "\n"
    private fun put(path: String, value: String) = File(root, path).apply { parentFile.mkdirs(); writeText(value) }
    private fun manifest(pc: Boolean) = "vendor/etc/vulkan/icd.d/vulkan_driver_v" + (if (pc) "210" else "200") + ".json"
    @AfterTest fun cleanup() { root.deleteRecursively() }

    @Test fun switchAndRestore() {
        put("vendor/lib64/passthrough/libmalevk.so", "bridge")
        put("vendor/lib64/passthrough/vulkan.msh.so", "mesa")
        for (pc in listOf(false, true)) {
            val file = put(manifest(pc), mesa)
            GuestGraphics.select(root, pc, false)
            assertEquals(mesa, file.readText())
            repeat(2) { GuestGraphics.select(root, pc, true) }
            assertTrue(file.readText().contains("/passthrough/libmalevk.so"))
            assertFalse(file.readText().contains("vulkan.msh.so"))
            GuestGraphics.select(root, pc, false)
            assertEquals(mesa, file.readText())
        }
    }

    @Test fun refuseUnmanagedOrMissingDriver() {
        val file = put(manifest(false), "vendor")
        assertFailsWith<IOException> { GuestGraphics.select(root, false, true) }
        assertEquals("vendor", file.readText())
        file.writeText(mesa)
        assertFailsWith<IOException> { GuestGraphics.select(root, false, true) }
        assertEquals(mesa, file.readText())
    }
}
