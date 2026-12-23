package dev.voiceqr.player

import android.app.Application
import android.content.Context
import android.graphics.Bitmap
import android.media.*
import android.net.Uri
import androidx.compose.runtime.*
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.security.MessageDigest
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.math.*
import kotlinx.coroutines.*

enum class Page {
    SCAN,
    PLAY,
    HISTORY,
    FILE,
}

data class Saved(
    val file: File, val title: String, val stamp: Long, val samples: Int,
    val sampleRate: Int, val codec: String,
)

class VoiceModel(private val app: Application) : AndroidViewModel(app) {
    private val prefs = app.getSharedPreferences("preferences", Context.MODE_PRIVATE)
    var english by mutableStateOf(prefs.getBoolean("english", false))
    var theme by mutableIntStateOf(prefs.getInt("theme", 0))
    var autoplay by mutableStateOf(prefs.getBoolean("play", false))
    var page by mutableStateOf(Page.SCAN)
    var status by mutableIntStateOf(0)
    var busy by mutableStateOf(false)
    var history by mutableStateOf(listOf<Saved>())
    var note by mutableStateOf<Note?>(null)
    var attachment by mutableStateOf<HexFile?>(null)
    var peaks by mutableStateOf(emptyList<Float>())
    var position by mutableIntStateOf(0)
    var playing by mutableStateOf(false)
    var repeat by mutableStateOf(false)
    var speed by mutableFloatStateOf(1f)
    var pieces by mutableStateOf("")
    var saved by mutableStateOf(false)
    private val audioManager = app.getSystemService(AudioManager::class.java)
    private val attrs =
        AudioAttributes.Builder()
            .setUsage(AudioAttributes.USAGE_MEDIA)
            .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
            .build()
    private val focus =
        AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setAudioAttributes(attrs)
            .setOnAudioFocusChangeListener { if (it < 0) pause() }
            .build()
    private var pcm = ByteArray(0)
    private var track: AudioTrack? = null
    private var ticker: Job? = null
    private val storage = File(app.filesDir, "notes")
    private val scanner = ScanClient(app)
    private val series = Series()
    private val cameraBusy = AtomicBoolean(false)
    private var generation = 0

    fun t(ru: String, en: String) = if (english) en else ru

    fun preferences() {
        prefs
            .edit()
            .putBoolean("english", english)
            .putInt("theme", theme)
            .putBoolean("play", autoplay)
            .apply()
    }

    fun message(code: Int = status): String =
        when (code) {
            -1 -> t("Изображение слишком большое", "Image is too large")
            -3 -> t("Код слишком мал. Поднесите ближе", "Code is too small. Move closer")
            -4 -> t("Наведите резкость, держите телефон ровно", "Focus and hold the phone steady")
            -5 ->
                t(
                    "Код не распознан. Покажите все четыре угла",
                    "Code not recognized. Include all four corners",
                )
            -6 -> t("Неподдерживаемый формат", "Unsupported format")
            -7 -> t("Неподдерживаемая версия VoiceQR", "Unsupported VoiceQR version")
            -8 -> t("Неподдерживаемый аудиокодек", "Unsupported audio codec")
            -9 -> t("Данные повреждены. Повторите сканирование", "Damaged data. Scan again")
            -11 ->
                t(
                    "Другая серия. Сначала сбросьте текущую",
                    "Another series. Reset the current one first",
                )
            -12 ->
                t(
                    "Камера недоступна. Можно открыть файл",
                    "Camera unavailable. Open a file instead",
                )
            -13 -> t("Не удалось открыть или сохранить файл", "Could not open or save the file")
            -14 -> t("Не удалось запустить звук", "Cannot start playback")
            -15 -> t("HexMatrix в кадре. Поднесите ближе или нажмите «HexMatrix HD»",
                "HexMatrix detected. Move closer or tap HexMatrix HD")
            -16 -> t("HexMatrix в кадре. Держите телефон ровно и коснитесь кода для фокусировки",
                "HexMatrix detected. Hold steady and tap the code to focus")
            -17 -> t("Не удалось прочитать снимок. Уберите блики и повторите съёмку или откройте PNG",
                "Could not read the photo. Avoid glare and retry or open the PNG")
            -18 -> t("Не удалось сделать снимок. Повторите съёмку", "Could not take a photo. Try again")
            1 -> t("WAV сохранён", "WAV saved")
            2 -> t("Сохранено в истории", "Saved in history")
            3 -> t("Откройте следующую часть", "Open the next part")
            4 -> t("Файл сохранён", "File saved")
            else -> t("Поместите JAB Code или HexMatrix в рамку", "Fit JAB Code or HexMatrix inside the frame")
        }

