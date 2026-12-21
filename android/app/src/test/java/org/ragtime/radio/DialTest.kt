package org.ragtime.radio

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** The desktop's hot frequencies on the phone, and a frequency typed there. */
class DialTest {
    @Test fun writesMegahertzAsTheDesktopDoes() {
        assertEquals("14.105", Dial.mhz(14105000))
        assertEquals("7.110", Dial.mhz(7110000))
        assertEquals("5.3465", Dial.mhz(5346500))
        assertEquals("14.000", Dial.mhz(14000000))
        assertEquals("14.105001", Dial.mhz(14105001))
        assertEquals("0.475", Dial.mhz(475000))
    }

    @Test fun readsWhatIsTyped() {
        for(same in listOf("7.11", "7.110", " 7,110 ", "7110", "7110.0", "7110000")) assertEquals(same, 7110000L, Dial.typed(same))
        assertEquals(5346500L, Dial.typed("5.3465"))
        assertEquals(14000000L, Dial.typed("14."))
        assertEquals(475000L, Dial.typed(".475"))
        for(none in listOf("", " ", ".", "7.1.1", "7 110", "-7.1", "7.1e3", "MHz", "0", "0.05", "99999999999", "123456789012345678")) assertNull(none, Dial.typed(none))
    }

    @Test fun readsTheDesktopsList() {
        assertNull("An older desktop gives none", HotList.parse(null))
        val hot = HotList.parse(JSONObject("""{"entries":[{"hz":7110000,"band":"40 m","width":"500 Hz","note":"home"},
            {"hz":14110000,"band":"20 m","width":"wide","note":""},{"hz":18106000,"band":"17 m","width":"","note":""}],
            "problems":["line 4: \"7 066\" is no frequency in MHz"],"text":"7.110 500 # home\n14.110 wide\n18.106\n7 066\n"}"""))!!
        assertEquals(listOf("7110000 500 Hz", "14110000 wide", "18106000"), hot.rows.map { it.pick })
        assertEquals("home", hot.rows[0].note)
        assertEquals(1, hot.problems.size)
        assertTrue(hot.text.endsWith("7 066\n"))
    }

    @Test fun addsWhereTheRigIs() {
        assertEquals("7.110 500\n14.105 wide\n", HotList(text = "7.110 500\n").with(14105000, false))
        assertEquals("# mine\n7.066 500\n", HotList(text = "# mine").with(7066000, true))
        assertEquals("7.066 500\n", HotList().with(7066000, true))
    }
}
