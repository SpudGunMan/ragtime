package org.ragtime.radio

import org.junit.Assert.*
import org.junit.Test
import java.util.Locale
import java.util.TimeZone

/** What stands beside a line's words: its times, its badge, its reactions and its menu. */
class MessageLookTest {
    private fun line(from: String = "K7QTH", ours: Boolean = false, to: String = "", state: String = "", kind: Int = 0, badge: String = "",
        holders: List<String> = emptyList(), wanting: List<String> = emptyList(), canReact: Boolean = !ours) =
        ChatRow(1, from, "hello", to, ours, 0, state, kind, badge = badge, holders = holders, wanting = wanting, canReact = canReact)
    private val palette = listOf(ReactionKind(1, "\uD83D\uDC4D", "thumbs up", false), ReactionKind(13, "73", "best regards", true))
    private val net = RadioSnapshot(ready = true, dataUp = true, palette = palette,
        stations = listOf(StationRow("K7QTH", "CN87", "● QRV", "just now", "+3 dB", "CN87"), StationRow("W1QSO", "FN42", "● QSO w/ KC2G", "just now", "+3 dB", "FN42", "in a session")))

    @Test fun aLineHasBothClocks() {
        val pacific = TimeZone.getTimeZone("America/Los_Angeles")
        val at = 1798410960000L // 2026-12-27 22:36 UTC
        assertEquals("22:36 UTC", LineTime.utc(at))
        assertEquals("14:36 PST", LineTime.local(at, pacific, Locale.US, true))
        assertTrue(LineTime.local(at, pacific, Locale.US, false).matches(Regex("2:36.PM PST")))
        // Summer time, by the line's own date and not today's.
        assertEquals("15:36 PDT", LineTime.local(at - 180L * 86400_000, pacific, Locale.US, true))
    }

    @Test fun eachBadgeTheEnginesNameIsKnownAndSaid() {
        val names = listOf("queued", "sending", "on-hold", "sent", "acknowledged", "not-sent", "cancelled", "awaiting", "sealed", "repairing", "held", "mismatch", "delivered", "not-delivered")
        assertEquals(names, Badge.entries.map { it.key })
        for(name in names) assertTrue(Badge.of(line(ours = true, badge = name))!!.words(line(ours = true, badge = name)).isNotEmpty())
        assertNull(Badge.of(line()))
        assertNull(Badge.of(line(badge = "one of tomorrow's")))
        fun said(row: ChatRow) = Badge.of(row)!!.words(row)
        assertEquals("Acknowledged by W1QSO", said(line("N0DEMO", true, "W1QSO", "Acknowledged", badge = "acknowledged")))
        assertEquals("Sealed by K7QTH", said(line(badge = "sealed")))
        assertEquals("Sealed, no repair asked for", said(line("N0DEMO", true, badge = "sealed")))
        assertEquals("Held by W1QSO, F5QRN", said(line("N0DEMO", true, badge = "held", holders = listOf("W1QSO", "F5QRN"))))
        assertEquals("Acknowledged by W1QSO, and sealed", said(line("N0DEMO", true, "W1QSO", badge = "held")))
        assertEquals("Going again for F5QRN", said(line("N0DEMO", true, badge = "repairing", wanting = listOf("F5QRN"))))
        assertEquals("Doesn't match K7QTH's seal", said(line(badge = "mismatch")))
    }

    @Test fun anOlderDesktopsStatesStillGetTheirBadges() {
        assertEquals(Badge.Sent, Badge.of(line(ours = true, state = "Sent")))
        assertEquals(Badge.NotSent, Badge.of(line(ours = true, state = "Not sent")))
        assertEquals(Badge.OnHold, Badge.of(line(ours = true, state = "Waiting for the session to go idle")))
        assertEquals(Badge.Delivered, Badge.of(line(ours = true, state = "Delivered")))
        assertNull("another language's words stand as they are", Badge.of(line(ours = true, state = "Envoyé")))
        assertNull("a file's outcome is no badge", Badge.of(line(ours = true, state = "Sent", kind = 1)))
    }

    @Test fun onlyTalkIsFullSize() {
        assertTrue(line().isChat)
        assertTrue("a file, a picture or a voice clip", line(kind = 1).isChat)
        for(kind in 3..5) assertFalse(line(kind = kind).isChat)
    }

