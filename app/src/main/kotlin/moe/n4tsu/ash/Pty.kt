package moe.n4tsu.ash

import android.os.ParcelFileDescriptor
import droidmony.Term
import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.asSharedFlow
import java.io.IOException

/** A shell in HarmonyOS on a terminal line of its own (native/pty.cc). It lives as long as the page's process or until it is closed; the page can be left and entered again. */
class Session(command: List<String>, environment: Map<String, String>, cols: Int, rows: Int) {
    val term = Term(cols, rows) { write(it) }
    private val pid = IntArray(1); private val file: ParcelFileDescriptor; private val out: java.io.FileOutputStream
    @Volatile var alive = true; private set

    // A page can rejoin the session. Each redraw reads the whole terminal, so only the latest notice matters.
    private val updates = MutableSharedFlow<Unit>(replay = 1, onBufferOverflow = BufferOverflow.DROP_OLDEST)
    val changes = updates.asSharedFlow()
    private fun changed() { updates.tryEmit(Unit) }

    init {
        val fd = open(command.toTypedArray(), environment.map { "${it.key}=${it.value}" }.toTypedArray(), cols, rows, pid); if (fd < 0) throw IOException("pty: error ${-fd}")
        file = ParcelFileDescriptor.adoptFd(fd); out = java.io.FileOutputStream(file.fileDescriptor)
        Thread({ val b = ByteArray(16384); val i = java.io.FileInputStream(file.fileDescriptor); try { while (true) { val n = i.read(b); if (n <= 0) break; synchronized(term) { term.feed(b, n) }; changed() } } catch (e: IOException) { }; alive = false; reap(pid[0]); try { file.close() } catch (e: IOException) { }; changed() }, "pty").start()
    }
    private val writer = java.util.concurrent.Executors.newSingleThreadExecutor { Thread(it, "pty-out").apply { isDaemon = true } }
    fun write(s: String) { if (alive) writer.execute { try { out.write(s.toByteArray()) } catch (e: IOException) { } } }
    fun resize(c: Int, r: Int) { if (c < 2 || r < 2) return; synchronized(term) { if (term.cols == c && term.rows == r) return; term.resize(c, r) }; if (alive) size(file.fd, c, r); changed() }
    fun close() { if (alive) hang(pid[0]); writer.shutdown() }

    companion object {
        init { System.loadLibrary("pty") }
        @JvmStatic private external fun open(command: Array<String>, environment: Array<String>, cols: Int, rows: Int, pid: IntArray): Int
        @JvmStatic private external fun size(fd: Int, cols: Int, rows: Int)
        @JvmStatic private external fun reap(pid: Int)
        @JvmStatic private external fun hang(pid: Int)
    }
}
