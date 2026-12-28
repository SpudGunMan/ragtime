package org.ragtime.radio

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.scale
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.onLongClick
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import org.json.JSONArray
import org.json.JSONObject
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.sin

/** A line's time, in UTC as the net keeps it and by the phone's own clock. */
internal object LineTime {
    fun utc(at: Long): String = format("HH:mm", at, TimeZone.getTimeZone("UTC"), Locale.ROOT) + " UTC"
    /** "2:36 PM PST", or "14:36 PST" on a phone set to 24 hours. */
    fun local(at: Long, zone: TimeZone, locale: Locale, hours24: Boolean): String = format(if(hours24) "HH:mm z" else "h:mm a z", at, zone, locale)
    private fun format(pattern: String, at: Long, zone: TimeZone, locale: Locale) =
        SimpleDateFormat(pattern, locale).apply { timeZone = zone }.format(Date(at))
}

/** Both of a line's times, the phone's under UTC. */
@Composable
internal fun LineTimes(at: Long, italic: Boolean = false) {
    val hours24 = android.text.format.DateFormat.is24HourFormat(LocalContext.current)
    val zone = TimeZone.getDefault()
    val local = remember(at, zone.id, hours24) { LineTime.local(at, zone, Locale.getDefault(), hours24) }
    val utc = remember(at) { LineTime.utc(at) }
    val slant = if(italic) FontStyle.Italic else FontStyle.Normal
    Column(horizontalAlignment = Alignment.End) {
        Text(utc, style = MaterialTheme.typography.labelSmall, fontStyle = slant)
        Text(local, style = MaterialTheme.typography.labelSmall, fontStyle = slant, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.testTag("local-time"))
    }
}

/**
 * What a line's badge says, by the engines' name for it (docs/ANDROID.md, "Badges"):
 * the desktop's own, in the same shapes and colours (app/src/SealBadge.cpp).
 */
internal enum class Badge(val key: String) {
    Queued("queued"), Sending("sending"), OnHold("on-hold"), Sent("sent"), Acknowledged("acknowledged"), NotSent("not-sent"), Cancelled("cancelled"),
    Awaiting("awaiting"), Sealed("sealed"), Repairing("repairing"), Held("held"), Mismatch("mismatch"),
    Delivered("delivered"), NotDelivered("not-delivered");

    companion object {
        /** The row's badge, or none. A desktop from before badges still says a line's state in words. */
        fun of(row: ChatRow): Badge? = entries.firstOrNull { it.key == row.badge }
            ?: if(row.badge.isEmpty() && row.ours && row.kind == 0) entries.firstOrNull { it.name == row.state || it.plain == row.state } else null
    }

    private val plain: String get() = when(this) {
        NotSent -> "Not sent"
        NotDelivered -> "Not delivered"
        OnHold -> "Waiting for the session to go idle"
        else -> name
    }

    /** What it means for this row, in a few words beside it. */
    fun words(row: ChatRow): String = when(this) {
        Acknowledged -> if(row.to.isEmpty()) "Acknowledged" else "Acknowledged by ${row.to}"
        Awaiting -> "Sent, its seal to come"
        Sealed -> if(row.ours) "Sealed, no repair asked for" else "Sealed by ${row.from}"
        Repairing -> if(row.wanting.isEmpty()) "Repairing, it goes again" else "Going again for ${row.wanting.joinToString(", ")}"
        Held -> if(row.holders.isNotEmpty()) "Held by ${row.holders.joinToString(", ")}" else if(row.to.isNotEmpty()) "Acknowledged by ${row.to}, and sealed" else "Held"
        Mismatch -> "Doesn't match ${row.from}'s seal"
        else -> plain
    }
}

/** Pings, roll calls and plugins' notices: the net's traffic about itself, told smaller and in italics. */
internal val ChatRow.isChat: Boolean get() = kind == 0 || kind == 1

/** The badge, drawn on the desktop's grid of 24. */
@Composable
internal fun BadgeIcon(badge: Badge, description: String?, size: Dp = 18.dp) {
    val dark = isSystemInDarkTheme()
    Canvas(Modifier.size(size).testTag("badge-${badge.key}").then(if(description == null) Modifier else Modifier.semantics { contentDescription = description })) {
        scale(this.size.width / 24f, Offset.Zero) { drawBadge(badge, dark) }
    }
}

