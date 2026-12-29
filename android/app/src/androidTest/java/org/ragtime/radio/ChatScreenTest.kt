package org.ragtime.radio

import android.content.pm.ActivityInfo
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test

/**
 * What the conversations and Stations show and do beside the words, on demo
 * mode's net: no bench and no modem. A ping from a station's sheet; the
 * press and hold menu with a ping, a
 * reaction and a reply; the badges and both clocks; Settings > Sessions off; and Globus in its frame,
 * under the list or beside it.
 */
class ChatScreenTest {
    @get:Rule val app=createAndroidComposeRule<MainActivity>()
    private val model get()=app.activity.radioModel
    private fun tab(name:String)=app.onNode(hasText(name) and isSelectable())
    private fun startDemo() {
        app.runOnUiThread { model.connect(HostSettings(call=model.settings.call,demo=true)) }
        app.waitUntil(20000) { model.demoActive&&model.snapshot.ready&&model.snapshot.dataUp }
        // First launch opens Settings by itself: out of the way.
        if(app.onAllNodesWithTag("settings").fetchSemanticsNodes().isNotEmpty()) {
            androidx.test.espresso.Espresso.pressBack()
            app.waitUntil(5000) { app.onAllNodesWithTag("settings").fetchSemanticsNodes().isEmpty() }
        }
        app.waitUntil(60000) { model.snapshot.stations.size>=4&&model.snapshot.broadcast.any { it.from=="K7QTH"&&it.kind==0 } }
    }
    private fun kay()=model.snapshot.broadcast.last { it.from=="K7QTH"&&it.kind==0 }
    /** K7QTH's last line, held until its menu opens: a line heard meanwhile may scroll it. */
    private fun openMenu() {
        app.waitUntil(20000) {
            app.onNode(hasScrollToNodeAction()).performScrollToNode(hasText(kay().text))
            app.onAllNodesWithText(kay().text).onLast().performTouchInput { longClick() }
            app.onAllNodesWithTag("menu-reply").fetchSemanticsNodes().isNotEmpty()
        }
    }

    @Test fun aPressAndHoldAsksForASessionRepliesPingsAndReacts() {
        try {
            startDemo()
            tab("Conversations").performClick()
            app.onNode(hasText("Session") and hasClickAction()).assertExists()
            app.onNodeWithText("Ragchew").assertDoesNotExist()

            openMenu()
            app.onNodeWithText("Request session").assertIsEnabled()
            app.onNodeWithText("Ping station").assertIsEnabled()
            app.onNodeWithText("@reply").performClick()
            app.onNode(hasSetTextAction() and hasText("@K7QTH ",substring=true)).assertExists()

            openMenu()
            app.onNodeWithTag("menu-ping").performClick()
            app.waitUntil(40000) { model.snapshot.broadcast.any { it.ours&&it.kind==3&&it.text.startsWith("Pong from K7QTH") } }
            app.waitUntil(5000) { app.onAllNodesWithTag("net-line").fetchSemanticsNodes().isNotEmpty() }

            openMenu()
            app.onNodeWithTag("menu-react").performClick()
            app.onNodeWithTag("react-1").performClick()
            app.waitUntil(10000) { kay().reactions.any { it.code==1&&it.mine } }
            app.onNode(hasScrollToNodeAction()).performScrollToNode(hasText(kay().text))
            app.onNodeWithTag("reaction-1").assertExists()

            // Both clocks, and our own line's badge once its station has it.
            assertTrue(app.onAllNodesWithTag("local-time").fetchSemanticsNodes().isNotEmpty())
            app.runOnUiThread { model.action("broadcast","@W1QSO how do you hear me") }
            app.waitUntil(40000) { app.onAllNodesWithText("Acknowledged by W1QSO").fetchSemanticsNodes().isNotEmpty() }
            assertTrue(app.onAllNodesWithTag("badge-acknowledged",useUnmergedTree=true).fetchSemanticsNodes().isNotEmpty())

            // A press and hold on it sends it again: the same row, acknowledged again.
            fun ours()=model.snapshot.broadcast.last { it.ours&&it.text.contains("how do you hear me") }
            app.waitUntil(20000) {
                app.onNode(hasScrollToNodeAction()).performScrollToNode(hasText("how do you hear me",substring=true))
                app.onAllNodes(hasTestTag("message") and hasAnyDescendant(hasText("how do you hear me",substring=true)),useUnmergedTree=true).onLast().performTouchInput { longClick() }
                app.onAllNodesWithTag("menu-resend").fetchSemanticsNodes().isNotEmpty()
            }
            val id=ours().id
            app.onNodeWithTag("menu-resend").performClick()
            app.waitUntil(10000) { !ours().canResend }
            app.waitUntil(40000) { ours().id==id&&ours().canResend&&ours().badge=="acknowledged" }
        } finally {
            app.runOnUiThread { model.demoOff() }
        }
    }

    /** Ping station on a station's sheet: the sheet stays, and shows the Pong; its row is in Broadcast as any ping's is. */
    @Test fun aStationIsPingedFromItsSheet() {
        try {
            startDemo()
            tab("Stations").performClick()
            app.onNode(hasScrollToNodeAction()).performScrollToNode(hasText("K7QTH") and hasClickAction())
            app.onNode(hasText("K7QTH") and hasClickAction()).performClick()
            app.onNodeWithTag("station-ping-answer").assertDoesNotExist()
            app.onNodeWithTag("station-ping").assertTextEquals("Ping station").assertIsEnabled().performClick()
            app.waitUntil(40000) { app.onAllNodes(hasTestTag("station-ping-answer") and hasText("Pong from K7QTH",substring=true)).fetchSemanticsNodes().isNotEmpty() }
            app.onNodeWithTag("station-ping-answer").assertIsDisplayed()
            assertEquals(1,model.snapshot.broadcast.count { it.ours&&it.kind==3&&it.to=="K7QTH" })
            // Answered, it can go again.
            app.onNodeWithTag("station-ping").assertIsEnabled()
            androidx.test.espresso.Espresso.pressBack()
            app.onNodeWithTag("station-ping").assertDoesNotExist()
        } finally {
            app.runOnUiThread { model.demoOff() }
        }
    }

