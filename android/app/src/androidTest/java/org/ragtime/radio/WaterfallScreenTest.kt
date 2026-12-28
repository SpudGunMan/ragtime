package org.ragtime.radio

import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.MaterialTheme
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.toPixelMap
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.lifecycle.Lifecycle
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test

/** The Waterfall tab, on a desktop played by hand (FakeDesk) inside the test. No bench. */
class WaterfallScreenTest {
    @get:Rule val app=createAndroidComposeRule<MainActivity>()
    private fun model()=app.activity.radioModel
    private fun tab(name:String)=app.onNode(hasText(name) and hasClickAction())
    private var desk:FakeDesk?=null
    @After fun leave() {
        app.runOnUiThread { model().forgetDesk("127.0.0.1",desk?.port ?: 0);model().connect(HostSettings(call="N0TEST",demo=true)) }
        app.waitUntil(10000) { model().demoActive }
        app.runOnUiThread { model().demoOff() }
        desk?.close()
    }
    private fun seat(at:FakeDesk) {
        desk=at
        // A phone set up already: its Settings stay shut.
        app.runOnUiThread { model().connect(HostSettings(call="N0TEST",desk=true,deskHost="127.0.0.1",deskPort=at.port,code=FakeDesk.CODE)) }
        app.waitUntil(15000) { model().snapshot.connection.startsWith("Connected") }
        app.activityRule.scenario.recreate()
        app.waitForIdle()
    }

    @Test fun rowsComeOnlyWhileTheTabIsOnTheScreen() {
        val at=FakeDesk()
        seat(at)
        Thread.sleep(1000)
        assertTrue(at.asked.isEmpty())
        tab("Waterfall").performClick()
        app.waitUntil(10000) { model().waterfall.size>=300 }
        app.onNodeWithTag("waterfall").assertIsDisplayed()
        app.onNodeWithTag("waterfall-caption").assertTextEquals("Pretend radio")
        app.waitUntil(10000) { at.asked.size>=5 }
        // Every name in the bar is whole: the five shrink together to fit.
        for(name in listOf("Stations","Conversations","Field desk","Files","Waterfall"))tab(name).assertIsDisplayed()
        // The carrier at 1500 Hz stands out of the noise beside it.
        app.waitUntil(5000) {
            val picture=app.onNodeWithTag("waterfall").captureToImage();val map=picture.toPixelMap()
            val left=46*app.activity.resources.displayMetrics.density
            fun light(hz:Int)=(-2..2).maxOf { map[(left+(picture.width-left)*hz/4000).toInt()+it,picture.height/8].green }
            light(1500)>0.7f&&light(2500)<0.4f
        }

        // Another tab: no more asks.
        tab("Files").performClick()
        app.waitForIdle();Thread.sleep(400)
        var asked=at.asked.size
        Thread.sleep(1500)
        assertEquals(asked,at.asked.size)
        // Back on it, then Raggety out of sight, as with another app in front or the screen off.
        tab("Waterfall").performClick()
        app.waitUntil(10000) { at.asked.size>asked+2 }
        app.activityRule.scenario.moveToState(Lifecycle.State.CREATED)
        Thread.sleep(400)
        asked=at.asked.size
        Thread.sleep(1500)
        assertEquals(asked,at.asked.size)
        app.activityRule.scenario.moveToState(Lifecycle.State.RESUMED)
        app.waitUntil(10000) { at.asked.size>asked+2 }
    }

    @Test fun aModemOfOnesOwnHasNoWaterfall() {
        app.runOnUiThread { model().connect(HostSettings(call="N0TEST",demo=true)) }
        app.waitUntil(15000) { model().demoActive }
        app.activityRule.scenario.recreate()
        tab("Files").assertExists()
        tab("Waterfall").assertDoesNotExist()
    }

    @Test fun aComputerWithTheBoxOffSaysHowToTurnItOn() {
        val seated=RadioSnapshot(connection="Connected to AG7EW's Ragtime",waterfall=WaterfallState())
        app.runOnUiThread { app.activity.setContent { MaterialTheme { Column(Modifier.fillMaxSize()) { WaterfallPage(seated,emptyList(),4000) {} } } } }
        app.onNodeWithTag("waterfall-refusal").assertTextContains("Enable Remote Waterfall",substring=true)
        app.onNodeWithTag("waterfall").assertDoesNotExist()
    }
}
