package dev.voiceqr.player

import android.Manifest
import android.content.pm.PackageManager
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.*
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts.*
import androidx.activity.viewModels
import androidx.compose.foundation.*
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.List
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.*
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.*
import androidx.compose.ui.graphics.*
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.*
import java.text.DateFormat
import java.util.*
import kotlin.math.*

class MainActivity : ComponentActivity() {
    private val vm: VoiceModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent { VoiceUI(vm) }
    }

    override fun onStop() {
        vm.pause()
        super.onStop()
    }
}

private fun time(samples: Int, sampleRate: Int): String {
    val tenths = samples / (sampleRate / 10)
    return "%02d:%02d.%d".format(Locale.ROOT, tenths / 600, tenths / 10 % 60, tenths % 10)
}

private fun VoiceModel.date(stamp: Long) =
    DateFormat.getDateInstance(DateFormat.MEDIUM, if (english) Locale.ENGLISH else Locale("ru"))
        .format(Date(stamp))

private val ink = Color(0xFF171D38)
private val indigo = Color(0xFF4955D7)
private val mint = Color(0xFF16B591)
private val shape = RoundedCornerShape(24.dp)
private val full = Modifier.fillMaxWidth()
private val wide = full.heightIn(min = 54.dp)

@Composable
fun VoiceUI(vm: VoiceModel) {
    val dark =
        when (vm.theme) {
            1 -> false
            2 -> true
            else -> isSystemInDarkTheme()
        }
    val palette =
        if (dark)
            darkColorScheme(
                primary = Color(0xFFB7BFFF),
                background = Color(0xFF101425),
                surface = Color(0xFF1C2136),
            )
        else
            lightColorScheme(
                primary = indigo,
                background = Color(0xFFF2F4FB),
                surface = Color.White,
            )
    MaterialTheme(colorScheme = palette) {
        Surface(Modifier.fillMaxSize(), color = palette.background) {
            Column(
                Modifier.fillMaxSize()
                    .safeDrawingPadding()
                    .padding(horizontal = 20.dp)
                    .widthIn(max = 620.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                Header(vm)
                Box(Modifier.weight(1f).widthIn(max = 580.dp).fillMaxWidth()) {
                    when (vm.page) {
                        Page.SCAN -> ScannerScreen(vm)
                        Page.PLAY -> PlayerScreen(vm)
                        Page.HISTORY -> HistoryScreen(vm)
                        Page.FILE -> FileScreen(vm)
                    }
                }
            }
        }
        BackHandler(vm.page != Page.SCAN) { vm.navigate(Page.SCAN) }
    }
}

@Composable
private fun Header(vm: VoiceModel) {
    var menu by remember { mutableStateOf(false) }
    Row(full.height(76.dp), verticalAlignment = Alignment.CenterVertically) {
        if (vm.page != Page.SCAN)
            IconButton(onClick = { vm.navigate(Page.SCAN) }) {
                Icon(Icons.Default.Close, vm.t("Назад", "Back"))
            }
        else Image(painterResource(R.drawable.voiceqr), null, Modifier.size(42.dp))
        Spacer(Modifier.width(10.dp))
        Text("VoiceQR", fontSize = 24.sp, fontWeight = FontWeight.Bold)
        Spacer(Modifier.weight(1f))
        TextButton(
            onClick = {
                vm.english = !vm.english
                vm.preferences()
            }
        ) {
            Text(if (vm.english) "RU" else "EN")
        }
        Box {
            IconButton(onClick = { menu = true }) {
                Icon(Icons.Default.Settings, vm.t("Настройки", "Settings"))
            }
            DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                listOf(
                        vm.t("Как в системе", "System theme"),
                        vm.t("Светлая", "Light"),
                        vm.t("Тёмная", "Dark"),
                    )
                    .forEachIndexed { i, label ->
                        DropdownMenuItem(
                            text = { Text(label) },
                            onClick = {
                                vm.theme = i
                                vm.preferences()
                                menu = false
                            },
                            trailingIcon = { if (vm.theme == i) Icon(Icons.Default.Check, null) },
                        )
                    }
                HorizontalDivider()
                DropdownMenuItem(
                    text = { Text(vm.t("Автовоспроизведение", "Autoplay")) },
                    trailingIcon = { Switch(checked = vm.autoplay, onCheckedChange = null) },
                    onClick = {
                        vm.autoplay = !vm.autoplay
                        vm.preferences()
                    },
                )
            }
        }
    }
}

