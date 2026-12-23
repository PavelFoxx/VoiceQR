package dev.voiceqr.player

import android.annotation.SuppressLint
import android.graphics.ImageFormat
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
import java.util.concurrent.Executor
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import kotlin.coroutines.resume
import kotlin.coroutines.resumeWithException
import kotlinx.coroutines.suspendCancellableCoroutine

private suspend fun ImageCapture.jpeg(executor: Executor): ByteArray =
    suspendCancellableCoroutine { continuation ->
        takePicture(executor, object : ImageCapture.OnImageCapturedCallback() {
            override fun onCaptureSuccess(image: ImageProxy) {
                try {
                    if (!continuation.isActive) return
                    check(image.format == ImageFormat.JPEG)
                    val buffer = image.planes[0].buffer
                    val bytes = ByteArray(buffer.remaining())
                    buffer.get(bytes)
                    continuation.resume(bytes)
                } catch (e: Exception) {
                    continuation.resumeWithException(e)
                } finally {
                    image.close()
                }
            }

            override fun onError(exception: ImageCaptureException) {
                continuation.resumeWithException(exception)
            }
        })
    }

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
    var still by remember { mutableStateOf<ImageCapture?>(null) }
    var torch by remember { mutableStateOf(false) }
    DisposableEffect(owner, view) {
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
                                .setTargetResolution(Size(1600, 1200))
                                .setOutputImageFormat(ImageAnalysis.OUTPUT_IMAGE_FORMAT_RGBA_8888)
                                .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST)
                                .build()
                        analysis = frames
                        var last = 0L
                        frames.setAnalyzer(executor) { frame ->
                            try {
                                val now = SystemClock.elapsedRealtime()
                                if (now - last >= 620 && model.canCapture()) {
                                    last = now
                                    model.submitFrame(rgbaFrame(frame))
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
                        val photo = ImageCapture.Builder()
                            .setCaptureMode(ImageCapture.CAPTURE_MODE_MAXIMIZE_QUALITY)
                            .setTargetResolution(Size(4032, 3024))
                            .setJpegQuality(100)
                            .build()
                        val bound = try {
                            service.bindToLifecycle(owner, lens, preview, frames, photo).also {
                                still = photo
                            }
                        } catch (_: IllegalArgumentException) {
                            // Some camera HALs only support two concurrent streams.
                            service.unbind(preview, frames, photo)
                            still = null
                            service.bindToLifecycle(owner, lens, preview, frames)
                        }
                        camera = bound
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
                        model.status = -12
                    }
            },
            ContextCompat.getMainExecutor(context),
        )
        onDispose {
            disposed = true
            still = null
            camera = null
            view.setOnTouchListener(null)
            analysis?.clearAnalyzer()
            provider?.unbindAll()
            executor.shutdown()
        }
    }
    Box(Modifier.fillMaxSize()) {
        AndroidView(factory = { view }, modifier = Modifier.fillMaxSize())
        Row(
            Modifier.align(Alignment.BottomCenter).padding(bottom = 4.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            still?.let { photo ->
                FilledTonalButton(
                    onClick = {
                        model.captureHex { photo.jpeg(ContextCompat.getMainExecutor(context)) }
                    },
                    enabled = !model.busy,
                    contentPadding = PaddingValues(horizontal = 12.dp),
                ) { Text("HexMatrix HD") }
            }
            if (camera?.cameraInfo?.hasFlashUnit() == true) {
                FilledTonalButton(
                    onClick = {
                        torch = !torch
                        camera?.cameraControl?.enableTorch(torch)
                    },
                    contentPadding = PaddingValues(horizontal = 12.dp),
                ) {
                    Text(if (torch) model.t("Погасить", "Light off") else model.t("Фонарик", "Light on"))
                }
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
