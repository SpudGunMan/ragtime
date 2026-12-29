package org.ragtime.radio

import android.app.NotificationManager
import android.media.AudioManager
import android.os.ParcelFileDescriptor
import android.os.SystemClock
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.lifecycle.Lifecycle
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.Assert.*
import org.junit.Before
import org.junit.After
import org.junit.Rule
import org.junit.Test
import java.util.concurrent.CopyOnWriteArrayList

/**
 * Reading aloud with Raggety out of sight, on demo mode's net: no bench and
 * no modem. It listens to what goes to be read, not to the speaker, so a
 * device with no speech engine will do. It turns the device's ringer and
 * Do Not Disturb about, and puts them back.
 */
class ReadBackgroundTest {
    @get:Rule val app=createAndroidComposeRule<MainActivity>()
    private val instrumentation=InstrumentationRegistry.getInstrumentation()
    private val context=instrumentation.targetContext
    private val audio=context.getSystemService(AudioManager::class.java)
    private val notifications=context.getSystemService(NotificationManager::class.java)
    private val model by lazy { RadioRuntime.model(context) }
    private val read=CopyOnWriteArrayList<Utterance>()
    private var ringer=AudioManager.RINGER_MODE_NORMAL
    private var mode=ReadMode.Mine
    private var background=true

    private fun shell(command:String)=ParcelFileDescriptor.AutoCloseInputStream(instrumentation.uiAutomation.executeShellCommand(command)).use { it.readBytes() }
    private fun until(what:String,ms:Long=40000,done:()->Boolean) {
        val deadline=SystemClock.elapsedRealtime()+ms
        while(!done()) { if(SystemClock.elapsedRealtime()>deadline)fail("Waited for $what");SystemClock.sleep(100) }
    }
    private fun ring(to:Int) { audio.ringerMode=to;until("the ringer",5000) { audio.ringerMode==to } }
    private fun disturb(filter:Int) { notifications.setInterruptionFilter(filter);until("Do Not Disturb",5000) { notifications.currentInterruptionFilter==filter } }
    private fun answers()=model.snapshot.broadcast.count { !it.ours&&it.to==model.settings.call&&it.from=="W1QSO" }
    /** Asks W1QSO something and gives back what of its answer was read. */
    private fun ask(words:String):List<Utterance> {
        val before=answers()
        read.clear()
        app.runOnUiThread { model.action("broadcast","@W1QSO $words") }
        until("W1QSO's answer to $words") { answers()>before }
        // Read in the same step that brought it.
        SystemClock.sleep(500)
        return read.filter { it.call=="W1QSO" }
    }

    @Before fun begin() {
        shell("cmd notification allow_dnd ${context.packageName}")
        until("leave to set Do Not Disturb",5000) { notifications.isNotificationPolicyAccessGranted }
        ringer=audio.ringerMode;mode=model.readMode;background=model.readInBackground
        disturb(NotificationManager.INTERRUPTION_FILTER_ALL);ring(AudioManager.RINGER_MODE_NORMAL)
        app.runOnUiThread {
            model.onRead={ read+=it }
            model.chooseReadMode(ReadMode.Mine);model.setReadBackground(true)
            model.connect(HostSettings(call=model.settings.call.ifEmpty { "N0DEMO" },demo=true))
        }
        until("the demo's net") { model.demoActive&&model.snapshot.ready&&model.snapshot.dataUp&&model.snapshot.stations.any { it.call=="W1QSO" } }
    }
    @After fun end() {
        app.activityRule.scenario.moveToState(Lifecycle.State.RESUMED)
        app.runOnUiThread { model.onRead={};model.chooseReadMode(mode);model.setReadBackground(background);model.demoOff() }
        notifications.setInterruptionFilter(NotificationManager.INTERRUPTION_FILTER_ALL)
        audio.ringerMode=ringer
        shell("cmd notification disallow_dnd ${context.packageName}")
    }

