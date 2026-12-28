package org.ragtime.radio

import android.content.SharedPreferences
import android.content.res.Configuration
import android.graphics.Bitmap
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.calculateZoom
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.selection.toggleable
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.scale
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** The engines' globe (platform/android/AndroidGlobus.h): the desktop's sums, in dp from the pane's top left corner. */
internal class GlobusEngine : AutoCloseable {
    private val id = NativeCore.globusOpen()
    fun resize(width: Double, height: Double) = NativeCore.globusResize(id, width, height)
    fun show(home: String, stations: String, picked: String) = NativeCore.globusShow(id, home.toByteArray(), stations.toByteArray(), picked.toByteArray())
    fun grab(x: Double, y: Double) = NativeCore.globusTouch(id, 0, x, y)
    fun drag(x: Double, y: Double) { NativeCore.globusTouch(id, 1, x, y) }
    fun letGo() { NativeCore.globusTouch(id, 2, 0.0, 0.0) }
    fun zoom(factor: Double) = NativeCore.globusZoom(id, factor)
    fun fit() = NativeCore.globusZoom(id, 0.0)
    fun stationAt(x: Double, y: Double) = String(NativeCore.globusAt(id, x, y, FINGER_DP))
    val caption: String get() = String(NativeCore.globusCaption(id))
    /** On by seconds and drawn: the drawing, and whether it still moves. Not on the main thread. */
    fun next(seconds: Double): Pair<GlobusDrawing, Boolean> {
        val moving = NativeCore.globusStep(id, seconds, System.currentTimeMillis() / 1000)
        return GlobusDrawing(GlobusNumbers(NativeCore.globusFrame(id)), light(NativeCore.globusLight(id))) to moving
    }
    override fun close() = NativeCore.globusClose(id)

    companion object {
        /** A station's dot is under a finger this far from its middle. */
        const val FINGER_DP = 24.0
        private fun light(bytes: ByteArray): ImageBitmap? {
            if(bytes.size < 8) return null
            val buffer = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
            val width = buffer.int; val height = buffer.int
            return Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888).apply { copyPixelsFromBuffer(buffer) }.asImageBitmap()
        }
    }
}

/** A frame as the engines give it (GlobusScene::frame): one run of numbers, read in place. */
internal class GlobusNumbers(private val n: FloatArray) {
    val x = n[0]; val y = n[1]; val radius = n[2]
    private val sections = IntArray(SECTIONS)
    private val dots: Int
    init {
        var at = 3
        for(s in 0 until SECTIONS) {
            sections[s] = at
            val runs = n[at++].toInt()
            repeat(runs) { at += 1 + 2 * n[at].toInt() }
        }
        dots = at
    }
    /** Each run of a section's points, x and y by turns. */
    fun runs(section: Int, block: (point: (Int) -> Offset, count: Int) -> Unit) {
        var at = sections[section]
        repeat(n[at++].toInt()) {
            val count = n[at++].toInt(); val from = at
            block({ i -> Offset(n[from + 2 * i], n[from + 2 * i + 1]) }, count)
            at += 2 * count
        }
    }
    /** The dots in the order to draw them: 0 a station, 1 the one picked, 2 home. */
    fun dots(block: (at: Offset, kind: Int) -> Unit) {
        repeat(n[dots].toInt()) { i -> val at = dots + 1 + 3 * i; block(Offset(n[at], n[at + 1]), n[at + 2].toInt()) }
    }
    companion object {
        const val LAND = 0; const val LAKES = 1; const val GRATICULE = 2; const val ADMIN1 = 3; const val BORDERS = 4
        const val COASTS = 5; const val SHORES = 6; const val PATH = 7
        const val SECTIONS = 8
    }
}

/** A frame made ready for the canvas, off the main thread. */
internal class GlobusDrawing(val numbers: GlobusNumbers, val light: ImageBitmap?) {
    val paths: List<Path> = (0 until GlobusNumbers.SECTIONS).map { section ->
        Path().also { path -> numbers.runs(section) { point, count ->
            for(i in 0 until count) { val p = point(i); if(i == 0) path.moveTo(p.x, p.y) else path.lineTo(p.x, p.y) }
            if(section == GlobusNumbers.LAND || section == GlobusNumbers.LAKES) path.close()
        } }
    }
}