@Composable
private fun ScannerScreen(vm: VoiceModel) {
    val ctx = LocalContext.current
    var granted by remember {
        mutableStateOf(
            ctx.checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED
        )
    }
    val permission =
        rememberLauncherForActivityResult(RequestPermission()) { ok ->
            granted = ok
            vm.status = if (ok) 0 else -12
        }
    val picker =
        rememberLauncherForActivityResult(OpenDocument()) { uri ->
            if (uri != null) vm.importImage(uri)
        }
    Column(
        full.verticalScroll(rememberScrollState()).padding(bottom = 18.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        Text(
            vm.t("Сканировать код", "Scan code"),
            fontWeight = FontWeight.Bold,
            fontSize = 27.sp,
            modifier = full,
        )
        Box(
            Modifier.widthIn(max = 430.dp)
                .fillMaxWidth()
                .aspectRatio(1f)
                .clip(shape)
                .background(ink),
            contentAlignment = Alignment.Center,
        ) {
            if (granted) CameraSurface(vm)
            else
                Column(
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(16.dp),
                ) {
                    Image(painterResource(R.drawable.voiceqr), null, Modifier.size(90.dp))
                    Button(
                        onClick = { permission.launch(Manifest.permission.CAMERA) },
                        colors =
                            ButtonDefaults.buttonColors(
                                containerColor = indigo,
                                contentColor = Color.White,
                            ),
                    ) {
                        Text(vm.t("Включить камеру", "Enable camera"))
                    }
                }
            FinderFrame()
            if (vm.busy)
                Box(
                    Modifier.fillMaxSize().background(ink.copy(alpha = 0.65f)),
                    contentAlignment = Alignment.Center,
                ) {
                    CircularProgressIndicator(color = Color.White)
                }
        }
        Text(
            if (!granted && vm.status == 0)
                vm.t(
                    "Для открытия файла камера не нужна",
                    "You can open a file without camera access",
                )
            else vm.message(),
            textAlign = TextAlign.Center,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        if (vm.pieces.isNotEmpty()) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(vm.t("Собрано  ", "Collected  ") + vm.pieces, fontWeight = FontWeight.Bold)
                TextButton(onClick = vm::resetSeries) { Text(vm.t("Сбросить", "Reset")) }
            }
        }
        Button(
            onClick = { picker.launch(arrayOf("image/*")) },
            modifier = wide,
            enabled = !vm.busy,
            shape = RoundedCornerShape(16.dp),
        ) {
            Icon(Icons.Default.Add, null)
            Spacer(Modifier.width(9.dp))
            Text(vm.t("Открыть изображение", "Open image"), fontSize = 16.sp)
        }
        Text(vm.t("Камера распознаёт JAB Code и HexMatrix. Для мелких символов используйте «HexMatrix HD», если кнопка доступна, или откройте исходный PNG.",
            "The camera reads JAB Code and HexMatrix. For small symbols, use HexMatrix HD when available or open the original PNG."),
            textAlign = TextAlign.Center, color = MaterialTheme.colorScheme.onSurfaceVariant)
        OutlinedButton(
            onClick = { vm.navigate(Page.HISTORY) },
            modifier = wide,
            shape = RoundedCornerShape(16.dp),
        ) {
            Icon(Icons.AutoMirrored.Filled.List, null)
            Spacer(Modifier.width(9.dp))
            Text(vm.t("История заметок", "Note history"), fontSize = 16.sp)
        }
        if (vm.note != null)
            TextButton(onClick = { vm.navigate(Page.PLAY) }) {
                Text(vm.t("Вернуться к записи", "Back to audio"))
            }
    }
}

