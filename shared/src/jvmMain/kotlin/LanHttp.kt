package droidmony

import java.io.ByteArrayOutputStream
import java.io.EOFException
import java.io.IOException
import java.io.InputStream
import java.net.URLDecoder
import java.security.MessageDigest

/** HTTP/1.1 request framing and bounds for temporary LAN package upload. */
object LanHttp {
    const val MAX_HEADER_BYTES = 16 * 1024
    const val MAX_BODY_BYTES = 4L shl 30

    class HttpError(val status: Int, val reason: String) : IOException("$status $reason")

    sealed interface Route {
        data object Page : Route
        data class Upload(val fileName: String, val contentLength: Long) : Route
    }

    fun tokenMatches(expected: String, actual: String?): Boolean {
        if (expected.isEmpty() || actual.isNullOrEmpty()) return false
        return MessageDigest.isEqual(expected.toByteArray(Charsets.UTF_8), actual.toByteArray(Charsets.UTF_8))
    }

    fun sanitizeFileName(rawValue: String?): String {
        val raw = rawValue?.trim().orEmpty()
        if (raw.isEmpty() || raw.length > 512) throw HttpError(400, "Bad filename")
        val low = raw.lowercase()
        if ("/" in raw || "\\" in raw || "%2f" in low || "%5c" in low || "%2e%2e" in low || "%00" in low) {
            throw HttpError(400, "Invalid path")
        }
        val decoded = try { URLDecoder.decode(raw, "UTF-8").trim() } catch (_: IllegalArgumentException) {
            throw HttpError(400, "Bad encoding")
        }
        if (decoded.isEmpty() || decoded.toByteArray(Charsets.UTF_8).size > 180 || decoded == "." || decoded == ".." || ".." in decoded ||
            decoded.any { it.code < 0x20 || it.code == 0x7f || it == '/' || it == '\\' }
        ) throw HttpError(400, "Unsafe filename")
        val ok = listOf(".hap", ".hsp", ".app").any { decoded.endsWith(it, true) && decoded.length > it.length }
        if (!ok) throw HttpError(400, "Unsupported file type")
        return decoded
    }

    /** Reads request headers up to CRLFCRLF without consuming body bytes. */
    fun readHead(input: InputStream): String {
        val out = ByteArrayOutputStream(1024); var s = 0
        while (out.size() < MAX_HEADER_BYTES) {
            val b = input.read(); if (b < 0) throw EOFException("closed"); out.write(b)
            s = when {
                s == 0 && b == '\r'.code -> 1
                s == 1 && b == '\n'.code -> 2
                s == 2 && b == '\r'.code -> 3
                s == 3 && b == '\n'.code -> return out.toString("ISO-8859-1")
                b == '\r'.code -> 1
                else -> 0
            }
        }
        throw HttpError(431, "Headers too large")
    }

    fun parse(head: String, expectedToken: String): Route {
        val lines = head.split("\r\n").filter { it.isNotEmpty() }
        if (lines.isEmpty()) throw HttpError(400, "Empty request")
        val req = lines.first().split(' ')
        if (req.size != 3 || !req[2].startsWith("HTTP/1.")) throw HttpError(400, "Bad request line")
        val method = req[0]; val path = req[1].substringBefore('?'); val query = req[1].substringAfter('?', "")
        val headers = LinkedHashMap<String, MutableList<String>>()
        for (l in lines.drop(1)) {
            val i = l.indexOf(':'); if (i <= 0) throw HttpError(400, "Bad header")
            headers.getOrPut(l.substring(0, i).trim().lowercase()) { ArrayList() } += l.substring(i + 1).trim()
        }
        if (headers.containsKey("transfer-encoding")) throw HttpError(400, "Transfer-Encoding refused")
        val params = query.split('&').mapNotNull { p -> val i = p.indexOf('='); if (i <= 0) null else p.substring(0, i) to p.substring(i + 1) }.toMap()
        val supplied = headers["x-token"]?.singleOrNull() ?: params["token"]
        if (!tokenMatches(expectedToken, supplied)) throw HttpError(403, "Forbidden")
        return when {
            method == "GET" && path == "/" -> Route.Page
            method == "POST" && path == "/upload" -> {
                val cl = headers["content-length"] ?: throw HttpError(411, "Length required")
                if (cl.size != 1) throw HttpError(400, "Duplicate Content-Length")
                val len = cl[0].toLongOrNull() ?: throw HttpError(400, "Bad Content-Length")
                if (len <= 0L) throw HttpError(400, "Empty body")
                if (len > MAX_BODY_BYTES) throw HttpError(413, "Payload too large")
                Route.Upload(sanitizeFileName(params["name"]), len)
            }
            else -> throw HttpError(404, "Not found")
        }
    }
}