private class BadgeShade(val ink: Color, val tint: Color)
private fun shadeOf(badge: Badge, dark: Boolean): BadgeShade = when(badge) {
    Badge.Queued, Badge.OnHold, Badge.Sent, Badge.Cancelled, Badge.Awaiting ->
        if(dark) BadgeShade(Color(0xffa9b0bb), Color(0xff2c3036)) else BadgeShade(Color(0xff5b6370), Color(0xfff1f2f4))
    Badge.Sending -> if(dark) BadgeShade(Color(0xff7fb0ff), Color(0xff1b2a44)) else BadgeShade(Color(0xff1f5fbf), Color(0xffe4ecf8))
    Badge.Repairing -> if(dark) BadgeShade(Color(0xffffcf5c), Color(0xff3d2c10)) else BadgeShade(Color(0xff8a4b00), Color(0xfffbeedd))
    Badge.Mismatch -> if(dark) BadgeShade(Color.White, Color(0xffe5483a)) else BadgeShade(Color.White, Color(0xffb42318))
    Badge.NotSent, Badge.NotDelivered -> if(dark) BadgeShade(Color(0xffff8678), Color(0xff3d1a17)) else BadgeShade(Color(0xffb42318), Color(0xfffbe4e1))
    Badge.Acknowledged, Badge.Sealed, Badge.Held, Badge.Delivered ->
        if(dark) BadgeShade(Color(0xff6cd486), Color(0xff1d3a26)) else BadgeShade(Color(0xff1e6b34), Color(0xffe3f1e6))
}

private fun DrawScope.drawBadge(badge: Badge, dark: Boolean) {
    val shade = shadeOf(badge, dark)
    val pen = Stroke(2f, cap = StrokeCap.Round, join = StrokeJoin.Round)
    fun line(vararg at: Float) {
        val path = Path()
        for(i in at.indices step 2) if(i == 0) path.moveTo(at[0], at[1]) else path.lineTo(at[i], at[i + 1])
        drawPath(path, shade.ink, style = pen)
    }
    fun arc(x: Float, y: Float, r: Float, from: Float, sweep: Float) =
        drawArc(shade.ink, from, sweep, false, Offset(x - r, y - r), Size(2 * r, 2 * r), style = pen)
    fun face() { drawCircle(shade.tint, 8.2f, Offset(12f, 12f)); drawCircle(shade.ink, 8.2f, Offset(12f, 12f), style = pen) }
    // A wax seal's edge: 48 points at radius 9.4 + 0.9 cos 12θ. A solid one's edge is its fill.
    fun rosette(rim: Color) {
        val path = Path()
        for(k in 0 until 48) {
            val t = -PI / 2 + k * 2 * PI / 48
            val r = 9.4 + 0.9 * cos(12 * t)
            val x = (12 + r * cos(t)).toFloat(); val y = (12 + r * sin(t)).toFloat()
            if(k == 0) path.moveTo(x, y) else path.lineTo(x, y)
        }
        path.close()
        drawPath(path, shade.tint)
        drawPath(path, rim, style = Stroke(1.5f, join = StrokeJoin.Round))
    }
    when(badge) {
        Badge.Queued -> {
            // An hourglass, its sand run into the foot.
            line(6.5f, 3.5f, 17.5f, 3.5f)
            line(6.5f, 20.5f, 17.5f, 20.5f)
            drawPath(Path().apply {
                moveTo(8f, 3.5f); cubicTo(8f, 8f, 16f, 8f, 16f, 12f); cubicTo(16f, 16f, 8f, 16f, 8f, 20.5f)
                moveTo(16f, 3.5f); cubicTo(16f, 8f, 8f, 8f, 8f, 12f); cubicTo(8f, 16f, 16f, 16f, 16f, 20.5f)
            }, shade.ink, style = pen)
            drawPath(Path().apply { moveTo(9.6f, 19.2f); lineTo(12f, 16.8f); lineTo(14.4f, 19.2f); close() }, shade.ink)
        }
        Badge.Sending -> {
            // A radio mast, and its waves either side.
            line(12f, 13f, 12f, 21.5f)
            for(r in listOf(5.2f, 9.6f)) { arc(12f, 10.5f, r, 135f, 90f); arc(12f, 10.5f, r, -45f, 90f) }
            drawCircle(shade.ink, 1.6f, Offset(12f, 10.5f))
        }
        Badge.OnHold -> { face(); line(9.6f, 8.2f, 9.6f, 15.8f); line(14.4f, 8.2f, 14.4f, 15.8f) }
        Badge.Sent -> line(4.4f, 12.39f, 9.53f, 17.52f, 19.6f, 6.88f)
        Badge.Acknowledged -> { line(2.76f, 12.6f, 6.72f, 16.55f, 14.8f, 7.65f); line(12f, 15.89f, 12.66f, 16.55f, 20.74f, 7.65f) }
        Badge.NotSent -> { face(); line(12f, 7.4f, 12f, 12.8f); drawCircle(shade.ink, 1.25f, Offset(12f, 16.4f)) }
        Badge.Cancelled -> { line(7.2f, 7.2f, 16.8f, 16.8f); line(16.8f, 7.2f, 7.2f, 16.8f) }
        Badge.Awaiting -> { face(); line(12f, 7.4f, 12f, 12.4f, 15.4f, 14.7f) }
        Badge.Repairing -> { arc(11.79f, 12.21f, 7.6f, 21.9f, 299.2f); line(18.8f, 2.5f, 18.8f, 8f, 13.3f, 8f) }
        Badge.Sealed -> { rosette(shade.ink); line(8f, 12.3f, 10.7f, 15f, 16f, 9.4f) }
        Badge.Held, Badge.Delivered -> { rosette(shade.ink); line(6.3f, 12.4f, 8.7f, 14.8f, 13.6f, 9.4f); line(11.9f, 14.4f, 12.3f, 14.8f, 17.2f, 9.4f) }
        Badge.Mismatch -> { rosette(shade.tint); line(9.3f, 9.3f, 14.7f, 14.7f); line(14.7f, 9.3f, 9.3f, 14.7f) }
        Badge.NotDelivered -> { rosette(shade.ink); line(8.6f, 15.4f, 15.4f, 8.6f) }
    }
}

