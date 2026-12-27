package org.ragtime.radio

import androidx.activity.compose.setContent
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test

/** Field desk's Tune Ant: there for a computer whose rig has a tuner, greyed with the reason while it won't start. No bench. */
class FieldDeskTest {
    @get:Rule val app=createAndroidComposeRule<MainActivity>()

    @Test fun tuneAntStartsTheComputersTuner() {
        val seated=RadioSnapshot(ready=true,rig=RigState(dial=14105000,band="20 m",canTune=true,hasTuner=true))
        var state by mutableStateOf(seated)
        var tuned=0
        app.runOnUiThread { app.activity.setContent { MaterialTheme { FieldStatus(state,onGear={},onDial={},onTune={ tuned++ }) } } }
        app.onNodeWithText("Tune Ant").assertIsEnabled().performClick()
        app.runOnIdle { assertEquals(1,tuned) }
        app.runOnUiThread { state=seated.copy(rig=seated.rig!!.copy(tunerRefusal="Not while transmitting")) }
        app.onNodeWithText("Tune Ant").assertIsNotEnabled()
        app.onNodeWithText("Tune Ant: Not while transmitting").assertExists()
        // A rig with no tuner, and Raggety on its own modem, have no such button.
        app.runOnUiThread { state=seated.copy(rig=seated.rig!!.copy(hasTuner=false)) }
        app.onNodeWithText("Tune Ant").assertDoesNotExist()
        app.onNodeWithTag("dial-button").assertExists()
        app.runOnUiThread { state=seated.copy(rig=null) }
        app.onNodeWithText("Tune Ant").assertDoesNotExist()
    }
}
