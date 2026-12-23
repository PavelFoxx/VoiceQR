package dev.voiceqr.player

import android.os.SystemClock
import androidx.lifecycle.ViewModelProvider
import androidx.test.core.app.ActivityScenario
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.*
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
class CameraTest {
    @Test
    fun cameraXFrame() {
        Assume.assumeTrue(
            InstrumentationRegistry.getArguments().getString("virtualcamera") == "true"
        )
        ActivityScenario.launch(MainActivity::class.java).use { scenario ->
            lateinit var model: VoiceModel
            scenario.onActivity { activity ->
                model = ViewModelProvider(activity)[VoiceModel::class.java]
            }
            val start = SystemClock.elapsedRealtime()
            while (model.page != Page.PLAY && SystemClock.elapsedRealtime() - start < 60000) Thread
                .sleep(150)
            Assert.assertEquals(
                "page=${model.page}, status=${model.status}",
                240000,
                model.note?.samples,
            )
            Assert.assertEquals(700, model.note?.rate)
        }
    }
}
