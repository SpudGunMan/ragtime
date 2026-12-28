package org.ragtime.radio

import java.nio.ByteBuffer
import java.nio.ByteOrder
import org.json.JSONObject
import kotlin.math.exp
import kotlin.math.ln

/**
 * The computer's waterfall, when Raggety sits at a desktop Ragtime (its
 * snapshot's "waterfall"; docs/ANDROID.md, "The waterfall"): whether it
 * keeps one, whether sound is coming, from where, and why not. Null from a
 * desktop from before it, and for Raggety on its own modem, which has no sound.
 */
internal data class WaterfallState(val on:Boolean=false,val listening:Boolean=false,val source:String="",val why:String="") {
    companion object {
        fun parse(j:JSONObject?):WaterfallState? = j?.let { WaterfallState(it.optBoolean("on"),it.optBoolean("listening"),it.optString("source"),it.optString("why")) }
    }
}

/** A fifth of a second of the band: when, by the computer's clock, a grey for each step from 0 Hz up, and whether we were transmitting. */
internal class WaterfallRow(val ms:Long,val transmitting:Boolean,val grey:ByteArray)

/**
 * The rows held of the computer's last three minutes, and what to ask it
 * for next: those after the newest here (core's ear::BandHistory, whose
 * bytes these are). A run is one start of the desktop Ragtime: another
 * run's rows take these ones' place.
 */
internal class WaterfallRows {
    private var run=0L
    private var last=0L
    private val rows=ArrayDeque<WaterfallRow>()
    /** The top of the picture in Hz. */
    var topHz=4000; private set

    fun key()="w:$run:$last"
    fun list():List<WaterfallRow> = rows.toList()
    fun clear() { run=0;last=0;rows.clear() }

    /** An answer's rows, added. True when that changed what there is to show. */
    fun take(bytes:ByteArray):Boolean {
        if(bytes.size<HEADER||bytes[0].toInt()!=VERSION)return false
        val b=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        val steps=b.getShort(2).toInt() and 0xffff
        val top=b.getShort(4).toInt() and 0xffff
        val from=b.getInt(6).toLong() and 0xffffffffL
        val first=b.getInt(10).toLong() and 0xffffffffL
        val size=ROW_HEADER+steps
        if(steps==0||top==0||(bytes.size-HEADER)%size!=0)return false
        var changed=false
        if(from!=run) { changed=rows.isNotEmpty();rows.clear();run=from;last=0 }
        topHz=top
        for(i in 0 until (bytes.size-HEADER)/size) {
            val number=first+i
            if(number<=last)continue
            val at=HEADER+i*size
            rows.addLast(WaterfallRow(b.getInt(at).toLong() and 0xffffffffL,bytes[at+4].toInt() and TRANSMITTING!=0,bytes.copyOfRange(at+ROW_HEADER,at+size)))
            last=number;changed=true
        }
        while(rows.isNotEmpty()&&rows.first().ms+SPAN_MS<rows.last().ms)rows.removeFirst()
        return changed
    }

    companion object {
        const val VERSION=1
        const val HEADER=14
        const val ROW_HEADER=5
        const val TRANSMITTING=1
        const val SPAN_MS=180_000L
        const val ROW_MS=200L
    }
}

/**
 * When the rows cross the network: only while the Waterfall tab is open and
 * Raggety in sight, and only from a computer that keeps them (Jeff,
 * 2026-12-27). The computer sends none unasked, so what isn't asked for here
 * isn't sent. The worker steps it; the screen says what is showing.
 */
internal class WaterfallFeed {
    /** The Waterfall tab is the one open. */
    @Volatile var open=false
    /** Raggety is on the screen, and the screen on. */
    @Volatile var inSight=false
    val rows=WaterfallRows()
    /** The rows to show when that has changed, else null. */
    fun step(seat:Seat,kept:Boolean,now:Long):List<WaterfallRow>? =
        if(open&&inSight&&kept&&seat.waterfall(rows,now))rows.list() else null
}

