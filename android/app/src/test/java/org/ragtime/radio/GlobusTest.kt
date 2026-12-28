package org.ragtime.radio

import android.content.SharedPreferences
import androidx.compose.ui.geometry.Offset
import org.junit.Assert.*
import org.junit.Test

/** Globus's frames as the engines write them (tests/android/AndroidGlobusTest.cpp checks the writing). */
class GlobusTest {
    @Test fun aFrameIsReadInPlace() {
        val n = GlobusNumbers(floatArrayOf(180f, 150f, 140f,
            2f, 3f, 1f, 2f, 3f, 4f, 5f, 6f, 2f, 7f, 8f, 9f, 10f,    // land: a run of three points and one of two
            0f, 0f, 0f, 0f, 0f, 0f,                                // lakes to shores
            1f, 1f, 11f, 12f,                                      // the path
            2f, 20f, 21f, 0f, 30f, 31f, 2f))                       // a station and home
        assertEquals(180f, n.x); assertEquals(150f, n.y); assertEquals(140f, n.radius)
        fun read(section: Int) = mutableListOf<List<Offset>>().also { all -> n.runs(section) { point, count -> all += (0 until count).map(point) } }
        assertEquals(listOf(listOf(Offset(1f, 2f), Offset(3f, 4f), Offset(5f, 6f)), listOf(Offset(7f, 8f), Offset(9f, 10f))), read(GlobusNumbers.LAND))
        for(empty in GlobusNumbers.LAKES..GlobusNumbers.SHORES) assertTrue(read(empty).isEmpty())
        assertEquals(listOf(listOf(Offset(11f, 12f))), read(GlobusNumbers.PATH))
        val dots = mutableListOf<Pair<Offset, Int>>()
        n.dots { at, kind -> dots += at to kind }
        assertEquals(listOf(Offset(20f, 21f) to 0, Offset(30f, 31f) to 2), dots)
    }

    @Test fun stationsWithNoSquareAreLeftOut() {
        fun station(call: String, locator: String) = StationRow(call, "", "", "", "", locator)
        assertEquals("W1QSO\tFN42\nK7QTH\tCN87", globusStations(listOf(station("W1QSO", "FN42"), station("N0GRID", ""), station("K7QTH", "CN87"))))
        assertEquals("", globusStations(emptyList()))
    }

    @Test fun globusShowsUntilItsBoxIsUnticked() {
        val saved = mutableMapOf<String, Any>()
        val preferences = java.lang.reflect.Proxy.newProxyInstance(SharedPreferences::class.java.classLoader, arrayOf(SharedPreferences::class.java)) { _, method, args ->
            check(method.name == "getBoolean")
            saved[args[0] as String] ?: args[1]
        } as SharedPreferences
        assertTrue(globusShown(preferences))
        // As it was left, either way.
        saved["globus"] = false
        assertFalse(globusShown(preferences))
        saved["globus"] = true
        assertTrue(globusShown(preferences))
    }
}
