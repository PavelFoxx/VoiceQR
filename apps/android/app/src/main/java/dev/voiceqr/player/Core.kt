package dev.voiceqr.player

import android.graphics.Bitmap
import java.io.ByteArrayOutputStream
import java.io.OutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder

object Core {
    init {
        System.loadLibrary("voiceqr")
    }

    external fun scan(bitmap: Bitmap): ByteArray
    external fun scanCamera(bitmap: Bitmap, live: Boolean): ByteArray

    external fun info(data: ByteArray, fields: LongArray): ByteArray

    external fun pcm(data: ByteArray): ByteArray

    external fun join(parts: ByteArray): ByteArray
}

class HexFile(val extension: String, val data: ByteArray) {
    val name: String
        get() {
            val known = setOf("txt", "wav", "opus", "ogg", "mp3", "m4a", "jpeg", "png", "jpg",
                "avif", "webp", "mp4", "webm", "pdf", "vqr", "vqs")
            return "HexMatrix." + if (extension in known) extension else "bin"
        }

    companion object {
        fun parse(bytes: ByteArray): HexFile? {
            if (bytes.size < 8 || bytes.decodeToString(0, 4) !in setOf("HMX1", "HMX2")) return null
            return HexFile(bytes.decodeToString(4, 8).trimEnd('\u0000'), bytes.copyOfRange(8, bytes.size))
        }
    }
}

class Note(val data: ByteArray) {
    private val fields = LongArray(7)
    val title = Core.info(data, fields).decodeToString()
    val samples = fields[0].toInt()
    val rate = fields[1].toInt()
    val timestamp = fields[2] * 1000L
    val series = fields[3]
    val index = fields[4].toInt()
    val count = fields[5].toInt()
    val sampleRate = fields[6].toInt()
    val opus = sampleRate == 48000
    val codec = when {
        count != 0 -> "VQS"
        opus -> "Opus"
        data[4].toInt() == 2 -> "AMR-NB"
        else -> "Codec2"
    }
}

class Series {
    private val parts = sortedMapOf<Int, ByteArray>()
    private var id = 0L
    private var total = 0
    val received
        get() = parts.size

    val count
        get() = total

    fun clear() {
        id = 0
        total = 0
        parts.clear()
    }

    fun accept(note: Note): Note? {
        if (note.count == 0) {
            clear()
            return note
        }
        if (id != 0L && (id != note.series || note.count != total))
            throw IllegalArgumentException("-11")
        total = note.count
        id = note.series
        parts[note.index] = note.data
        if (parts.size != total) return null
        return try {
            val stream = ByteArrayOutputStream()
            parts.values.forEach { stream.write(it) }
            Note(Core.join(stream.toByteArray()))
        } finally {
            clear()
        }
    }
}

fun writeWave(out: OutputStream, pcm: ByteArray, sampleRate: Int = 8000) {
    val header = ByteBuffer.allocate(44).order(ByteOrder.LITTLE_ENDIAN)
    header
        .put("RIFF".toByteArray())
        .putInt(pcm.size + 36)
        .put("WAVEfmt ".toByteArray())
        .putInt(16)
        .putShort(1)
        .putShort(1)
        .putInt(sampleRate)
        .putInt(sampleRate * 2)
        .putShort(2)
        .putShort(16)
        .put("data".toByteArray())
        .putInt(pcm.size)
    out.write(header.array())
    out.write(pcm)
}