// The desktop's colours and widths (app/src/globus/GlobusView.cpp), the same in light and dark.
private val OCEAN = Color(0xffa8d4f2)
private val LAND = Color(0xfff7f5ee)
private val INK = Color(0xff143068)
private val RED = Color(0xffc8281e)
private val LINES = listOf(GlobusNumbers.GRATICULE to (Color(255, 255, 255, 90) to 0.8f), GlobusNumbers.ADMIN1 to (INK.copy(alpha = 0.43f) to 0.6f),
    GlobusNumbers.BORDERS to (INK.copy(alpha = 0.86f) to 0.9f), GlobusNumbers.COASTS to (INK to 1.2f), GlobusNumbers.SHORES to (INK.copy(alpha = 0.43f) to 0.6f),
    GlobusNumbers.PATH to (RED to 2f))

/** The stations' squares as the engines' globe takes them: a line each, the call, a tab and the locator. */
internal fun globusStations(stations: List<StationRow>): String = stations.filter { it.locator.isNotEmpty() }.joinToString("\n") { "${it.call}\t${it.locator}" }

/** Stations' layout: the list, and Globus in its frame below it, or beside it with the phone on its side. */
@Composable
internal fun ColumnScope.StationsLayout(globus: Boolean, list: @Composable (Modifier) -> Unit, globe: @Composable (Modifier) -> Unit) {
    if(LocalConfiguration.current.orientation == Configuration.ORIENTATION_LANDSCAPE) Row(Modifier.weight(1f).fillMaxWidth()) {
        list(Modifier.weight(1f).fillMaxHeight())
        if(globus) globe(Modifier.weight(1f).fillMaxHeight().padding(top = 8.dp, end = 12.dp, bottom = 8.dp))
    } else {
        list(Modifier.weight(1f).fillMaxWidth())
        if(globus) globe(Modifier.weight(1f).fillMaxWidth().padding(start = 12.dp, end = 12.dp, bottom = 8.dp))
    }
}

/** Whether Stations shows Globus: on until the box is first unticked, then as it was left. */
internal fun globusShown(preferences: SharedPreferences) = preferences.getBoolean("globus", true)

/** The box at the top of Stations that shows Globus or puts it away. */
@Composable
internal fun GlobusToggle(on: Boolean, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth().toggleable(value = on, role = Role.Checkbox, onValueChange = onChange).padding(horizontal = 16.dp).heightIn(min = 44.dp).testTag("globus-toggle"),
        verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        Checkbox(checked = on, onCheckedChange = null)
        Text("Globus", style = MaterialTheme.typography.titleSmall)
    }
}

/**
 * Globus: the stations heard where they are on a globe lit as the earth is
 * now, and the path to the one picked. A finger spins it, two zoom, a tap on
 * a dot picks that station, and a double tap fits the path again.
 */