    /** Settings > Sessions off: no button, no menu item and no Call for one; Broadcast as before; and all back with it on. */
    @Test fun sessionsOffOffersNone() {
        fun setSessions(on:Boolean) {
            app.onNodeWithContentDescription("Settings").performClick()
            app.onNodeWithTag("settings").performScrollToNode(hasTestTag("sessions-switch"))
            app.onNodeWithTag("sessions-switch").performClick()
            app.waitUntil(5000) { model.sessionsOn==on&&model.snapshot.sessions==on }
            androidx.test.espresso.Espresso.pressBack()
            app.waitUntil(5000) { app.onAllNodesWithTag("settings").fetchSemanticsNodes().isEmpty() }
        }
        val was=model.sessionsOn
        try {
            app.runOnUiThread { model.setSessions(true) }
            startDemo()
            setSessions(false)
            tab("Conversations").performClick()
            app.onNodeWithText("Session").assertDoesNotExist()
            openMenu()
            app.onNodeWithTag("menu-session").assertDoesNotExist()
            app.onNodeWithTag("menu-ping").assertExists()
            androidx.test.espresso.Espresso.pressBack()
            tab("Stations").performClick()
            app.onNodeWithText("Call station").assertDoesNotExist()
            app.onNode(hasScrollToNodeAction()).performScrollToNode(hasText("K7QTH") and hasClickAction())
            app.onNode(hasText("K7QTH") and hasClickAction()).performClick()
            app.onNodeWithText("Sessions are off in Settings.").assertExists()
            app.onNodeWithText("Call K7QTH").assertDoesNotExist()
            androidx.test.espresso.Espresso.pressBack()
            // Remembered: the next connection starts with none.
            app.runOnUiThread { model.demoOff() }
            app.waitUntil(10000) { !model.demoActive }
            startDemo()
            assertEquals(false,model.snapshot.sessions)
            setSessions(true)
            app.onNodeWithText("Call station").assertExists()
            tab("Conversations").performClick()
            app.onNode(hasText("Session") and hasClickAction()).assertExists()
        } finally {
            app.runOnUiThread { model.setSessions(was);model.demoOff() }
        }
    }

    @Test fun globusSitsUnderTheStationsOrBesideThem() {
        val was=model.globusOn
        try {
            app.runOnUiThread { model.showGlobus(false) }
            startDemo()
            tab("Stations").performClick()
            app.onNodeWithTag("globus").assertDoesNotExist()
            app.onNodeWithTag("globus-toggle").assertIsOff().performClick()
            app.onNodeWithTag("globus-view").assertExists()
            // Half the height is the globe's: the row may be a scroll away.
            fun row():SemanticsNodeInteraction { app.onNode(hasScrollToNodeAction()).performScrollToNode(hasText("K7QTH") and hasClickAction());return app.onNode(hasText("K7QTH") and hasClickAction()) }
            fun list()=app.onNode(hasScrollToNodeAction()).fetchSemanticsNode().boundsInRoot
            fun frame()=app.onNodeWithTag("globus").fetchSemanticsNode().boundsInRoot
            app.runOnUiThread { app.activity.requestedOrientation=ActivityInfo.SCREEN_ORIENTATION_PORTRAIT }
            app.waitUntil(10000) { app.activity.resources.configuration.orientation==android.content.res.Configuration.ORIENTATION_PORTRAIT }
            assertTrue("Under the list",frame().top>=list().bottom-1)
            assertTrue("The list keeps room",list().height>=80)

            // A station tapped in the list has its path on the globe once its sheet is put away.
            row().performClick()
            androidx.test.espresso.Espresso.pressBack()
            app.waitUntil(10000) { app.onAllNodes(hasTestTag("globus-caption") and hasText("K7QTH",substring=true)).fetchSemanticsNodes().isNotEmpty() }
            app.onNodeWithTag("globus-view").performTouchInput { swipeLeft();pinch(center-androidx.compose.ui.geometry.Offset(40f,0f),center-androidx.compose.ui.geometry.Offset(160f,0f),
                center+androidx.compose.ui.geometry.Offset(40f,0f),center+androidx.compose.ui.geometry.Offset(160f,0f));doubleClick(topLeft+androidx.compose.ui.geometry.Offset(12f,12f)) }

            app.runOnUiThread { app.activity.requestedOrientation=ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE }
            app.waitUntil(10000) { app.activity.resources.configuration.orientation==android.content.res.Configuration.ORIENTATION_LANDSCAPE }
            app.waitUntil(10000) { app.onAllNodesWithTag("globus").fetchSemanticsNodes().isNotEmpty() }
            val toggle=app.onNodeWithTag("globus-toggle").assertIsOn().fetchSemanticsNode().boundsInRoot
            assertTrue("Beside the list",frame().left>=toggle.right-1)
            // Put away, the list has the room again.
            app.onNodeWithTag("globus-toggle").performClick()
            app.onNodeWithTag("globus").assertDoesNotExist()
        } finally {
            app.runOnUiThread { model.showGlobus(was);model.demoOff();app.activity.requestedOrientation=ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED }
        }
    }
}