    @Test fun theMenuOffersWhatCanBeDoneNow() {
        val menu = LineMenu.of(line(), net)!!
        assertEquals(LineMenu("K7QTH", "Request session", true, "Ping station", true, true), menu)
        // Ours, a rule and a sender nobody could answer have none.
        assertNull(LineMenu.of(line("N0DEMO", ours = true), net))
        assertNull(LineMenu.of(line(kind = 2), net))
        for(nobody in listOf("", "#a1b2c3", "QST")) assertNull(LineMenu.of(line(nobody), net))
        // One in a session can't be pinged, and says so.
        val busy = LineMenu.of(line("W1QSO"), net)!!
        assertEquals("Ping station (in a session)", busy.ping)
        assertFalse(busy.canPing)
        // In a session ourselves: with the sender, it opens; with another, neither a call nor a ping.
        val session = net.copy(active = true, phase = 2, peer = "K7QTH", stations = emptyList())
        assertEquals("Open session", LineMenu.of(line(), session)!!.session)
        assertTrue(LineMenu.of(line(), session)!!.canSession)
        assertFalse(LineMenu.of(line("F5QRN"), session)!!.canSession)
        assertEquals("Ping station (our session holds D2G)", LineMenu.of(line("F5QRN"), session)!!.ping)
        // Sessions off in Settings: none to request, and the one we are still in opens.
        assertEquals("", LineMenu.of(line(), net.copy(sessions = false))!!.session)
        assertTrue(LineMenu.of(line(), net.copy(sessions = false))!!.canPing)
        assertEquals("Open session", LineMenu.of(line(), session.copy(sessions = false))!!.session)
        assertEquals("Request session", LineMenu.of(line(), net.copy(sessions = true))!!.session)
        // A station's ping takes no reaction, and nothing goes with no modem.
        assertFalse(LineMenu.of(line(kind = 3, canReact = false), net)!!.react)
        val offline = LineMenu.of(line(), net.copy(ready = false))!!
        assertFalse(offline.canSession || offline.canPing || offline.react)
        // A desktop too old for it all: only what it knows.
        val old = LineMenu.of(line(), net.copy(palette = emptyList()))!!
        assertTrue(old.canSession)
        assertFalse(old.canPing || old.react)
    }

    @Test fun aStationsPingSaysWhyNotAndWhatCameOfIt() {
        assertEquals(PingItem("Ping station", true), PingItem.of("K7QTH", net))
        assertEquals(PingItem("Ping station (in a session)", false), PingItem.of("W1QSO", net))
        assertEquals(PingItem("Ping station (not on D2G)", false), PingItem.of("K7QTH", net.copy(ready = false)))
        assertEquals(PingItem("Ping station (needs a newer Ragtime)", false), PingItem.of("K7QTH", net.copy(palette = emptyList())))

        fun ping(id: Long, to: String, text: String, ours: Boolean = true, kind: Int = 3) = ChatRow(id, if(ours) "N0DEMO" else to, text, to, ours, 0, "", kind)
        val rows = listOf(ping(3, "K7QTH", "Pong from K7QTH in 4 s"), ping(5, "K7QTH", "No pong from K7QTH in 20 s"), ping(6, "W1QSO", "Ping W1QSO, sending"),
            ping(7, "K7QTH", "K7QTH pinged us", ours = false), ping(8, "K7QTH", "just talk", kind = 0))
        val s = net.copy(broadcast = rows)
        // Our newest to that station, and no earlier press's.
        assertEquals("No pong from K7QTH in 20 s", PingItem.answer("K7QTH", 3, s))
        assertEquals("", PingItem.answer("K7QTH", 5, s))
        assertEquals("Ping W1QSO, sending", PingItem.answer("W1QSO", 0, s))
    }

    @Test fun aRollCallsMenuHasEachHandHeard() {
        val call = line("N0DEMO", ours = true, kind = 4).copy(hands = listOf(HandHeard("K7QTH", true), HandHeard("F5QRN", false), HandHeard("W1QSO", true)))
        assertEquals(listOf(HandMenu("K7QTH", "Request session", true), HandMenu("F5QRN", "No sessions", false), HandMenu("W1QSO", "Request session", true)), HandMenu.of(call, net))
        // It is our own line, so it has no menu of the other kind; and with no Hand back, none at all.
        assertNull(LineMenu.of(call, net))
        assertTrue(HandMenu.of(call.copy(hands = emptyList()), net).isEmpty())
        assertTrue(HandMenu.of(line(), net).isEmpty())
        // In a session with one of them, that one opens and no other can be asked.
        val session = HandMenu.of(call, net.copy(active = true, phase = 2, peer = "W1QSO"))
        assertEquals(HandMenu("W1QSO", "Open session", true), session[2])
        assertFalse(session[0].canSession)
        // Sessions off in Settings: a line to each, and no session offered.
        assertTrue(HandMenu.of(call, net.copy(sessions = false)).all { it.session.isEmpty() })
        assertFalse(HandMenu.of(call, net.copy(ready = false))[0].canSession)
    }

