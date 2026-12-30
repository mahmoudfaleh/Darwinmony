package droidmony

/** Platform-independent parsing, validation, and formatting for host Wi-Fi scan results and credentials. */
object WifiScan {
    const val PLACEHOLDER_PSK = "msh-no-password"
    const val MAX_APS = 64

    data class Ap(val ssid: String, val bssid: String, val freq: Int, val rssi: Int, val sec: Int, val std: Int)

    fun cleanSsid(raw: String): String {
        if (raw.isEmpty()) return ""
        val sanitized = buildString(raw.length) {
            for (ch in raw) append(if (ch == '\r' || ch == '\n' || ch == '\t') ' ' else ch)
        }
        if (sanitized.isEmpty()) return ""
        val out = StringBuilder()
        var bytes = 0
        var i = 0
        while (i < sanitized.length) {
            val ch = sanitized[i]
            val next = if (ch.isHighSurrogate() && i + 1 < sanitized.length && sanitized[i + 1].isLowSurrogate()) {
                sanitized.substring(i, i + 2)
            } else {
                ch.toString()
            }
            val add = next.encodeToByteArray().size
            if (bytes + add > 32) break
            out.append(next)
            bytes += add
            i += next.length
        }
        return out.toString()
    }

    fun validBssid(bssid: String): Boolean {
        val norm = bssid.trim().lowercase()
        val parts = norm.split(':')
        if (parts.size != 6) return false
        if (norm == "00:00:00:00:00:00") return false
        return parts.all { p -> p.length == 2 && p.all { it in '0'..'9' || it in 'a'..'f' } }
    }

    /** Synthesizes a deterministic locally-administered unicast BSSID when an OEM masks MAC bytes with '*'. */
    fun syntheticBssid(ssid: String, freq: Int): String {
        var h = 0x811c9dc5.toInt()
        for (b in "$ssid|$freq".encodeToByteArray()) {
            h = (h xor (b.toInt() and 0xff)) * 0x01000193
        }
        val b3 = (h ushr 16) and 0xff
        val b4 = (h ushr 8) and 0xff
        val b5 = h and 0xff
        val hex = "0123456789abcdef"
        fun byteHex(v: Int) = "${hex[(v ushr 4) and 0xf]}${hex[v and 0xf]}"
        return "02:6d:73:${byteHex(b3)}:${byteHex(b4)}:${byteHex(b5)}"
    }

    /** True for synthetic or placeholder MACs that must not be passed as a target BSSID lock when connecting. */
    fun isSyntheticBssid(bssid: String): Boolean {
        val norm = bssid.trim().lowercase()
        return norm == "02:00:00:00:00:00" || norm.startsWith("02:6d:73:")
    }

    fun inferStd(freq: Int): Int = when {
        freq >= 5945 -> 6
        freq >= 5000 -> 5
        freq > 0 -> 4
        else -> 0
    }

    fun secFromFlags(flags: String): Int {
        val u = flags.uppercase()
        return when {
            "SAE" in u -> 4
            "OWE" in u -> 6
            "EAP" in u -> 3
            "PSK" in u || "WPA" in u || "RSN" in u -> 2
            "WEP" in u -> 1
            else -> 0
        }
    }

    fun cmdSecArg(sec: Int): String = when (sec) {
        0 -> "open"
        6 -> "owe"
        4 -> "wpa3"
        1 -> "wep"
        else -> "wpa2"
    }

    fun isPlaceholderSecret(s: String): Boolean = s == PLACEHOLDER_PSK

    fun isRawHexPsk(s: String): Boolean =
        s.length == 64 && s.all { it in '0'..'9' || it in 'a'..'f' || it in 'A'..'F' }

    fun validSecret(sec: Int, pass: String): Boolean = when (sec) {
        0, 6 -> true
        1 -> !isPlaceholderSecret(pass) && pass.isNotEmpty() && pass.length <= 64
        4 -> !isPlaceholderSecret(pass) && pass.encodeToByteArray().size in 1..63
        2 -> !isPlaceholderSecret(pass) && (isRawHexPsk(pass) || pass.encodeToByteArray().size in 8..63)
        else -> false
    }

    fun formatScan(aps: List<Ap>, max: Int = MAX_APS): String {
        val seen = HashSet<String>()
        val kept = ArrayList<Ap>(aps.size)
        for (ap in aps) {
            val bssid = ap.bssid.trim().lowercase()
            if (!validBssid(bssid) || ap.freq <= 0) continue
            val ssid = cleanSsid(ap.ssid)
            if (ssid.isEmpty()) continue
            val rssi = if (ap.rssi >= 0 || ap.rssi < -120) -60 else ap.rssi
            val std = if (ap.std > 0) ap.std else inferStd(ap.freq)
            kept += Ap(ssid, bssid, ap.freq, rssi, ap.sec, std)
        }
        kept.sortByDescending { it.rssi }
        val sb = StringBuilder()
        var n = 0
        for (ap in kept) {
            if (!seen.add(ap.bssid)) continue
            sb.append(ap.bssid).append('\t')
                .append(ap.freq).append('\t')
                .append(ap.rssi).append('\t')
                .append(ap.sec).append('\t')
                .append(ap.std).append('\t')
                .append(ap.ssid).append('\n')
            if (++n >= max) break
        }
        return sb.toString()
    }

