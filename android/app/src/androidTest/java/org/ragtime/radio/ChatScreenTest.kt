package org.ragtime.radio

import android.content.pm.ActivityInfo
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test

/**
 * What the conversations and Stations show and do beside the words, on demo
 * mode's net: no bench and no modem. The press and hold menu with a ping, a
 * reaction and a reply; the badges and both clocks; and Globus in its frame,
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
        if(app.onAllNodesWithTag("demo-switch").fetchSemanticsNodes().isNotEmpty()) {
            androidx.test.espresso.Espresso.pressBack()
            app.waitUntil(5000) { app.onAllNodesWithTag("demo-switch").fetchSemanticsNodes().isEmpty() }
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
        } finally {
            app.runOnUiThread { model.demoOff() }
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
            fun list()=app.onNode(hasText("K7QTH") and hasClickAction()).fetchSemanticsNode().boundsInRoot
            fun frame()=app.onNodeWithTag("globus").fetchSemanticsNode().boundsInRoot
            app.runOnUiThread { app.activity.requestedOrientation=ActivityInfo.SCREEN_ORIENTATION_PORTRAIT }
            app.waitUntil(10000) { app.activity.resources.configuration.orientation==android.content.res.Configuration.ORIENTATION_PORTRAIT }
            assertTrue("Under the list",frame().top>=list().top)

            // A station tapped in the list has its path on the globe once its sheet is put away.
            app.onNode(hasText("K7QTH") and hasClickAction()).performClick()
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
