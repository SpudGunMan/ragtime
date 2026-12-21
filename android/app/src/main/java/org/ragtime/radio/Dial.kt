package org.ragtime.radio

import android.content.Context
import android.content.Intent
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.core.content.FileProvider
import org.json.JSONObject
import java.io.File
import java.math.BigDecimal
import java.math.RoundingMode

/** One of the computer's hot frequencies: width is "500 Hz", "wide" or, where the file names none, empty. */
internal data class HotRow(val hz: Long, val band: String, val width: String, val note: String) {
    /** What qsy is sent: the dial, and the bandwidth that goes with it. */
    val pick: String get() = if(width.isEmpty()) "$hz" else "$hz $width"
}

/**
 * The desktop Ragtime's hot frequencies (its snapshot's "hot"; docs/ANDROID.md,
 * "The desk"): as the desktop reads them, and the file's own text, which is
 * what gets edited. One list, the station's, on both screens.
 */
internal data class HotList(val rows: List<HotRow> = emptyList(), val problems: List<String> = emptyList(), val text: String = "") {
    /** The text with this frequency on a line of its own at the end, and the bandwidth in use beside it. */
    fun with(hz: Long, narrow: Boolean): String {
        val line = Dial.mhz(hz) + (if(narrow) " 500" else " wide") + "\n"
        return if(text.isEmpty() || text.endsWith("\n")) text + line else text + "\n" + line
    }

    companion object {
        fun parse(j: JSONObject?): HotList? {
            if(j == null) return null
            val entries = j.optJSONArray("entries"); val problems = j.optJSONArray("problems")
            return HotList(
                if(entries == null) emptyList() else (0 until entries.length()).map { entries.getJSONObject(it).let { e ->
                    HotRow(e.getLong("hz"), e.optString("band"), e.optString("width"), e.optString("note"))
                } },
                if(problems == null) emptyList() else (0 until problems.length()).map { problems.getString(it) },
                j.optString("text"))
        }
    }
}

internal object Dial {
    // What the desktop's qsy takes.
    private const val LOWEST = 100_000L
    private const val HIGHEST = 500_000_000L

    /** "14.105", "5.3465": MHz with three decimals or more, as the desktop writes a frequency. */
    fun mhz(hz: Long): String {
        val text = BigDecimal.valueOf(hz, 6).toPlainString().trimEnd('0')
        val dot = text.indexOf('.')
        return text.padEnd(dot + 4, '0')
    }

    /**
     * A frequency typed on the phone's number pad: MHz, with a point or a comma,
     * and a number too big to be MHz taken as kHz, or Hz: "7.11", "7110" and
     * "7110000" are all 7.110 MHz. Null for anything that isn't one.
     */
    fun typed(text: String): Long? {
        val number = text.trim().replace(',', '.')
        if(number.length > 16 || !number.matches(Regex("""\d+\.?\d*|\.\d+"""))) return null
        val value = BigDecimal(number)
        for(digits in listOf(6, 3, 0)) {
            val hz = value.movePointRight(digits).setScale(0, RoundingMode.HALF_UP)
            if(hz <= BigDecimal.valueOf(HIGHEST)) return hz.toLong().takeIf { it >= LOWEST }
        }
        return null
    }
}

/** The list open in Raggety's own editor, and what to say above it. */
internal data class HotDraft(val text: String, val note: String = "", val saving: Boolean = false)

/**
 * The list handed to the phone's own text editor: a copy in the app's storage,
 * lent to the editor the operator picks and to nothing else (FileProvider).
 */
internal object HotFile {
    fun of(context: Context) = File(context.filesDir, "hot/frequencies.txt")
    fun edit(context: Context, file: File): Intent {
        val uri = FileProvider.getUriForFile(context, context.packageName + ".files", file)
        return Intent(Intent.ACTION_EDIT).setDataAndType(uri, "text/plain")
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
    }
}

