package org.ragtime.radio

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/** Settings > Sessions while Raggety sits at a computer (FakeDesk): the switch is the computer's Accept sessions. */
class SeatedSessionsTest {
    private fun seated(desk:FakeDesk,then:(state:()->RadioSnapshot,seat:Seat)->Unit) {
        val seat=RemoteSeat("127.0.0.1",desk.port,FakeDesk.CODE,"","","Pixel",{ _,_ -> })
        try {
            var status=""
            // As RadioModel publishes it: the seat's status is the snapshot's connection.
            fun state():RadioSnapshot {
                status=seat.step(System.currentTimeMillis()).status
                return seat.snapshotJson().let { if(it.isEmpty())RadioSnapshot() else RadioSnapshot.parse(it) }.copy(connection=status)
            }
            val end=System.currentTimeMillis()+5000
            while((!state().connected||seat.snapshotJson().isEmpty())&&System.currentTimeMillis()<end)Thread.sleep(20)
            assertEquals("Connected to AG7EW's Ragtime",status)
            then(::state,seat)
        } finally { seat.close() }
    }

    @Test fun theSwitchWorksFromAComputersSeat() {
        FakeDesk(sessions=true).use { desk -> seated(desk) { state,seat ->
            assertEquals("",sessionsRefusal(state()))
            assertEquals(true,state().sessions)
            assertTrue(seat.action("sessions","false"))
            assertEquals(false,state().sessions)
            // Off, it can be put on again.
            assertEquals("",sessionsRefusal(state()))
        } }
    }

    @Test fun aComputerFromBeforeTheSwitchSaysToUpdate() {
        FakeDesk().use { desk -> seated(desk) { state,_ -> assertTrue(sessionsRefusal(state()).contains("Update Ragtime")) } }
    }

    @Test fun withNoComputerItSaysToConnect() {
        for(status in listOf("Disconnected","Connecting to the computer","Reconnecting in 4 s","Not seated"))
            assertTrue(sessionsRefusal(RadioSnapshot(connection=status,sessions=true)).contains("connect to change it"))
    }
}