    fun parseCmdScanResults(output: String): List<Ap> {
        val out = ArrayList<Ap>()
        // Android 12+ / MIMO drivers append per-chain antenna RSSI directly to the RSSI column (e.g. "-87(0:-92/1:-89)").
        val headRegex = Regex("""^([0-9a-fA-F*:]{17})\s+(\d+)\s+(-?\d+)\S*\s+(\S+)\s+(.*)$""")
        for (raw in output.lineSequence()) {
            val line = raw.trimEnd('\r').trim()
            if (line.isEmpty() || line.startsWith("BSSID")) continue
            val m = headRegex.matchEntire(line) ?: continue
            val rawBssid = m.groupValues[1].lowercase()
            val freq = m.groupValues[2].toIntOrNull() ?: continue
            val rssi = m.groupValues[3].toIntOrNull() ?: continue
            val rest = m.groupValues[5].trim()
            if (rest.isEmpty()) continue
            // Strip contiguous trailing [FLAG] capability groups so '[' inside SSIDs (e.g. "My [5G] Home") stays intact.
            var end = rest.length
            var foundFlags = false
            while (end > 0 && rest[end - 1] == ']') {
                val open = rest.lastIndexOf('[', end - 1)
                if (open < 0) break
                val group = rest.substring(open + 1, end - 1)
                if ('[' in group) break
                if (open > 0 && rest[open - 1] != ']' && !rest[open - 1].isWhitespace()) break
                end = open
                foundFlags = true
            }
            val flags = if (foundFlags) rest.substring(end).trim() else ""
            val ssid = (if (foundFlags) rest.substring(0, end) else rest).trim()
            if (ssid.isEmpty()) continue
            val bssid = when {
                validBssid(rawBssid) -> rawBssid
                '*' in rawBssid -> syntheticBssid(ssid, freq)
                else -> continue
            }
            out += Ap(ssid, bssid, freq, rssi, secFromFlags(flags), inferStd(freq))
        }
        return out
    }

    private fun parseWifiStandard(raw: String?): Int? {
        val v = raw?.trim()?.lowercase() ?: return null
        return when {
            v == "11be" || v == "wifi 7" -> 8
            v == "11ax" || v == "wifi 6" -> 6
            v == "11ac" -> 5
            v == "11n" -> 4
            v == "legacy" || v == "11a" || v == "11b" || v == "11g" -> 1
            else -> v.toIntOrNull()?.takeIf { it in 1..8 }
        }
    }

    /** Parses `cmd wifi status` output into /dev/msh/wifi key=value lines, or "" if disconnected. */
    fun parseCmdStatus(output: String): String {
        if (output.isEmpty() || "Wifi is disabled" in output) return ""
        val ssidMatch = Regex("""Wifi is connected to\s+"([^"]+)"""").find(output)
            ?: Regex("""\bSSID:\s*"([^"]+)"""").find(output)
            ?: return ""
        val ssid = cleanSsid(ssidMatch.groupValues[1])
        if (ssid.isEmpty() || ssid.equals("<unknown ssid>", ignoreCase = true)) return ""
        val rawBssid = Regex("""\bBSSID:\s*([0-9a-fA-F*:]{17})""").find(output)?.groupValues?.get(1)?.lowercase() ?: ""
        val bssid = if (validBssid(rawBssid)) rawBssid else "02:00:00:00:00:00"
        val rssiRaw = Regex("""\bRSSI:\s*(-?\d+)""").find(output)?.groupValues?.get(1)?.toIntOrNull() ?: -60
        val rssi = if (rssiRaw >= 0 || rssiRaw < -120) -60 else rssiRaw
        val freq = Regex("""\bFrequency:\s*(\d+)""").find(output)?.groupValues?.get(1)?.toIntOrNull()?.takeIf { it > 0 } ?: 5180
        val speed = Regex("""\bLink speed:\s*(\d+)""").find(output)?.groupValues?.get(1)?.toIntOrNull()?.takeIf { it > 0 } ?: 100
        val sec = Regex("""\b(?:Current security type|Security type):\s*(\d+)""").find(output)?.groupValues?.get(1)?.toIntOrNull() ?: 2
        val stdToken = Regex("""\bWi-Fi standard:\s*([^\s,]+)""").find(output)?.groupValues?.get(1)
        val std = parseWifiStandard(stdToken) ?: inferStd(freq)
        return "ssid=$ssid\nbssid=$bssid\nrssi=$rssi\nfreq=$freq\nspeed=$speed\nsecurity=$sec\nstandard=$std\n"
    }
}