    fun navigate(next: Page) {
        generation++
        busy = false
        pause()
        status = 0
        page = next
        if (next == Page.HISTORY) refresh()
    }

    fun resetSeries() {
        series.clear()
        pieces = ""
        status = 0
    }

    fun canCapture() = !cameraBusy.get() && !busy

    fun submitFrame(bitmap: Bitmap) {
        if (!cameraBusy.compareAndSet(false, true)) {
            bitmap.recycle()
            return
        }
        viewModelScope.launch {
            try {
                if (page == Page.SCAN && !busy) process(bitmap, generation, ScanSource.LIVE)
            } finally {
                bitmap.recycle()
                cameraBusy.set(false)
            }
        }
    }

    fun captureHex(takePhoto: suspend () -> ByteArray) {
        if (page != Page.SCAN || busy) return
        val key = ++generation
        busy = true
        status = 0
        viewModelScope.launch {
            try {
                val jpeg = withTimeout(12000) { takePhoto() }
                if (key != generation) return@launch
                val bmp = withContext(Dispatchers.IO) { cameraSquare(jpeg) }
                try {
                    if (key == generation) process(bmp, key, ScanSource.PHOTO)
                } finally {
                    bmp.recycle()
                }
            } catch (e: Exception) {
                if (key == generation) status = -18
            } finally {
                if (key == generation) busy = false
            }
        }
    }

    fun importImage(uri: Uri) {
        pause()
        val key = ++generation
        busy = true
        viewModelScope.launch {
            try {
                val bmp = withContext(Dispatchers.IO) { readPicture(app.contentResolver, uri) }
                try {
                    process(bmp, key, ScanSource.FILE)
                } finally {
                    bmp.recycle()
                }
            } catch (e: Exception) {
                if (key == generation) status = e.message?.toIntOrNull() ?: -13
            } finally {
                if (key == generation) busy = false
            }
        }
    }

    private suspend fun process(bmp: Bitmap, key: Int, source: ScanSource) {
        try {
            val payload = scanner.scan(bmp, source)
            if (key != generation) return
            val hex = HexFile.parse(payload)
            val data = hex?.data ?: payload
            val parsed = try {
                if (hex == null || hex.extension in setOf("vqs", "vqr", "opus", "ogg") ||
                    (data.size >= 4 && data.decodeToString(0, 4) == "OggS")) Note(data)
                else null
            } catch (e: IllegalArgumentException) {
                if (hex == null) throw e
                null
            }
            if (parsed == null) {
                attachment = hex
                page = Page.FILE
                status = 0
                return
            }
            val accepted = series.accept(parsed)
            if (accepted == null) {
                pieces = "${series.received} / ${series.count}"
                status = 3
                return
            }
            pieces = ""
            present(accepted, key)
        } catch (e: Exception) {
            if (key == generation) {
                val err = e.message?.toIntOrNull() ?: -5
                val guidance = setOf(-3, -4, -5, -15, -16)
                if (source == ScanSource.PHOTO && err in guidance) status = -17
                else if (source != ScanSource.LIVE || status == 0 || status in guidance || err !in guidance)
                    status = err
            }
        }
    }

