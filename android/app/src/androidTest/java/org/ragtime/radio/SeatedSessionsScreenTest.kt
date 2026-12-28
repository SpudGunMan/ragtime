package org.ragtime.radio

import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import org.junit.After
import org.junit.Rule
import org.junit.Test

/** Settings > Sessions at a desktop played by hand (FakeDesk) inside the test. No bench. */
class SeatedSessionsScreenTest {
    @get:Rule val app=createAndroidComposeRule<MainActivity>()
    private fun model()=app.activity.radioModel
    private var desk:FakeDesk?=null
    @After fun leave() {
        app.runOnUiThread { model().forgetDesk("127.0.0.1",desk?.port ?: 0);model().connect(HostSettings(call="N0TEST",demo=true)) }
        app.waitUntil(10000) { model().demoActive }
        app.runOnUiThread { model().demoOff() }
        desk?.close()
    }
    private fun switchAt(at:FakeDesk):SemanticsNodeInteraction {
        desk=at
        app.runOnUiThread { model().connect(HostSettings(call="N0TEST",desk=true,deskHost="127.0.0.1",deskPort=at.port,code=FakeDesk.CODE)) }
        app.waitUntil(15000) { model().snapshot.connected }
        // First launch opens Settings by itself.
        if(app.onAllNodesWithTag("settings").fetchSemanticsNodes().isEmpty())app.onNodeWithContentDescription("Settings").performClick()
        app.onNodeWithTag("settings").performScrollToNode(hasTestTag("sessions-switch"))
        return app.onNodeWithTag("sessions-switch")
    }

    @Test fun theSwitchChangesTheComputersAcceptSessions() {
        val switch=switchAt(FakeDesk(sessions=true))
        switch.assertIsEnabled().assertIsOn().performClick()
        app.waitUntil(10000) { model().snapshot.sessions==false }
        switch.assertIsEnabled().assertIsOff().performClick()
        app.waitUntil(10000) { model().snapshot.sessions==true }
        switch.assertIsOn()
    }

    @Test fun aComputerFromBeforeTheSwitchSaysToUpdate() {
        switchAt(FakeDesk()).assertIsNotEnabled()
        app.onNodeWithText("Update Ragtime on the computer to change this from here.").assertExists()
    }
}