@Composable
private fun FileScreen(vm: VoiceModel) {
    val file = vm.attachment ?: return
    val save = rememberLauncherForActivityResult(CreateDocument("application/octet-stream")) { uri ->
        if (uri != null) vm.exportOriginal(uri, file.data)
    }
    Column(full.verticalScroll(rememberScrollState()).padding(bottom = 24.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp)) {
        Text("HexMatrix", fontWeight = FontWeight.Bold, fontSize = 28.sp)
        Text(file.name + "  ·  " + file.data.size + vm.t(" Б", " B"))
        Button(onClick = { save.launch(file.name) }, modifier = wide, shape = RoundedCornerShape(16.dp)) {
            Text(vm.t("Сохранить файл", "Save file"))
        }
        if (vm.status != 0) Text(vm.message())
        if (file.extension == "txt") {
            androidx.compose.foundation.text.selection.SelectionContainer {
                Text(remember(file) { file.data.decodeToString() })
            }
        }
    }
}

@Composable
private fun PlayerScreen(vm: VoiceModel) {
    val note = vm.note ?: return
    val export =
        rememberLauncherForActivityResult(CreateDocument("audio/wav")) { uri ->
            if (uri != null) vm.export(uri)
        }
    val original = rememberLauncherForActivityResult(CreateDocument("audio/ogg")) { uri ->
        if (uri != null) vm.exportOriginal(uri, note.data)
    }
    val primary = MaterialTheme.colorScheme.primary
    var drag by remember { mutableFloatStateOf(-1f) }
    val current = if (drag < 0) vm.position else drag.roundToInt()
    Column(
        full.verticalScroll(rememberScrollState()).padding(bottom = 24.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        Text(
            note.title.ifBlank { vm.t("Голосовая заметка", "Voice note") },
            fontWeight = FontWeight.Bold,
            fontSize = 28.sp,
            lineHeight = 34.sp,
        )
        Text(
            (if (note.timestamp > 0) vm.date(note.timestamp) + "   ·   " else "") +
                note.codec + "   /   " +
                note.rate +
                " " +
                vm.t("бит/с", "bit/s"),
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Surface(full, shape = shape) {
            Column(full.padding(20.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                Canvas(full.height(116.dp)) {
                    val step = size.width / vm.peaks.size.coerceAtLeast(1)
                    vm.peaks.forEachIndexed { i, value ->
                        val h = max(3f, value * size.height)
                        drawRoundRect(
                            if (i.toLong() * note.samples < current.toLong() * vm.peaks.size) mint
                            else primary,
                            Offset(i * step, (size.height - h) / 2),
                            Size(step * 0.68f, h),
                            CornerRadius(3f),
                        )
                    }
                }
                Slider(
                    value = current.toFloat(),
                    onValueChange = { drag = it },
                    valueRange = 0f..note.samples.toFloat(),
                    onValueChangeFinished = {
                        if (drag >= 0) vm.seek(drag.roundToInt())
                        drag = -1f
                    },
                )
                Row(full, horizontalArrangement = Arrangement.SpaceBetween) {
                    Text(time(current, note.sampleRate))
                    Text(time(note.samples, note.sampleRate))
                }
                Row(
                    full.padding(vertical = 12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceEvenly,
                ) {
                    TextButton(onClick = { vm.seek(current - 5 * note.sampleRate) }) {
                        Text("−5 s", fontSize = 17.sp)
                    }
                    FilledIconButton(
                        modifier = Modifier.size(76.dp),
                        onClick = { if (vm.playing) vm.pause() else vm.play() },
                    ) {
                        if (vm.playing) Text("Ⅱ", fontSize = 28.sp, fontWeight = FontWeight.Bold)
                        else
                            Icon(
                                Icons.Default.PlayArrow,
                                vm.t("Слушать", "Play"),
                                Modifier.size(46.dp),
                            )
                    }
                    TextButton(onClick = { vm.seek(current + 5 * note.sampleRate) }) {
                        Text("+5 s", fontSize = 17.sp)
                    }
                }
                Row(full, verticalAlignment = Alignment.CenterVertically) {
                    Text(vm.t("Повтор", "Repeat"))
                    Spacer(Modifier.width(10.dp))
                    Switch(checked = vm.repeat, onCheckedChange = { vm.repeat = it })
                    Spacer(Modifier.weight(1f))
                    var expanded by remember { mutableStateOf(false) }
                    Box {
                        FilledTonalButton(onClick = { expanded = true }) { Text("${vm.speed}×") }
                        DropdownMenu(expanded = expanded, onDismissRequest = { expanded = false }) {
                            listOf(.75f, 1f, 1.25f, 1.5f, 1.75f, 2f).forEach { v ->
                                DropdownMenuItem(
                                    text = { Text("$v×") },
                                    onClick = {
                                        vm.changeSpeed(v)
                                        expanded = false
                                    },
                                )
                            }
                        }
                    }
                }
            }
        }
        Button(
            onClick = vm::save,
            enabled = !vm.saved,
            modifier = wide,
            shape = RoundedCornerShape(16.dp),
        ) {
            Text(
                if (vm.saved) vm.t("В истории", "In history")
                else vm.t("Сохранить в историю", "Save to history")
            )
        }
        OutlinedButton(
            onClick = { export.launch("VoiceQR.wav") },
            modifier = wide,
            shape = RoundedCornerShape(16.dp),
        ) {
            Text(vm.t("Экспорт WAV", "Export WAV"))
        }
        if (note.opus) {
            OutlinedButton(onClick = { original.launch("VoiceQR.opus") }, modifier = wide,
                shape = RoundedCornerShape(16.dp)) {
                Text(vm.t("Сохранить оригинал Opus", "Save original Opus"))
            }
        }
        if (vm.status != 0) Text(vm.message())
    }
}

@Composable
private fun HistoryScreen(vm: VoiceModel) {
    var deleting by remember { mutableStateOf<Saved?>(null) }
    Column(full, verticalArrangement = Arrangement.spacedBy(16.dp)) {
        Text(
            vm.t("История заметок", "Note history"),
            fontWeight = FontWeight.Bold,
            fontSize = 27.sp,
        )
        if (vm.history.isEmpty())
            Text(vm.t("Сохранённые записи появятся здесь", "Saved notes appear here"))
        if (vm.status != 0) Text(vm.message())
        LazyColumn(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            items(vm.history, key = { it.file.name }) { item ->
                Surface(full, shape = RoundedCornerShape(16.dp)) {
                    Row(
                        full.clickable { vm.open(item) }.padding(14.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Column(Modifier.weight(1f)) {
                            Text(
                                item.title.ifBlank { vm.t("Голосовая заметка", "Voice note") },
                                fontWeight = FontWeight.SemiBold,
                            )
                            Text(
                                vm.date(item.stamp) + "  ·  " + time(item.samples, item.sampleRate) +
                                    "  ·  " + item.codec,
                                fontSize = 13.sp,
                            )
                        }
                        IconButton(onClick = { deleting = item }) {
                            Icon(Icons.Default.Delete, vm.t("Удалить", "Delete"))
                        }
                    }
                }
            }
        }
    }
    deleting?.let { entry ->
        AlertDialog(
            onDismissRequest = { deleting = null },
            title = { Text(vm.t("Удалить запись?", "Delete note?")) },
            confirmButton = {
                TextButton(
                    onClick = {
                        vm.remove(entry)
                        deleting = null
                    }
                ) {
                    Text(vm.t("Удалить", "Delete"))
                }
            },
            dismissButton = {
                TextButton(onClick = { deleting = null }) { Text(vm.t("Отмена", "Cancel")) }
            },
        )
    }
}