    private suspend fun present(parsed: Note, key: Int) {
        val (audio, bars) =
            withContext(Dispatchers.Default) {
                val bytes = Core.pcm(parsed.data)
                val shorts = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN).asShortBuffer()
                val n = shorts.remaining()
                val bars =
                    List(96) { bin ->
                        var peak = 0
                        for (i in (bin.toLong() * n / 96).toInt() until ((bin + 1L) * n / 96).toInt()) peak =
                            max(peak, abs(shorts[i].toInt()))
                        (peak / 32768f).pow(0.65f)
                    }
                bytes to bars
            }
        if (key != generation) return
        releaseAudio()
        pcm = audio
        peaks = bars
        note = parsed
        position = 0
        saved = file(parsed).isFile
        page = Page.PLAY
        status = 0
        if (autoplay) play()
    }

    private fun file(n: Note): File {
        val hash =
            MessageDigest.getInstance("SHA-256").digest(n.data).joinToString("") {
                "%02x".format(it)
            }
        return File(storage, hash + if (n.opus) ".opus" else ".vqr")
    }

    fun save() {
        val n = note ?: return
        viewModelScope.launch {
            try {
                withContext(Dispatchers.IO) {
                    storage.mkdirs()
                    val dest = file(n)
                    val temp = File.createTempFile("new", ".tmp", storage)
                    try {
                        temp.writeBytes(n.data)
                        check(temp.renameTo(dest))
                    } finally {
                        temp.delete()
                    }
                }
                if (note === n) {
                    saved = true
                    status = 2
                }
            } catch (e: Exception) {
                status = -13
            }
        }
    }

    fun export(uri: Uri) {
        val bytes = pcm
        val rate = note?.sampleRate ?: return
        viewModelScope.launch {
            try {
                withContext(Dispatchers.IO) {
                    requireNotNull(app.contentResolver.openOutputStream(uri)).use {
                        writeWave(it, bytes, rate)
                    }
                }
                status = 1
            } catch (e: Exception) {
                status = -13
            }
        }
    }

    fun exportOriginal(uri: Uri, bytes: ByteArray) {
        viewModelScope.launch {
            try {
                withContext(Dispatchers.IO) {
                    requireNotNull(app.contentResolver.openOutputStream(uri)).use { it.write(bytes) }
                }
                status = 4
            } catch (e: Exception) {
                status = -13
            }
        }
    }

    private fun refresh() {
        viewModelScope.launch {
            history =
                withContext(Dispatchers.IO) {
                    storage
                        .listFiles()
                        .orEmpty()
                        .filter { it.extension in setOf("vqr", "opus") && it.length() in 19..2500000 }
                        .sortedByDescending { it.lastModified() }
                        .mapNotNull { f ->
                            runCatching {
                                    val n = Note(f.readBytes())
                                    Saved(
                                        f,
                                        n.title,
                                        n.timestamp.takeIf { it > 0 } ?: f.lastModified(),
                                        n.samples,
                                        n.sampleRate,
                                        n.codec,
                                    )
                                }
                                .getOrNull()
                        }
                }
        }
    }

    fun open(saved: Saved) {
        val key = ++generation
        viewModelScope.launch {
            try {
                present(withContext(Dispatchers.IO) { Note(saved.file.readBytes()) }, key)
            } catch (e: Exception) {
                status = -9
            }
        }
    }

    fun remove(item: Saved) {
        if (item.file.delete()) refresh() else status = -13
        note?.let { saved = file(it).isFile }
    }

    private fun audio(): AudioTrack {
        track?.let {
            return it
        }
        val format =
            AudioFormat.Builder()
                .setSampleRate(requireNotNull(note).sampleRate)
                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
                .build()
        val player =
            AudioTrack.Builder()
                .setAudioAttributes(attrs)
                .setAudioFormat(format)
                .setBufferSizeInBytes(max(pcm.size, 4096))
                .setTransferMode(AudioTrack.MODE_STATIC)
                .build()
        track = player
        check(player.write(pcm, 0, pcm.size) == pcm.size)
        return player
    }

    private fun applySpeed(p: AudioTrack) {
        try {
            p.playbackParams = PlaybackParams().allowDefaults().setPitch(1f).setSpeed(speed)
        } catch (e: Exception) {
            check(p.setPlaybackRate((requireNotNull(note).sampleRate * speed).roundToInt()) == AudioTrack.SUCCESS)
        }
    }

    fun play() {
        val n = note?.samples ?: return
        if (playing) return
        try {
            check(audioManager.requestAudioFocus(focus) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED)
            val p = audio()
            if (position >= n) position = 0
            check(p.setPlaybackHeadPosition(position) == AudioTrack.SUCCESS)
            p.play()
            applySpeed(p)
            playing = true
            ticker =
                viewModelScope.launch {
                    while (isActive && playing) {
                        delay(45)
                        position = p.playbackHeadPosition.coerceIn(0, n)
                        if (position >= n) {
                            p.pause()
                            if (repeat) {
                                position = 0
                                p.setPlaybackHeadPosition(0)
                                p.play()
                            } else {
                                playing = false
                                audioManager.abandonAudioFocusRequest(focus)
                            }
                        }
                    }
                }
        } catch (e: Exception) {
            releaseAudio()
            status = -14
        }
    }

    fun pause() {
        ticker?.cancel()
        ticker = null
        if (playing) {
            runCatching { track?.pause() }
            playing = false
            audioManager.abandonAudioFocusRequest(focus)
        }
    }

    fun changeSpeed(value: Float) {
        speed = value
        if (playing)
            runCatching { track?.let { applySpeed(it) } }
                .onFailure {
                    pause()
                    status = -14
                }
    }

    fun seek(sample: Int) {
        val resume = playing
        pause()
        position = sample.coerceIn(0, note?.samples ?: 0)
        if (resume) play()
    }

    private fun releaseAudio() {
        pause()
        track?.release()
        track = null
    }

    override fun onCleared() {
        releaseAudio()
        scanner.close()
    }
}