/** A reaction there is to give (docs/PROTOCOL.md, "Reactions"): its code on the air, what it shows, and its name. */
internal data class ReactionKind(val code: Int, val shown: String, val name: String, val word: Boolean) {
    companion object {
        fun parse(array: JSONArray?): List<ReactionKind> = objects(array).map {
            ReactionKind(it.getInt("code"), it.getString("shown"), it.optString("name"), it.optBoolean("word"))
        }
    }
}

/** A line's reactions of one kind, and the stations that gave it; waiting: ours, not on the air yet. */
internal data class ReactionChip(val code: Int, val shown: String, val calls: List<String>, val mine: Boolean, val waiting: Boolean) {
    /** What a tap sends: the same reaction from us too, or 0 to take ours back while it waits. Null: nothing. */
    fun tap(canReact: Boolean): Int? = when {
        !canReact -> null
        !mine -> code
        waiting -> 0
        else -> null
    }
    companion object {
        fun parse(array: JSONArray?): List<ReactionChip> = objects(array).map { ReactionChip(it.getInt("code"), it.getString("shown"),
            strings(it.optJSONArray("calls")), it.optBoolean("mine"), it.optBoolean("waiting")) }
    }
}
private fun objects(array: JSONArray?): List<JSONObject> = if(array == null) emptyList() else (0 until array.length()).map { array.getJSONObject(it) }
internal fun strings(array: JSONArray?): List<String> = if(array == null) emptyList() else (0 until array.length()).map { array.getString(it) }

