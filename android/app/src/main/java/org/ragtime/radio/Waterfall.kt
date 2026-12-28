package org.ragtime.radio

import android.graphics.Bitmap
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlin.math.roundToInt

/** The rows as a bitmap a pixel a step wide, for the canvas to stretch. */
private fun waterfallImage(rows:List<WaterfallRow>,height:Int):ImageBitmap? {
    val width=rows.lastOrNull()?.grey?.size ?: return null
    val pixels=WaterfallPicture.draw(rows,width,TimeLens(height))
    return Bitmap.createBitmap(pixels,width,height,Bitmap.Config.ARGB_8888).asImageBitmap()
}

/** What stands between the operator and a waterfall, or "" when nothing does. */
internal fun waterfallRefusal(state:RadioSnapshot):String = when {
    !state.connection.startsWith("Connected") -> "Connect to the computer in Settings to see its waterfall."
    state.waterfall==null -> "The Ragtime on the computer is from before the waterfall. Update it to see one here."
    !state.waterfall.on -> "To see the waterfall here, tick Enable Remote Waterfall on the computer, in Ragtime's Settings > Station."
    else -> ""
}

/**
 * The computer's waterfall through the Time Lens (docs/ANDROID.md, "The
 * waterfall"). onShow says when the tab opens and when it goes, since rows
 * are asked for only while it is there.
 */
@Composable
internal fun WaterfallPage(state:RadioSnapshot,rows:List<WaterfallRow>,topHz:Int,modifier:Modifier=Modifier,onShow:(Boolean)->Unit) {
    val show by rememberUpdatedState(onShow)
    DisposableEffect(Unit) { show(true);onDispose { show(false) } }
    val refusal=waterfallRefusal(state)
    if(refusal.isNotEmpty()) {
        Text(refusal,modifier.padding(16.dp).testTag("waterfall-refusal"),color=MaterialTheme.colorScheme.onSurfaceVariant)
        return
    }
    val waterfall=state.waterfall ?: return
    var tall by remember { mutableStateOf(0) }
    var image by remember { mutableStateOf<ImageBitmap?>(null) }
    LaunchedEffect(rows,tall) { if(tall>0)image=withContext(Dispatchers.Default) { waterfallImage(rows,tall) } }
    val measurer=rememberTextMeasurer()
    // Room for the frequencies above the picture.
    val gutter=with(LocalDensity.current) { GUTTER_DP.dp.roundToPx() }
    val ink=MaterialTheme.colorScheme.onSurfaceVariant
    val style=MaterialTheme.typography.labelSmall.copy(color=ink)
    val said=when {
        !waterfall.listening -> "No sound from the radio. ${waterfall.why}".trim()
        waterfall.source.isEmpty() -> "What the radio hears"
        else -> waterfall.source
    }
    Column(modifier.fillMaxSize().padding(start=8.dp,end=12.dp,top=8.dp)) {
        Canvas(Modifier.weight(1f).fillMaxWidth().testTag("waterfall").semantics { contentDescription="Waterfall, the last three minutes: $said" }
            // Never finer than needed: a thousand lines are plenty, and the phone's own scaling does the rest.
            .onSizeChanged { tall=(it.height-gutter).coerceIn(0,MAX_LINES) }) {
            val left=46.dp.toPx();val top=gutter.toFloat()
            val area=Size(size.width-left,size.height-top)
            if(area.width<=0||area.height<=0)return@Canvas
            // Behind it, what shows where there was no sound.
            drawRect(NO_SOUND,Offset(left,top),area)
            image?.let { drawImage(it,dstOffset=IntOffset(left.roundToInt(),top.roundToInt()),dstSize=IntSize(area.width.roundToInt(),area.height.roundToInt()),filterQuality=FilterQuality.Low) }
            // The bubble's rim, where the scale turns logarithmic.
            val lens=TimeLens(area.height.roundToInt())
            val rim=top+lens.rim.toFloat()
            drawLine(RIM,Offset(left,rim),Offset(left+area.width,rim),1.dp.toPx())
            for((age,name) in WaterfallPicture.marks(lens,18.dp.toPx().toDouble())) {
                val y=top+lens.y(age).toFloat()
                val text=measurer.measure(name,style)
                drawLine(ink,Offset(left-5.dp.toPx(),y),Offset(left,y),1.dp.toPx())
                // Right-justified against the ticks, and kept inside at both ends.
                drawText(text,topLeft=Offset(left-7.dp.toPx()-text.size.width,(y-text.size.height/2f).coerceIn(0f,size.height-text.size.height)))
            }
            for(khz in 0..topHz/1000) {
                val x=left+area.width*khz*1000/topHz
                val text=measurer.measure(if(khz*1000==topHz)"$khz kHz" else "$khz",style)
                drawLine(ink,Offset(x,top-4.dp.toPx()),Offset(x,top),1.dp.toPx())
                drawText(text,topLeft=Offset((x-text.size.width/2f).coerceAtMost(size.width-text.size.width),top-5.dp.toPx()-text.size.height))
            }
        }
        Text(said,Modifier.fillMaxWidth().padding(vertical=6.dp).testTag("waterfall-caption"),style=MaterialTheme.typography.labelMedium,color=ink,maxLines=2)
    }
}

private const val GUTTER_DP=22
private const val MAX_LINES=1024
private val NO_SOUND=Color(0xff20262e)
private val RIM=Color(0x99a9c8ff)
