package org.ragtime.radio

import java.io.ByteArrayOutputStream
import java.net.InetAddress
import java.net.ServerSocket
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.Base64
import java.util.concurrent.CopyOnWriteArrayList
import org.json.JSONObject

/**
 * A desktop Ragtime with a waterfall, played by hand on a loopback port:
 * the seat's wire as core's client::SeatHost speaks it, and rows as
 * ear::BandHistory gives them. It pairs any phone that knows CODE, keeps
 * a new row every fifth of a second, and sends rows only when asked,
 * keeping each key asked for in asked. sessions is its Accept sessions,
 * which the sessions action changes; null is a desktop from before it.
 */
internal class FakeDesk(waterfall:JSONObject?=JSONObject().put("on",true).put("listening",true).put("source","Pretend radio").put("why",""),
                        sessions:Boolean?=null) : AutoCloseable {
    private val server=ServerSocket(0,4,InetAddress.getByName("127.0.0.1"))
    val port get()=server.localPort
    val asked=CopyOnWriteArrayList<String>()
    @Volatile var run=77L
    private val started=System.currentTimeMillis()-60_000
    /** The number of the newest row there is by now. */
    fun newest()=(System.currentTimeMillis()-started)/WaterfallRows.ROW_MS
    private val snapshot=JSONObject(SNAPSHOT).also { if(waterfall!=null)it.put("waterfall",waterfall);if(sessions!=null)it.put("sessions",sessions) }
    private val thread=Thread({ runCatching { while(true)server.accept().use { serve(it) } } },"fake-desk").apply { isDaemon=true;start() }

    private fun serve(socket:java.net.Socket) = runCatching {
        val out=socket.getOutputStream()
        fun send(message:JSONObject) { out.write((message.toString()+"\n").toByteArray());out.flush() }
        var rev=0
        val nonce="0123456789abcdef0123456789abcdef"
        send(JSONObject().put("t","hello").put("seat",1).put("program","Ragtime test").put("call","AG7EW").put("nonce",nonce).put("pairing",true))
        for(line in socket.getInputStream().bufferedReader().lineSequence()) {
            val m=JSONObject(line)
            when(m.getString("t")) {
                "pair" -> {
                    val theirs=m.getString("nonce")
                    val token=SeatWire.hmac(CODE,"token|$nonce|$theirs")
                    send(JSONObject().put("t","welcome").put("id","00112233aabbccdd").put("proof",SeatWire.hmac(token,"server|$theirs|$nonce")))
                    send(JSONObject().put("t","snap").put("rev",++rev).put("whole",true).put("snapshot",snapshot))
                }
                "get" -> {
                    val key=m.getString("key");asked+=key
                    val bytes=rows(run,key,newest())
                    var from=0
                    do {
                        val count=minOf(SeatWire.CHUNK,bytes.size-from)
                        send(JSONObject().put("t","bytes").put("id",m.getLong("id")).put("total",bytes.size).put("from",from)
                            .put("data",Base64.getEncoder().encodeToString(bytes.copyOfRange(from,from+count))).put("last",from+count>=bytes.size))
                        from+=count
                    } while(from<bytes.size)
                }
                "ping" -> send(JSONObject().put("t","pong"))
                "act" -> {
                    if(m.getString("name")=="sessions") {
                        snapshot.put("sessions",m.getString("value")=="true")
                        send(JSONObject().put("t","snap").put("rev",++rev).put("whole",true).put("snapshot",snapshot))
                    }
                    send(JSONObject().put("t","done").put("id",m.getLong("id")).put("ok",true).put("error",""))
                }
            }
        }
    }
    override fun close() { server.close();thread.interrupt() }

    companion object {
        const val CODE="123456"
        /** What the phone's snapshot must have, and no more. */
        const val SNAPSHOT="""{"ready":true,"ptt":false,"busy":false,"paused":false,"narrow":false,"dataUp":true,"mode":"","channel":"","peer":"",
            "active":false,"phase":0,"incoming":false,"sessionStatus":"","broadcast":[],"session":[],"stations":[]}"""
        /** The rows numbered 1 to newest that key lacks: a carrier at 1500 Hz over dark noise, and five seconds of ours, rows 200 to 224. */
        fun rows(run:Long,key:String,newest:Long,steps:Int=512):ByteArray {
            val (theirs,after)=key.removePrefix("w:").split(':').map { it.toLong() }
            val first=maxOf(if(theirs==run)after+1 else 1,newest-899)
            val out=ByteArrayOutputStream()
            out.write(ByteBuffer.allocate(WaterfallRows.HEADER).order(ByteOrder.LITTLE_ENDIAN).put(1).put(5).putShort(steps.toShort()).putShort(4000)
                .putInt(run.toInt()).putInt(first.toInt()).array())
            for(n in first..newest) {
                out.write(ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt((n*200).toInt()).array())
                out.write(if(n in 200..224)1 else 0)
                out.write(ByteArray(steps) { x -> (if(x*4000/steps in 1480..1520)230 else 24+((x*31+n*17)%12).toInt()).toByte() })
            }
            return out.toByteArray()
        }
    }
}
