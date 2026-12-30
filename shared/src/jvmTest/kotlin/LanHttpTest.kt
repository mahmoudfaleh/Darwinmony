package droidmony

import java.io.ByteArrayInputStream
import kotlin.test.*

class LanHttpTest {
    private val tok = "0123456789abcdef0123456789abcdef"

    @Test fun validPageAndLargeUpload() {
        val get = "GET /?token=$tok HTTP/1.1\r\nHost: 192.168.1.5:9000\r\n\r\n"
        assertEquals(LanHttp.Route.Page, LanHttp.parse(get, tok))

        val body = "PAYLOAD".toByteArray()
        val raw = ("POST /upload?name=My%20Game_1.0.hap HTTP/1.1\r\nHost: localhost\r\nX-Token: $tok\r\nContent-Length: 3000000000\r\n\r\n").toByteArray() + body
        val inp = ByteArrayInputStream(raw)
        val head = LanHttp.readHead(inp)
        val route = LanHttp.parse(head, tok) as LanHttp.Route.Upload
        assertEquals("My Game_1.0.hap", route.fileName)
        assertEquals(3_000_000_000L, route.contentLength)
        assertContentEquals(body, inp.readBytes())
    }

    @Test fun securityBoundaries() {
        // Bad or missing token -> 403
        assertEquals(403, assertFailsWith<LanHttp.HttpError> {
            LanHttp.parse("GET /?token=wrong HTTP/1.1\r\n\r\n", tok)
        }.status)
        assertFalse(LanHttp.tokenMatches(tok, ""))
        assertFalse(LanHttp.tokenMatches("", tok))

        // Transfer-Encoding rejected -> 400
        assertEquals(400, assertFailsWith<LanHttp.HttpError> {
            LanHttp.parse("POST /upload?name=a.hap HTTP/1.1\r\nX-Token: $tok\r\nTransfer-Encoding: chunked\r\nContent-Length: 10\r\n\r\n", tok)
        }.status)

        // Content-Length bounds -> 411 / 400 / 413
        assertEquals(411, assertFailsWith<LanHttp.HttpError> {
            LanHttp.parse("POST /upload?name=a.hap HTTP/1.1\r\nX-Token: $tok\r\n\r\n", tok)
        }.status)
        assertEquals(400, assertFailsWith<LanHttp.HttpError> {
            LanHttp.parse("POST /upload?name=a.hap HTTP/1.1\r\nX-Token: $tok\r\nContent-Length: 10\r\nContent-Length: 10\r\n\r\n", tok)
        }.status)
        assertEquals(400, assertFailsWith<LanHttp.HttpError> {
            LanHttp.parse("POST /upload?name=a.hap HTTP/1.1\r\nX-Token: $tok\r\nContent-Length: 0\r\n\r\n", tok)
        }.status)
        assertEquals(413, assertFailsWith<LanHttp.HttpError> {
            LanHttp.parse("POST /upload?name=a.hap HTTP/1.1\r\nX-Token: $tok\r\nContent-Length: 5000000000\r\n\r\n", tok)
        }.status)

        // Oversized header -> 431
        val huge = ByteArray(LanHttp.MAX_HEADER_BYTES + 128) { 'A'.code.toByte() }
        assertEquals(431, assertFailsWith<LanHttp.HttpError> {
            LanHttp.readHead(ByteArrayInputStream(huge))
        }.status)
    }

    @Test fun filenameSanitization() {
        for (ok in listOf("demo.hap", "feature.HSP", "bundle-v2.app")) {
            assertEquals(ok, LanHttp.sanitizeFileName(ok))
        }
        val longCjk = "測".repeat(65) + ".hap" // 199 UTF-8 bytes > 180
        for (bad in listOf("", ".hap", "../a.hap", "%2e%2e%2fa.hap", "dir/a.hap", "dir%2fa.hap", "a%5cb.hap", "a..b.hap", "evil.apk", "a%00.hap", "bad\nname.hap", longCjk)) {
            assertEquals(400, assertFailsWith<LanHttp.HttpError>("should reject: $bad") {
                LanHttp.sanitizeFileName(bad)
            }.status)
        }
    }
}