@Composable
internal fun GlobusPane(state: RadioSnapshot, picked: String, onPick: (String) -> Unit, modifier: Modifier = Modifier) {
    OutlinedCard(modifier.testTag("globus")) {
        val engine = remember { runCatching { GlobusEngine() }.getOrNull() }
        if(engine == null) { Text("The globe could not be drawn on this phone.", Modifier.padding(16.dp)); return@OutlinedCard }
        DisposableEffect(engine) { onDispose { engine.close() } }
        // Rung when something changed: the globe is drawn while it moves, and otherwise only then.
        val wake = remember { Channel<Unit>(Channel.CONFLATED) }
        var drawing by remember { mutableStateOf<GlobusDrawing?>(null) }
        var caption by remember { mutableStateOf("") }
        val stations = globusStations(state.stations)
        LaunchedEffect(engine, state.home, stations, picked) {
            engine.show(state.home, stations, picked)
            caption = engine.caption
            wake.trySend(Unit)
        }
        LaunchedEffect(engine) {
            var last = 0L
            while(true) {
                val at = withFrameNanos { it }
                val seconds = if(last == 0L) 0.0 else (at - last) / 1e9
                last = at
                // Null once the pane has gone, and its globe with it.
                val (next, moving) = withContext(Dispatchers.Default) { runCatching { engine.next(seconds) }.getOrNull() } ?: break
                drawing = next
                if(!moving) { last = 0L; wake.receive() }
            }
        }
        // The light follows the clock: a minute's turn of the earth is a quarter of a degree.
        LaunchedEffect(engine) { while(true) { delay(30_000); wake.trySend(Unit) } }
        val said = when {
            caption.isEmpty() -> "Set your locator in Settings to see the paths"
            picked.isEmpty() && state.stations.isNotEmpty() -> "$caption · tap a station to see its path"
            else -> caption
        }
        val onPicked by rememberUpdatedState(onPick)
        val dp = LocalDensity.current.density.toDouble()
        Canvas(Modifier.weight(1f).fillMaxWidth().padding(4.dp).clipToBounds().testTag("globus-view").semantics { contentDescription = "Globus: $said" }
            .onSizeChanged { engine.resize(it.width / dp, it.height / dp); wake.trySend(Unit) }
            .pointerInput(engine, dp) {
                var lastTap = 0L
                awaitEachGesture {
                    val down = awaitFirstDown()
                    down.consume()
                    engine.grab(down.position.x / dp, down.position.y / dp)
                    var moved = false; var pinched = false; var up = down.uptimeMillis
                    try {
                        while(true) {
                            wake.trySend(Unit)
                            val event = awaitPointerEvent()
                            val fingers = event.changes.filter { it.pressed }
                            event.changes.forEach { it.consume() }
                            if(fingers.isEmpty()) { up = event.changes.first().uptimeMillis; break }
                            if(fingers.size > 1) {
                                if(!pinched) { pinched = true; engine.letGo() }
                                engine.zoom(event.calculateZoom().toDouble().coerceIn(0.2, 5.0))
                            } else if(!pinched) {
                                val at = fingers[0].position
                                if((at - down.position).getDistance() > viewConfiguration.touchSlop) moved = true
                                if(moved) engine.drag(at.x / dp, at.y / dp)
                            }
                        }
                    } finally { engine.letGo(); wake.trySend(Unit) }
                    if(!moved && !pinched) {
                        val call = engine.stationAt(down.position.x / dp, down.position.y / dp)
                        if(call.isNotEmpty()) onPicked(call)
                        else if(up - lastTap < viewConfiguration.doubleTapTimeoutMillis) engine.fit()
                        lastTap = up
                        wake.trySend(Unit)
                    }
                }
            }) {
            val shown = drawing ?: return@Canvas
            val n = shown.numbers
            scale(density, Offset.Zero) {
                drawCircle(OCEAN, n.radius, Offset(n.x, n.y))
                drawPath(shown.paths[GlobusNumbers.LAND], LAND)
                drawPath(shown.paths[GlobusNumbers.LAKES], OCEAN)
                // The sunlight over both, then the lines, which stay crisp at night.
                shown.light?.let { drawImage(it, dstSize = IntSize(it.width, it.height)) }
                for((section, look) in LINES) drawPath(shown.paths[section], look.first, style = Stroke(look.second, cap = StrokeCap.Round, join = StrokeJoin.Round))
                n.dots { at, kind ->
                    val radius = if(kind == 0) 3.5f else 5f
                    drawCircle(if(kind == 2) INK else RED, radius, at)
                    drawCircle(Color.White, radius, at, style = Stroke(1.2f))
                }
            }
        }
        Text(said, Modifier.fillMaxWidth().padding(start = 8.dp, end = 8.dp, bottom = 6.dp).testTag("globus-caption"), textAlign = TextAlign.Center,
            style = MaterialTheme.typography.labelMedium, maxLines = 2)
    }
}