/**
 * The Time Lens: the newest seconds on an even scale down the top quarter,
 * the bubble, and the rest of the span on a logarithmic one below it, the
 * two joined where they run at the same speed. That makes the bubble
 * span / e^(1/bubble - 1): 9 s of three minutes in a quarter.
 */
internal class TimeLens(val height:Int,val span:Double=WaterfallRows.SPAN_MS/1000.0,bubble:Double=0.25) {
    /** The bubble's foot, in pixels, and the age there, in seconds. */
    val rim=height*bubble
    val rimAge=span/exp(1/bubble-1)
    /** The age, in seconds, drawn at y pixels from the top. */
    fun age(y:Double)=if(y<=rim)y/rim*rimAge else rimAge*exp((y-rim)/rim)
    /** Where an age is drawn. */
    fun y(age:Double)=if(age<=rimAge)age/rimAge*rim else rim+rim*ln(age/rimAge)
}

/** The rows drawn through the lens, newest at the top. */
internal object WaterfallPicture {
    /**
     * width by lens.height pixels, ARGB: grey, our own transmissions in red,
     * and nothing at all (clear) where there was no sound. Where several rows
     * share a line the brightest wins, never their average, as in
     * Glissando's lens, so a short burst long ago still shows.
     */
    fun draw(rows:List<WaterfallRow>,width:Int,lens:TimeLens):IntArray {
        val out=IntArray(width*lens.height)
        if(rows.isEmpty())return out
        val newest=rows.last().ms
        val line=IntArray(width)
        // The newest row not wholly above the line.
        var top=rows.lastIndex
        for(y in 0 until lens.height) {
            val from=lens.age(y.toDouble())*1000;val to=lens.age(y+1.0)*1000
            while(top>=0&&foot(rows,top,newest)<=from)top--
            var i=top;var any=false;var ours=false
            while(i>=0&&newest-rows[i].ms<to) {
                val grey=rows[i].grey
                if(grey.size==width) {
                    if(!any)line.fill(0)
                    any=true;ours=ours||rows[i].transmitting
                    for(x in 0 until width) { val g=grey[x].toInt() and 0xff;if(g>line[x])line[x]=g }
                }
                i--
            }
            if(any)for(x in 0 until width)out[y*width+x]=if(ours)red(line[x]) else grey(line[x])
        }
        return out
    }
    /** How old the row is where it ends: at the row before it, or its own fifth of a second on when the sound had stopped. */
    private fun foot(rows:List<WaterfallRow>,i:Int,newest:Long):Long {
        val gap=if(i>0)rows[i].ms-rows[i-1].ms else WaterfallRows.ROW_MS
        return newest-rows[i].ms+if(gap<2*WaterfallRows.ROW_MS)gap else WaterfallRows.ROW_MS
    }
    private fun grey(g:Int)=0xff000000.toInt() or (g shl 16) or (g shl 8) or g
    private fun red(g:Int)=0xff000000.toInt() or ((70+g*2/3) shl 16) or ((g/3) shl 8) or (g/3)

    /** The ages marked beside the picture, thinned until there is room for each (gap pixels). */
    fun marks(lens:TimeLens,gap:Double):List<Pair<Double,String>> {
        val out=ArrayList<Pair<Double,String>>()
        // The ends first, then the round ages from the oldest: they are the furthest apart.
        for((age,name) in listOf(0.0 to "now",180.0 to "3 min",60.0 to "1 min",30.0 to "30 s",10.0 to "10 s",5.0 to "5 s",120.0 to "2 min",20.0 to "20 s",2.0 to "2 s"))
            if(age<=lens.span&&out.all { kotlin.math.abs(lens.y(it.first)-lens.y(age))>=gap })out+=age to name
        return out.sortedBy { it.first }
    }
}