    @Test fun thePhonesSilenceHoldsInTheBackgroundOnly() {
        ring(AudioManager.RINGER_MODE_SILENT)
        assertEquals("On the screen a silent phone still reads",1,ask("on the screen").size)

        app.activityRule.scenario.moveToState(Lifecycle.State.CREATED)
        assertTrue("Out of sight on silent",ask("on silent").isEmpty())
        // Each line goes by the phone as it is then.
        ring(AudioManager.RINGER_MODE_NORMAL)
        val back=ask("ringer back on")
        assertEquals("Only the new answer, not the one held back",1,back.size)
        assertTrue("and it says whose it is",back[0].announce)
        // Vibrate, or silent on a device that can't.
        audio.ringerMode=AudioManager.RINGER_MODE_VIBRATE
        until("vibrate",5000) { audio.ringerMode!=AudioManager.RINGER_MODE_NORMAL }
        assertTrue("Out of sight on vibrate",ask("on vibrate").isEmpty())
        ring(AudioManager.RINGER_MODE_NORMAL)
        disturb(NotificationManager.INTERRUPTION_FILTER_PRIORITY)
        assertTrue("Out of sight in Do Not Disturb",ask("not to be disturbed").isEmpty())
        disturb(NotificationManager.INTERRUPTION_FILTER_ALL)
        assertEquals(1,ask("all clear").size)
    }

    @Test fun theSwitchHoldsInTheBackgroundOnly() {
        app.onNodeWithContentDescription("Settings").performClick()
        app.onNodeWithTag("settings").performScrollToNode(hasTestTag("read-background-switch"))
        app.onNodeWithTag("read-background-switch").performScrollTo().assertIsOn().performClick()
        app.waitUntil(5000) { !model.readInBackground }
        app.onNodeWithTag("read-background-switch").assertIsOff()
        app.onNodeWithText("Off: Raggety reads only while it is on the screen.").assertExists()
        assertFalse("It is kept",context.getSharedPreferences("radio",0).getBoolean("readBackground",true))
        assertEquals("On the screen it still reads",1,ask("switch off, on the screen").size)

        app.activityRule.scenario.moveToState(Lifecycle.State.CREATED)
        assertTrue("Out of sight with the switch off",ask("switch off").isEmpty())
        app.runOnUiThread { model.setReadBackground(true) }
        assertEquals("Out of sight with it on",1,ask("switch on").size)
        app.activityRule.scenario.moveToState(Lifecycle.State.RESUMED)

        // With reading off altogether there is nothing for it to switch.
        app.runOnUiThread { model.chooseReadMode(ReadMode.Off) }
        app.onNodeWithTag("settings").performScrollToNode(hasTestTag("read-background-switch"))
        app.onNodeWithTag("read-background-switch").assertIsNotEnabled()
    }

    /** A line being said stops when the phone is silenced or Raggety is left, and goes on when it is only turned. */
    @Test fun aLineBeingSaidStopsToo() {
        val long="This is a long line, said for the test. ".repeat(20)
        fun say() { app.runOnUiThread { model.readBack(long) };SystemClock.sleep(1500) }
        app.runOnUiThread { model.readBack("Ready.") }
        val up=SystemClock.elapsedRealtime()+15000
        while(!model.speaking&&SystemClock.elapsedRealtime()<up)SystemClock.sleep(50)
        org.junit.Assume.assumeTrue("A speech engine on this device",model.speaking)

        say();assertTrue(model.speaking)
        app.activityRule.scenario.recreate();SystemClock.sleep(500)
        assertTrue("Turned on its side, it goes on",model.speaking)
        app.activityRule.scenario.moveToState(Lifecycle.State.CREATED);SystemClock.sleep(500)
        assertTrue("Left, with the ringer on, it goes on",model.speaking)
        ring(AudioManager.RINGER_MODE_SILENT)
        until("the line to stop on silent",3000) { !model.speaking }
        ring(AudioManager.RINGER_MODE_NORMAL)
        app.activityRule.scenario.moveToState(Lifecycle.State.RESUMED)

        app.runOnUiThread { model.setReadBackground(false) }
        say();assertTrue(model.speaking)
        app.activityRule.scenario.moveToState(Lifecycle.State.CREATED)
        until("the line to stop on leaving",3000) { !model.speaking }
    }
}