    @Test fun aMessageOfOursCanGoAgain() {
        val mine = line("N0DEMO", ours = true).copy(canResend = true)
        assertEquals(ResendMenu("Re-send message", true, "b:${mine.id}"), ResendMenu.of(mine, false, net))
        assertFalse(ResendMenu.of(mine, false, net.copy(ready = false))!!.can)
        // In the session, while there is one to send it in.
        assertEquals(ResendMenu("Re-send message", true, "s:${mine.id}"), ResendMenu.of(mine, true, net.copy(active = true, phase = 2, peer = "K7QTH")))
        assertFalse(ResendMenu.of(mine, true, net)!!.can)
        // One still on its way, another's, and any from a computer that doesn't say.
        assertNull(ResendMenu.of(mine.copy(canResend = false), false, net))
        assertNull(ResendMenu.of(line().copy(canResend = true), false, net))
    }

    @Test fun aReplyKeepsWhatWasTyped() {
        assertEquals("@K7QTH ", LineMenu.reply("K7QTH", ""))
        assertEquals("@K7QTH good copy", LineMenu.reply("K7QTH", "good copy"))
        assertEquals("@K7QTH good copy", LineMenu.reply("K7QTH", "@W1QSO good copy"))
        assertEquals("@K7QTH ", LineMenu.reply("K7QTH", "@W1QSO"))
        assertEquals("@K7QTH mail me @ home", LineMenu.reply("K7QTH", "mail me @ home"))
    }

    @Test fun aTapOnAReactionAddsOursOrTakesItBack() {
        val theirs = ReactionChip(1, "\uD83D\uDC4D", listOf("W1QSO"), false, false)
        assertEquals(1, theirs.tap(true))
        assertNull("our own line takes none from us", theirs.tap(false))
        assertEquals(0, theirs.copy(mine = true, waiting = true).tap(true))
        assertNull("gone, it has been said", theirs.copy(mine = true).tap(true))
    }

    @Test fun theSnapshotIsReadFromBothNewAndOldEngines() {
        val rest = """"ready":true,"ptt":false,"busy":false,"paused":false,"narrow":false,"dataUp":true,"mode":"","channel":"","peer":"","active":false,"phase":0,"sessionStatus":"","session":[]"""
        val new = RadioSnapshot.parse("""{$rest,"broadcast":[{"id":7,"from":"K7QTH","text":"hello","to":"","ours":false,"time":5,"state":"","kind":0,
            "badge":"sealed","canReact":true,"reactions":[{"code":1,"shown":"X","calls":["W1QSO","N0DEMO"],"mine":true,"waiting":true}]},
            {"id":8,"from":"N0DEMO","text":"hi","to":"","ours":true,"time":6,"state":"Sent","kind":0,"canResend":true,"badge":"held","holders":["W1QSO"],"wanting":["F5QRN"],"canReact":false},
            {"id":9,"from":"N0DEMO","text":"Roll call: 2 checked in","to":"","ours":true,"time":7,"state":"Sent","kind":4,"hands":[{"call":"K7QTH","sessions":true},{"call":"W1QSO","sessions":false}]}],
            "stations":[{"call":"K7QTH","where":"CN87","status":"● QRV","heard":"just now","snr":"","locator":"CN87ux","noPing":"in a session"}],
            "home":"FN42","sessions":false,"palette":[{"code":1,"shown":"X","name":"thumbs up","word":false}]}""")
        assertEquals(listOf(ReactionChip(1, "X", listOf("W1QSO", "N0DEMO"), true, true)), new.broadcast[0].reactions)
        assertTrue(new.broadcast[0].canReact)
        assertEquals(listOf("W1QSO"), new.broadcast[1].holders)
        assertEquals(listOf("F5QRN"), new.broadcast[1].wanting)
        assertTrue(new.broadcast[1].canResend && !new.broadcast[0].canResend)
        assertEquals(listOf(HandHeard("K7QTH", true), HandHeard("W1QSO", false)), new.broadcast[2].hands)
        assertEquals("CN87ux", new.stations[0].locator)
        assertEquals("in a session", new.stations[0].noPing)
        assertEquals("FN42", new.home)
        assertEquals(false, new.sessions)
        assertEquals(listOf(ReactionKind(1, "X", "thumbs up", false)), new.palette)

        val old = RadioSnapshot.parse("""{$rest,"broadcast":[{"id":7,"from":"K7QTH","text":"hello","to":"","ours":false,"time":5,"state":"","kind":0}],"stations":[
            {"call":"K7QTH","where":"CN87 · 3,951 km","status":"","heard":"","snr":""},{"call":"W1QSO","where":"FN42aa","status":"","heard":"","snr":""},
            {"call":"F5QRN","where":"no locator","status":"","heard":"","snr":""}]}""")
        assertEquals(listOf("CN87", "FN42aa", ""), old.stations.map { it.locator })
        assertEquals("", old.home)
        assertNull("one that doesn't say offers sessions as it always did", old.sessions)
        assertTrue(old.palette.isEmpty() && old.broadcast[0].reactions.isEmpty() && !old.broadcast[0].canReact && old.broadcast[0].hands.isEmpty())
    }
}