/** A station that answered our roll call by Hand, and whether it takes sessions. */
internal data class HandHeard(val call: String, val sessions: Boolean) {
    companion object {
        fun parse(array: JSONArray?): List<HandHeard> = objects(array).map { HandHeard(it.getString("call"), it.optBoolean("sessions")) }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun ReactionChips(row: ChatRow, onReact: (Int) -> Unit) {
    if(row.reactions.isEmpty()) return
    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
        for(chip in row.reactions) {
            val tap = chip.tap(row.canReact)
            val inside: @Composable () -> Unit = {
                Row(Modifier.padding(horizontal = 8.dp, vertical = 3.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                    Text(chip.shown, style = MaterialTheme.typography.labelLarge)
                    Text(chip.calls.joinToString(", ") + if(chip.waiting) " (waiting to go)" else "", style = MaterialTheme.typography.labelSmall,
                        fontStyle = if(chip.waiting) FontStyle.Italic else FontStyle.Normal)
                }
            }
            val color = if(chip.mine) MaterialTheme.colorScheme.secondaryContainer else MaterialTheme.colorScheme.surfaceVariant
            val modifier = Modifier.testTag("reaction-${chip.code}")
            if(tap == null) Surface(color = color, shape = MaterialTheme.shapes.large, modifier = modifier, content = inside)
            else Surface(onClick = { onReact(tap) }, color = color, shape = MaterialTheme.shapes.large, modifier = modifier, content = inside)
        }
    }
}

/** Ping station, in a line's menu and on a station's sheet: greyed, with the reason, when a ping can't go. */
internal data class PingItem(val label: String, val can: Boolean) {
    companion object {
        fun of(call: String, s: RadioSnapshot): PingItem {
            val why = when {
                // A computer from before reactions gives no palette, and takes no ping.
                s.palette.isEmpty() -> "needs a newer Ragtime"
                !s.ready -> "not on D2G"
                else -> s.stations.firstOrNull { it.call == call }?.noPing ?: if(s.active) "our session holds D2G" else ""
            }
            return PingItem(if(why.isEmpty()) "Ping station" else "Ping station ($why)", why.isEmpty())
        }
        /** How our newest ping to call since the row numbered after has fared, in its own row's words: going out, its Pong, or none. */
        fun answer(call: String, after: Long, s: RadioSnapshot): String =
            s.broadcast.lastOrNull { it.ours && it.kind == 3 && it.to == call && it.id > after }?.text ?: ""
    }
}

/** The menu a press and hold on a Broadcast line opens: what each item can do now, from the snapshot alone. session: empty when there is none to offer. */
internal data class LineMenu(val call: String, val session: String, val canSession: Boolean, val ping: String, val canPing: Boolean, val react: Boolean) {
    companion object {
        private val CALL = Regex("[A-Z0-9/-]{1,10}")
        /** Null for a line with nobody to answer: ours, a rule, or one whose sender isn't known. */
        fun of(row: ChatRow, s: RadioSnapshot): LineMenu? {
            if(row.ours || row.kind == 2 || !CALL.matches(row.from) || row.from.none { it.isDigit() }) return null
            val here = s.active && s.peer == row.from
            val ping = PingItem.of(row.from, s)
            // Sessions off in Settings: none to ask for, only the one we may still be in.
            return LineMenu(row.from, if(here) "Open session" else if(s.sessions == false) "" else "Request session", here || (s.ready && s.dataUp && !s.active),
                ping.label, ping.can, s.palette.isNotEmpty() && row.canReact && s.ready)
        }
        /** The entry line addressed to call, keeping what was typed: "@W1QSO " in front, in place of another station's. */
        fun reply(call: String, draft: String): String = "@$call " + draft.trimStart().replace(Regex("^@\\S*\\s*"), "")
    }
}

/**
 * The menu a press and hold on our own roll call opens: for each station
 * whose Hand came back, a line to it and a session with it. session is what
 * to call the second, empty when there is none to offer.
 */
internal data class HandMenu(val call: String, val session: String, val canSession: Boolean) {
    companion object {
        /** In the order heard; empty for any other line, and for a roll call nobody has answered. */
        fun of(row: ChatRow, s: RadioSnapshot): List<HandMenu> = if(!row.ours) emptyList() else row.hands.map { hand ->
            when {
                s.active && s.peer == hand.call -> HandMenu(hand.call, "Open session", true)
                s.sessions == false -> HandMenu(hand.call, "", false)
                !hand.sessions -> HandMenu(hand.call, "No sessions", false)
                else -> HandMenu(hand.call, "Request session", s.ready && s.dataUp && !s.active)
            }
        }
    }
}

/** The menu itself, a row a station, so that a big net's still scrolls by quickly. */
@Composable
internal fun HandMenuItems(hands: List<HandMenu>, onSession: (String) -> Unit, onReply: (String) -> Unit) {
    Text("Hands heard", Modifier.padding(horizontal = 12.dp, vertical = 6.dp), style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold)
    for(hand in hands) Row(Modifier.fillMaxWidth().padding(horizontal = 4.dp).testTag("menu-hand-${hand.call}"), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
        TextButton(onClick = { onReply(hand.call) }, contentPadding = PaddingValues(horizontal = 8.dp), modifier = Modifier.testTag("menu-reply-${hand.call}")) { Text("@${hand.call}", maxLines = 1) }
        if(hand.session.isNotEmpty()) TextButton(onClick = { onSession(hand.call) }, enabled = hand.canSession, contentPadding = PaddingValues(horizontal = 8.dp),
            modifier = Modifier.testTag("menu-session-${hand.call}").semantics { contentDescription = "${hand.session}, ${hand.call}" }) { Text(hand.session, maxLines = 1) }
    }
}

/**
 * The menu a press and hold on a message of our own opens, on Broadcast or
 * in the session: it goes again. Its engines say which may (one still on
 * its way may not); value is what the resend action takes.
 */
internal data class ResendMenu(val label: String, val can: Boolean, val value: String) {
    companion object {
        fun of(row: ChatRow, session: Boolean, s: RadioSnapshot): ResendMenu? = when {
            !row.ours || !row.canResend -> null
            session -> (s.active && s.phase == 2).let { up -> ResendMenu(if(up) "Re-send message" else "Re-send message (no session up)", up, "s:${row.id}") }
            else -> ResendMenu(if(s.ready) "Re-send message" else "Re-send message (not on D2G)", s.ready, "b:${row.id}")
        }
    }
}

/** A line's press and hold: the phone's tick, and a name for it in TalkBack. */
@Composable
internal fun Modifier.pressAndHold(onHold: (() -> Unit)?): Modifier {
    if(onHold == null) return this
    val haptic = LocalHapticFeedback.current
    val hold by rememberUpdatedState(onHold)
    return semantics { onLongClick("Message menu") { hold(); true } }
        .pointerInput(Unit) { detectTapGestures(onLongPress = { haptic.performHapticFeedback(HapticFeedbackType.LongPress); hold() }) }
}

/** The menu itself. React turns it into the palette, the emoji first and the ham words under them. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun LineMenuItems(menu: LineMenu, row: ChatRow, palette: List<ReactionKind>, onSession: () -> Unit, onReply: () -> Unit, onPing: () -> Unit, onReact: (Int) -> Unit) {
    var reacting by remember { mutableStateOf(false) }
    if(!reacting) {
        Text(menu.call, Modifier.padding(horizontal = 12.dp, vertical = 6.dp), style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold)
        if(menu.session.isNotEmpty()) DropdownMenuItem(text = { Text(menu.session) }, enabled = menu.canSession, onClick = onSession, modifier = Modifier.testTag("menu-session"))
        DropdownMenuItem(text = { Text("@reply") }, onClick = onReply, modifier = Modifier.testTag("menu-reply"))
        DropdownMenuItem(text = { Text(menu.ping) }, enabled = menu.canPing, onClick = onPing, modifier = Modifier.testTag("menu-ping"))
        if(menu.react) DropdownMenuItem(text = { Text("React to message") }, onClick = { reacting = true }, modifier = Modifier.testTag("menu-react"))
        return
    }
    val mine = row.reactions.firstOrNull { it.mine }
    Column(Modifier.width(268.dp).padding(horizontal = 8.dp)) {
        for(words in listOf(false, true)) {
            if(words) HorizontalDivider(Modifier.padding(vertical = 4.dp))
            FlowRow {
                for(kind in palette.filter { it.word == words }) {
                    val chosen = mine?.code == kind.code
                    TextButton(onClick = { onReact(kind.code) }, enabled = !chosen, contentPadding = PaddingValues(horizontal = 6.dp),
                        colors = ButtonDefaults.textButtonColors(disabledContainerColor = MaterialTheme.colorScheme.secondaryContainer,
                            disabledContentColor = MaterialTheme.colorScheme.onSecondaryContainer),
                        modifier = Modifier.widthIn(min = 48.dp).testTag("react-${kind.code}").semantics { contentDescription = kind.name }) {
                        Text(kind.shown, style = if(words) MaterialTheme.typography.labelLarge else MaterialTheme.typography.titleLarge)
                    }
                }
            }
        }
        if(mine?.waiting == true) DropdownMenuItem(text = { Text("Take back mine (not sent yet)") }, onClick = { onReact(0) }, modifier = Modifier.testTag("react-0"))
    }
}
