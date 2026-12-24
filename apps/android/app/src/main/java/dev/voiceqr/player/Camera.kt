package dev.voiceqr.player

import android.annotation.SuppressLint
import android.os.SystemClock
import android.util.Size
import android.view.MotionEvent
import androidx.camera.core.*
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.*
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.LocalLifecycleOwner
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

@SuppressLint("ClickableViewAccessibility", "MissingPermission")
@Suppress("DEPRECATION")
@Composable
fun CameraSurface(model: VoiceModel) {
    val context = LocalContext.current
    val owner = LocalLifecycleOwner.current
    val view =
        remember(context) {
            PreviewView(context).also {
                it.implementationMode = PreviewView.ImplementationMode.COMPATIBLE
                it.scaleType = PreviewView.ScaleType.FILL_CENTER
            }
        }
    var camera by remember { mutableStateOf<Camera?>(null) }
    var torch by remember { mutableStateOf(false) }
    var highResolution by remember { mutableStateOf(false) }
    var allowHd by remember { mutableStateOf(true) }
    val hd = highResolution
    DisposableEffect(owner, view, hd) {
        val executor = Executors.newSingleThreadExecutor()
        val future = ProcessCameraProvider.getInstance(context)
        var provider: ProcessCameraProvider? = null
        var analysis: ImageAnalysis? = null
        var disposed = false
        future.addListener(
            {
                if (!disposed)
                    try {
                        val service = future.get()
                        provider = service
                        val preview =
                            Preview.Builder().setTargetAspectRatio(AspectRatio.RATIO_4_3).build()
                        preview.setSurfaceProvider(view.surfaceProvider)
                        val frames =
                            ImageAnalysis.Builder()
                                .setTargetResolution(if (hd) Size(2880, 2160) else Size(1920, 1440))
                                .setOutputImageFormat(ImageAnalysis.OUTPUT_IMAGE_FORMAT_RGBA_8888)
                                .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST)
                                .build()
                        analysis = frames
                        val reader = FrameReader()
                        val stream = SystemClock.elapsedRealtimeNanos()
                        val interval = if (hd) 150L else 85L
                        var last = 0L
                        frames.setAnalyzer(executor) { frame ->
                            try {
                                val now = SystemClock.elapsedRealtime()
                                if (now - last >= interval && model.canCapture()) {
                                    last = now
                                    model.submitFrame(reader.read(frame), stream)
                                }
                            } catch (_: Exception) {
                                view.post { if (!disposed) model.status = -12 }
                            } finally {
                                frame.close()
                            }
                        }
                        val lens =
                            if (service.hasCamera(CameraSelector.DEFAULT_BACK_CAMERA))
                                CameraSelector.DEFAULT_BACK_CAMERA
                            else CameraSelector.DEFAULT_FRONT_CAMERA
                        val bound = service.bindToLifecycle(owner, lens, preview, frames)
                        camera = bound
                        if (torch) bound.cameraControl.enableTorch(true)
                        view.setOnTouchListener { _, event ->
                            if (event.action == MotionEvent.ACTION_UP) {
                                val point = view.meteringPointFactory.createPoint(event.x, event.y)
                                val action =
                                    FocusMeteringAction.Builder(point)
                                        .setAutoCancelDuration(3, TimeUnit.SECONDS)
                                        .build()
                                if (bound.cameraInfo.isFocusMeteringSupported(action))
                                    bound.cameraControl.startFocusAndMetering(action)
                            }
                            true
                        }
                    } catch (_: Exception) {
                        if (hd) {
                            // Some devices cannot bind preview and a high-resolution
                            // analysis stream together. Retry the normal configuration.
                            allowHd = false
                            highResolution = false
                        } else model.status = -12
                    }
            },
            ContextCompat.getMainExecutor(context),
        )
        onDispose {
            disposed = true
            view.setOnTouchListener(null)
            analysis?.clearAnalyzer()
            provider?.unbindAll()
            executor.shutdown()
        }
    }
    Box(Modifier.fillMaxSize()) {
        AndroidView(factory = { view }, modifier = Modifier.fillMaxSize())
        if (allowHd) {
            FilledTonalButton(
                onClick = { highResolution = !hd },
                modifier = Modifier.align(Alignment.TopCenter).padding(6.dp),
            ) {
                Text(if (hd) model.t("HD включён", "HD on") else model.t("Включить HD", "Enable HD"))
            }
        }
        if (camera?.cameraInfo?.hasFlashUnit() == true) {
            FilledTonalButton(
                onClick = {
                    torch = !torch
                    camera?.cameraControl?.enableTorch(torch)
                },
                modifier = Modifier.align(Alignment.BottomCenter).padding(10.dp),
            ) {
                Text(
                    if (torch) model.t("Выключить фонарик", "Light off")
                    else model.t("Фонарик", "Light on")
                )
            }
        }
    }
}

@Composable
fun FinderFrame() {
    Canvas(Modifier.fillMaxSize()) {
        val margin = size.minDimension * 0.095f
        val len = size.minDimension * 0.1f
        for (dx in listOf(1, -1)) for (dy in listOf(1, -1)) {
            val start =
                Offset(
                    if (dx == 1) margin else size.width - margin,
                    if (dy == 1) margin else size.height - margin,
                )
            val color = Color(0xFF61EDCB)
            drawLine(color, start, start + Offset(dx * len, 0f), 4.dp.toPx())
            drawLine(color, start, start + Offset(0f, dy * len), 4.dp.toPx())
        }
    }
}
