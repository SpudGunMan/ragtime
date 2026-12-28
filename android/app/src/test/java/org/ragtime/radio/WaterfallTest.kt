package org.ragtime.radio

import kotlin.math.abs
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** The waterfall: the rows as the computer sends them, the Time Lens, the picture, and when rows are asked for. */
class WaterfallTest {
    private fun row(ms:Long,grey:Int=30,transmitting:Boolean=false,steps:Int=4)=WaterfallRow(ms,transmitting,ByteArray(steps) { grey.toByte() })
    private fun level(pixel:Int)=pixel and 0xff

    @Test fun rowsFollowOnAndAnotherRunTakesTheirPlace() {
        val rows=WaterfallRows()
        assertEquals("w:0:0",rows.key())
        assertTrue(rows.take(FakeDesk.rows(77,rows.key(),100)))
        assertEquals("w:77:100",rows.key())
        assertEquals(100,rows.list().size)
        // Nothing new, and only what is new.
        assertFalse(rows.take(FakeDesk.rows(77,rows.key(),100)))
        assertTrue(rows.take(FakeDesk.rows(77,rows.key(),103)))
        assertEquals(103,rows.list().size)
        assertEquals(103*200L,rows.list().last().ms)
        // An answer that overlaps what is here adds only what isn't.
        assertTrue(rows.take(FakeDesk.rows(77,"w:77:90",104)))
        assertEquals(104,rows.list().size)
        assertTrue(FakeDesk.rows(77,rows.key(),104).size==WaterfallRows.HEADER)
        // Three minutes and no more.
        rows.take(FakeDesk.rows(77,rows.key(),2000))
        assertTrue(rows.list().size in 899..901)
        assertTrue(rows.list().last().ms-rows.list().first().ms<=WaterfallRows.SPAN_MS)
        // The desktop started afresh: its rows, from its first.
        assertTrue(rows.take(FakeDesk.rows(78,rows.key(),5)))
        assertEquals(5,rows.list().size)
        assertEquals("w:78:5",rows.key())
    }

    @Test fun badBytesChangeNothing() {
        val rows=WaterfallRows()
        rows.take(FakeDesk.rows(77,rows.key(),10))
        val good=FakeDesk.rows(77,rows.key(),12)
        assertFalse(rows.take(ByteArray(0)))
        assertFalse(rows.take(good.copyOf(good.size-1)))
        assertFalse(rows.take(good.copyOf().also { it[0]=9 }))
        assertEquals("w:77:10",rows.key())
        assertEquals(10,rows.list().size)
    }

    @Test fun theLensHasABubbleInItsTopQuarterAndThreeMinutesBelow() {
        val lens=TimeLens(800)
        assertEquals(200.0,lens.rim,1e-9)
        assertEquals(8.96,lens.rimAge,0.01)
        assertEquals(0.0,lens.age(0.0),1e-9)
        assertEquals(180.0,lens.age(800.0),1e-6)
        // Even inside the bubble, and no jump or kink at its rim.
        assertEquals(lens.rimAge/2,lens.age(100.0),1e-9)
        assertEquals(lens.age(200.0)-lens.age(199.0),lens.age(201.0)-lens.age(200.0),0.001)
        // Logarithmic below: each step down multiplies the age by as much.
        assertEquals(lens.age(400.0)/lens.age(300.0),lens.age(700.0)/lens.age(600.0),1e-9)
        for(age in listOf(0.0,3.0,9.0,30.0,100.0,180.0))assertEquals(age,lens.age(lens.y(age)),1e-6)
    }

    @Test fun theBrightestRowOfALineWins() {
        // One bright row 150 s ago among dark ones, on a picture so short that a line there holds many rows.
        val rows=(0..900).map { row(it*200L,if(it==150)250 else 30) }
        val lens=TimeLens(60)
        val picture=WaterfallPicture.draw(rows,4,lens)
        val y=lens.y(150.0).toInt()
        assertTrue(lens.age(y+1.0)-lens.age(y.toDouble())>1)
        assertEquals(250,(y-1..y+1).maxOf { level(picture[it*4]) })
        assertEquals(30,level(picture[0]))
        // Every line of a full history is drawn.
        assertTrue(picture.all { it ushr 24==0xff })
    }

    @Test fun aStopInTheSoundIsClearAndOurOwnSendingRed() {
        // 40 s of sound, a stop of 60 s, then 20 s, the last 5 of them ours.
        val rows=(0 until 200).map { row(it*200L) }+(0 until 100).map { row(100_000+it*200L,transmitting=it>=75) }
        val lens=TimeLens(800)
        val picture=WaterfallPicture.draw(rows,4,lens)
        fun at(age:Double)=picture[lens.y(age).toInt()*4]
        val ours=at(2.0)
        assertTrue((ours shr 16 and 0xff)>2*level(ours))
        assertEquals(0xff1e1e1e.toInt(),at(12.0))
        assertEquals(0,at(50.0))
        assertEquals(0xff1e1e1e.toInt(),at(100.0))
        // Older than anything heard.
        assertEquals(0,at(170.0))
        // Nothing heard at all.
        assertTrue(WaterfallPicture.draw(emptyList(),4,lens).all { it==0 })
    }

