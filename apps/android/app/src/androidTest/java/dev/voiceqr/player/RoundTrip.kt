package dev.voiceqr.player

import android.app.Application
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Matrix
import android.os.SystemClock
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.ViewModelStore
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import java.io.ByteArrayOutputStream
import kotlinx.coroutines.*
import org.junit.*
import org.junit.Assert.*
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
class RoundTrip {
    private val instrumentation = InstrumentationRegistry.getInstrumentation()
    private val app = instrumentation.targetContext.applicationContext as Application

    private fun asset(name: String) =
        instrumentation.context.assets.open(name).use { it.readBytes() }

    private fun image(name: String): Bitmap {
        val bytes = asset(name)
        return BitmapFactory.decodeByteArray(bytes, 0, bytes.size)
    }

    @Test
    fun macToAndroid() {
        val bytes = Core.scan(image("studio.png"))
        assertArrayEquals(asset("studio.vqr"), bytes)
        val note = Note(bytes)
        assertEquals(240000, note.samples)
        assertEquals(700, note.rate)
        assertEquals("Голос на бумаге", note.title)
        val pcm = Core.pcm(bytes)
        assertEquals(480000, pcm.size)
        assertTrue(pcm.any { it.toInt() != 0 })
        val stream = ByteArrayOutputStream()
        writeWave(stream, pcm)
        assertEquals(480044, stream.size())
        bytes[60] = bytes[60].inc()
        assertTrue(runCatching { Note(bytes) }.isFailure)
    }

    @Test
    fun fourColorsAllRates() {
        for (rate in listOf(700, 1300, 1600, 2400, 3200)) {
            val note = Note(Core.scan(image("four-$rate.png")))
            assertEquals(rate, note.rate)
            assertEquals("Голос", note.title)
            assertEquals(32003, note.samples)
            assertEquals(64006, Core.pcm(note.data).size)
        }
    }

    @Test
    fun contactSheets() {
        val trimmed = Note(Core.scan(image("sheet.png")))
        assertEquals(192000, trimmed.samples)
        val extended = Note(Core.scan(image("two-minutes.png")))
        assertEquals(960000, extended.samples)
        assertEquals(1920000, Core.pcm(extended.data).size)
        val large = Note(Core.scan(image("ten-minutes.png")))
        assertEquals(4800000, large.samples)
        assertEquals(9600000, Core.pcm(large.data).size)
    }

    @Test
    fun capturedFrame() {
        val frame = image("virtual-camera.png")
        assertArrayEquals(asset("studio.vqr"), Core.scan(frame))
        val client = ScanClient(app)
        try {
            runBlocking { assertArrayEquals(asset("studio.vqr"), client.scan(frame)) }
        } finally {
            client.close()
        }
    }

    @Test
    fun readSeriesOutOfOrder() {
        val series = Series()
        fun add(index: Int) = series.accept(Note(Core.scan(image("part-$index.png"))))
        assertNull(add(2))
        assertNull(add(2))
        assertNull(add(1))
        val joined = requireNotNull(add(3))
        assertEquals(192000, joined.samples)
        assertEquals(3200, joined.rate)
        assertEquals(384000, Core.pcm(joined.data).size)
    }

    @Test
    fun isolatedScanAndAudioTrack() {
        val service = ScanClient(app)
        val store = ViewModelStore()
        val vm =
            ViewModelProvider.create(store, ViewModelProvider.AndroidViewModelFactory(app))[
                    VoiceModel::class.java]
        val image = image("hello.png")
        val rotated =
            Bitmap.createBitmap(
                image,
                0,
                0,
                image.width,
                image.height,
                Matrix().apply { postRotate(90f) },
                false,
            )
        try {
            runBlocking {
                val blank = Bitmap.createBitmap(360, 360, Bitmap.Config.ARGB_8888)
                assertTrue(runCatching { service.scan(blank) }.isFailure)
                val bytes = service.scan(rotated)
                assertEquals(57838, Note(bytes).samples)
            }
            vm.submitFrame(image)
            fun waitFor(condition: () -> Boolean) {
                val start = SystemClock.elapsedRealtime()
                while (!condition() && SystemClock.elapsedRealtime() - start < 18000) Thread.sleep(
                    100
                )
                assertTrue(
                    "page=${vm.page}, status=${vm.status}, position=${vm.position}",
                    condition(),
                )
            }
            waitFor { vm.page == Page.PLAY }
            assertFalse(vm.playing)
            instrumentation.runOnMainSync { vm.play() }
            waitFor { vm.position > 800 }
            instrumentation.runOnMainSync {
                vm.pause()
                vm.seek(20000)
                vm.changeSpeed(1.5f)
                vm.play()
            }
            waitFor { vm.position > 22000 }
            instrumentation.runOnMainSync { vm.pause() }
        } finally {
            instrumentation.runOnMainSync {
                service.close()
                store.clear()
            }
        }
    }
}
