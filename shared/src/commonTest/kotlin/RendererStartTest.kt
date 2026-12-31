package droidmony

import kotlin.test.*

class RendererStartTest {
    @Test fun duplicatesAndRestarts() {
        val entry = "render_service entered guest runtime\n"
        val crash = "render_service SIGSEGV code=1 null-page=1\n"
        assertFalse(repeatedRendererFault(entry + crash + crash))
        assertFalse(repeatedRendererFault(crash + entry + crash))
        assertTrue(repeatedRendererFault(entry + crash + crash + entry + crash))
        assertEquals(Stage.DISPLAY, Stage.of(listOf("render_service"), false, true))
        assertEquals(Stage.READY, Stage.of(listOf("render_service"), true, true))
    }
}