/** The dial, on Field desk, when the computer has a rig: a tap opens the frequencies. */
@Composable
internal fun DialButton(rig: RigState, onClick: () -> Unit) {
    Surface(onClick = onClick, color = MaterialTheme.colorScheme.secondaryContainer, contentColor = MaterialTheme.colorScheme.onSecondaryContainer,
        shape = MaterialTheme.shapes.medium, modifier = Modifier.fillMaxWidth().testTag("dial-button")) {
        Row(Modifier.padding(horizontal = 14.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Column(Modifier.weight(1f)) {
                Text(if(rig.dial > 0) Dial.mhz(rig.dial) + " MHz" else "Frequency", fontWeight = FontWeight.Bold)
                Text(when {
                    rig.receiveOnly -> "Receive only"
                    rig.dial > 0 && rig.canTune -> "Tap to change frequency"
                    rig.dial > 0 -> "The rig's dial at the computer"
                    else -> "The computer isn't reading a rig's dial"
                }, style = MaterialTheme.typography.bodySmall)
            }
            if(rig.band.isNotEmpty()) Text(rig.band, style = MaterialTheme.typography.labelLarge)
        }
    }
}

/** The computer's hot frequencies: one tap goes there. And one typed, and the list to edit. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun DialSheet(model: RadioModel, onDismiss: () -> Unit) {
    val state = model.snapshot
    val rig = state.rig ?: RigState()
    val hot = state.hot
    val context = LocalContext.current
    var typed by rememberSaveable { mutableStateOf("") }
    val typedHz = Dial.typed(typed)
    fun go(pick: String) = model.action("qsy", pick) { ok -> if(ok) onDismiss() }
    ModalBottomSheet(onDismissRequest = onDismiss, sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)) {
        LazyColumn(Modifier.fillMaxWidth().imePadding().testTag("dial-list"), contentPadding = PaddingValues(start = 24.dp, end = 24.dp, bottom = 32.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            item { Text(if(rig.dial > 0) "On ${Dial.mhz(rig.dial)} MHz" else "Frequency", style = MaterialTheme.typography.headlineSmall) }
            if(rig.receiveOnly && rig.receiveOnlyWhy.isNotEmpty()) item {
                Text("Receive only: ${rig.receiveOnlyWhy}", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            if(!rig.canTune) item {
                Text("The rig isn't answering the computer, so its frequency can't be changed now.", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error)
            }
            if(state.error.isNotEmpty()) item { Text(state.error, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error) }
            item { Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                OutlinedTextField(typed, { typed = it }, Modifier.weight(1f).testTag("dial-typed"), label = { Text("Another frequency, MHz") }, singleLine = true,
                    isError = typed.isNotBlank() && typedHz == null, keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal),
                    supportingText = if(typedHz == null) null else ({ Text("${Dial.mhz(typedHz)} MHz") }))
                Button(onClick = { typedHz?.let { go("$it") } }, enabled = rig.canTune && typedHz != null, modifier = Modifier.testTag("dial-go")) { Text("Go") }
            } }
            if(hot == null) item {
                Text("The computer gave no list of hot frequencies. A newer Ragtime there shows its list here.", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            } else {
                item { Text("Hot frequencies", style = MaterialTheme.typography.labelMedium) }
                if(hot.rows.isEmpty()) item { Text("No frequencies in the list. Edit it to add some.") }
                items(hot.rows) { row ->
                    val here = row.hz == rig.dial
                    Surface(onClick = { go(row.pick) }, enabled = rig.canTune, color = if(here) MaterialTheme.colorScheme.secondaryContainer else MaterialTheme.colorScheme.surfaceContainerHigh,
                        shape = MaterialTheme.shapes.medium, modifier = Modifier.fillMaxWidth().testTag("dial-row")) {
                        Row(Modifier.padding(horizontal = 14.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                            Column(Modifier.weight(1f)) {
                                Text("${Dial.mhz(row.hz)} MHz", fontWeight = FontWeight.Medium)
                                val more = listOf(row.width, row.note).filter { it.isNotEmpty() }.joinToString(" · ")
                                if(more.isNotEmpty()) Text(more, style = MaterialTheme.typography.bodySmall)
                            }
                            Text(if(here) "On it" else row.band, style = MaterialTheme.typography.labelLarge)
                        }
                    }
                }
                for(problem in hot.problems.take(5)) item {
                    Text("Skipped, $problem", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error)
                }
                // Where the rig is now, kept without opening an editor.
                if(rig.dial > 0 && hot.rows.none { it.hz == rig.dial }) item {
                    TextButton(onClick = { model.saveHot(hot.with(rig.dial, state.narrow)) }, modifier = Modifier.testTag("dial-add")) {
                        Text("Add ${Dial.mhz(rig.dial)} MHz to the list")
                    }
                }
                item { Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedButton(onClick = { model.editHotOutside(context) }, modifier = Modifier.testTag("dial-edit-app")) { Text("Edit in text editor") }
                    TextButton(onClick = { model.editHotHere() }, modifier = Modifier.testTag("dial-edit")) { Text("Edit here") }
                } }
                item { Text("This is the computer's own list, the one its dial drops down. Edits here change it there.", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant) }
            }
        }
    }
}

/** Raggety's own editor for the list: for a phone with no text editor, or an edit that couldn't go. */
@Composable
internal fun HotEditor(model: RadioModel, draft: HotDraft) {
    AlertDialog(onDismissRequest = {}, title = { Text("Hot frequencies") },
        text = { Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
            if(draft.note.isNotEmpty()) Text(draft.note, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error)
            OutlinedTextField(draft.text, { model.typeHot(it) }, Modifier.fillMaxWidth().heightIn(min = 160.dp, max = 360.dp).testTag("hot-text"),
                textStyle = MaterialTheme.typography.bodyMedium.copy(fontFamily = FontFamily.Monospace),
                keyboardOptions = KeyboardOptions(autoCorrectEnabled = false))
            Text("One frequency in MHz a line. After it, 500 or wide sets the 500 Hz switch, and # starts a note.", style = MaterialTheme.typography.bodySmall)
        } },
        confirmButton = { TextButton(onClick = { model.saveHot(draft.text) }, enabled = !draft.saving, modifier = Modifier.testTag("hot-save")) { Text("Save") } },
        dismissButton = { TextButton(onClick = { model.closeHot() }) { Text("Cancel") } })
}