    @Test fun unevenRowsLeaveNoSeams() {
        // Rows up to a tenth early or late still meet.
        val rows=(0..900).map { row(it*200L+(it%3)*20) }
        assertTrue(WaterfallPicture.draw(rows,4,TimeLens(1024)).take(4*250).all { it ushr 24==0xff })
    }

    @Test fun marksKeepTheirDistance() {
        val tall=WaterfallPicture.marks(TimeLens(1600),50.0)
        assertEquals(listOf("now","2 s","5 s","10 s","20 s","30 s","1 min","2 min","3 min"),tall.map { it.second })
        val lens=TimeLens(500)
        val short=WaterfallPicture.marks(lens,50.0)
        assertTrue(short.size in 4..8&&short.first().second=="now"&&short.last().second=="3 min")
        for((a,b) in short.zipWithNext())assertTrue(lens.y(b.first)-lens.y(a.first)>=50.0)
    }

    @Test fun refusalsSayWhatToDo() {
        val seated=RadioSnapshot(connection="Connected to AG7EW's Ragtime",waterfall=WaterfallState(on=true,listening=true))
        assertEquals("",waterfallRefusal(seated))
        assertTrue(waterfallRefusal(seated.copy(connection="Reconnecting in 4 s")).contains("Connect"))
        assertTrue(waterfallRefusal(seated.copy(waterfall=null)).contains("Update"))
        assertTrue(waterfallRefusal(seated.copy(waterfall=WaterfallState())).contains("Enable Remote Waterfall"))
    }

    /** A seat that counts the asks. */
    private class Counted:Seat {
        var asks=0
        override fun waterfall(rows:WaterfallRows,now:Long):Boolean { asks++;return true }
        override fun step(now:Long)=SeatState("Connected")
        override fun snapshotJson()=""
        override fun action(name:String,value:String)=true
        override fun pictureBytes(source:String)=ByteArray(0)
        override fun fileBytes(path:String)=ByteArray(0)
        override fun releaseSession() {}
        override fun disconnect() {}
        override fun close() {}
    }

    @Test fun rowsAreAskedForOnlyWhileTheTabIsShowing() {
        val feed=WaterfallFeed();val seat=Counted()
        for(open in listOf(false,true))for(inSight in listOf(false,true))for(kept in listOf(false,true)) {
            feed.open=open;feed.inSight=inSight;seat.asks=0
            val got=feed.step(seat,kept,1000)
            val showing=open&&inSight&&kept
            assertEquals(if(showing)1 else 0,seat.asks)
            assertEquals(showing,got!=null)
        }
    }

    /** The whole way over a socket: nothing asked with the tab shut, rows while it is open, none after, and the gap filled on coming back. */
    @Test fun nothingCrossesTheNetworkWithTheTabShut() {
        FakeDesk().use { desk->
            val seat=RemoteSeat("127.0.0.1",desk.port,FakeDesk.CODE,"","","Pixel",{ _,_ -> })
            val feed=WaterfallFeed().apply { inSight=true }
            var shown=emptyList<WaterfallRow>()
            fun work(ms:Long,until:()->Boolean={ false }) {
                val end=System.currentTimeMillis()+ms
                while(System.currentTimeMillis()<end&&!until()) {
                    val now=System.currentTimeMillis()
                    seat.step(now)
                    val kept=seat.snapshotJson().let { it.isNotEmpty()&&RadioSnapshot.parse(it).waterfall?.on==true }
                    feed.step(seat,kept,now)?.let { shown=it }
                    Thread.sleep(20)
                }
            }
            work(5000) { seat.snapshotJson().isNotEmpty() }
            work(700)
            assertTrue(desk.asked.isEmpty())
            feed.open=true
            work(5000) { shown.size>=300 }
            assertEquals("w:0:0",desk.asked.first())
            work(1200)
            // A row at a time: some five asks a second, no more.
            assertTrue(desk.asked.size in 3..10)
            assertTrue(abs(shown.last().ms/200-desk.newest())<=3)
            feed.open=false
            work(100)
            val asked=desk.asked.size;val had=shown.last().ms
            work(1200)
            assertEquals(asked,desk.asked.size)
            // Another app in front, or the screen off, is as good as shut.
            feed.open=true;feed.inSight=false
            work(500)
            assertEquals(asked,desk.asked.size)
            // Back: the rows since, with none missing between.
            feed.inSight=true
            work(5000) { shown.last().ms>had+1000 }
            assertTrue(shown.zipWithNext().all { (a,b) -> b.ms-a.ms==200L })
            seat.close()
        }
        FakeDesk(null).use { old->
            // A desktop from before the waterfall is never asked.
            val seat=RemoteSeat("127.0.0.1",old.port,FakeDesk.CODE,"","","Pixel",{ _,_ -> })
            val end=System.currentTimeMillis()+5000
            while(seat.snapshotJson().isEmpty()&&System.currentTimeMillis()<end) { seat.step(System.currentTimeMillis());Thread.sleep(20) }
            assertNull(RadioSnapshot.parse(seat.snapshotJson()).waterfall)
            seat.close()
        }
    }
}
