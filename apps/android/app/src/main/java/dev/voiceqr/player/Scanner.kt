package dev.voiceqr.player

import android.app.Service
import android.content.*
import android.graphics.*
import android.net.Uri
import android.os.*
import androidx.camera.core.ImageProxy
import java.nio.ByteBuffer
import kotlin.math.*
import kotlinx.coroutines.*
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

/** A malformed third-party picture should never take the player down with the C detector. */
class ScanService : Service() {
    private val worker = HandlerThread("jab").apply { start() }
    private val incoming =
        Messenger(
            Handler(worker.looper) { request ->
                val response = Message.obtain(null, request.what)
                try {
                    @Suppress("DEPRECATION")
                    val bitmap = requireNotNull(request.data.getParcelable<Bitmap>("bitmap"))
                    val bytes =
                        try {
                            Core.scan(bitmap)
                        } finally {
                            bitmap.recycle()
                        }
                    response.data = Bundle().apply { putByteArray("bytes", bytes) }
                } catch (e: Exception) {
                    response.arg1 = e.message?.toIntOrNull() ?: -5
                }
                runCatching { request.replyTo.send(response) }
                true
            }
        )

    override fun onBind(intent: Intent): IBinder = incoming.binder

    override fun onDestroy() {
        worker.quitSafely()
        super.onDestroy()
    }
}

class ScanClient(private val context: Context) : ServiceConnection {
    private var ready = CompletableDeferred<Messenger>()
    private var pending: CompletableDeferred<ByteArray>? = null
    private val lock = Mutex()
    private var serial = 0
    private var bound = false
    private val response =
        Messenger(
            Handler(Looper.getMainLooper()) { msg ->
                if (msg.what == serial) {
                    val bytes = msg.data.getByteArray("bytes")
                    if (bytes != null) pending?.complete(bytes)
                    else
                        pending?.completeExceptionally(
                            IllegalArgumentException(msg.arg1.toString())
                        )
                }
                true
            }
        )

    override fun onServiceConnected(name: ComponentName, binder: IBinder) {
        ready.complete(Messenger(binder))
    }

    override fun onServiceDisconnected(name: ComponentName) {
        pending?.completeExceptionally(IllegalArgumentException("-5"))
        ready = CompletableDeferred()
    }

    suspend fun scan(bitmap: Bitmap): ByteArray =
        withContext(Dispatchers.Main.immediate) {
            lock.withLock {
                withTimeout(20000) {
                    if (!bound)
                        bound =
                            context.bindService(
                                Intent(context, ScanService::class.java),
                                this@ScanClient,
                                Context.BIND_AUTO_CREATE,
                            )
                    check(bound)
                    val remote = ready.await()
                    val job = CompletableDeferred<ByteArray>()
                    pending = job
                    try {
                        val request =
                            Message.obtain(null, ++serial).apply {
                                replyTo = response
                                data = Bundle().apply { putParcelable("bitmap", bitmap) }
                            }
                        withContext(Dispatchers.IO) { remote.send(request) }
                        job.await()
                    } finally {
                        pending = null
                    }
                }
            }
        }

    fun close() {
        if (bound) {
            context.unbindService(this)
            bound = false
        }
    }
}

fun readPicture(resolver: ContentResolver, uri: Uri): Bitmap {
    val opts = BitmapFactory.Options().apply { inJustDecodeBounds = true }
    resolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, opts) }
    if (opts.outWidth <= 0 || opts.outHeight <= 0) throw IllegalArgumentException("-6")
    if (opts.outWidth > 32000 || opts.outHeight > 32000) throw IllegalArgumentException("-1")
    opts.inJustDecodeBounds = false
    opts.inPreferredConfig = Bitmap.Config.ARGB_8888
    while (max(opts.outWidth, opts.outHeight) / opts.inSampleSize.coerceAtLeast(1) > 2600) {
        opts.inSampleSize = opts.inSampleSize.coerceAtLeast(1) * 2
    }
    val raw =
        resolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, opts) }
            ?: throw IllegalArgumentException("-6")
    if (raw.config == Bitmap.Config.ARGB_8888) return raw
    return raw.copy(Bitmap.Config.ARGB_8888, false).also { raw.recycle() }
}

// CameraX RGBA_8888 plane 0. Only copy actual pixels, even for padded last rows.
fun rgbaFrame(frame: ImageProxy): Bitmap {
    val plane = frame.planes[0]
    val w = frame.width
    val h = frame.height
    val b = plane.buffer.duplicate()
    val base = b.position()
    val copy = ByteBuffer.allocateDirect(w * h * 4)
    require(plane.pixelStride >= 4)
    for (y in 0 until h) {
        val offset = base + y * plane.rowStride
        if (plane.pixelStride == 4) {
            b.limit(offset + w * 4).position(offset)
            copy.put(b)
        } else
            for (x in 0 until w) {
                val pixel = offset + x * plane.pixelStride
                repeat(4) { copy.put(b.get(pixel + it)) }
            }
    }
    val bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
    bmp.copyPixelsFromBuffer(copy.apply { rewind() })
    val side = min(w, h)
    val rotation = Matrix().apply { postRotate(frame.imageInfo.rotationDegrees.toFloat()) }
    val square =
        Bitmap.createBitmap(bmp, (w - side) / 2, (h - side) / 2, side, side, rotation, false)
    if (bmp !== square) bmp.recycle()
    return square
}
