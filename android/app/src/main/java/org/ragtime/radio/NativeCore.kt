package org.ragtime.radio

/** The client calls belong to the connection worker; no callbacks. A Cool-chic fit runs on a native thread of its own. */
internal object NativeCore {
    init { System.loadLibrary("ragtime_jni") }
    external fun create(call: ByteArray, locator: ByteArray, path: ByteArray, version:ByteArray, now: Long): Long
    external fun invoke(id: Long, operation: Int, input: ByteArray, now: Long): ByteArray
    external fun destroy(id: Long)
    /** Demo mode's net of made-up stations: its KISS and command ports on loopback. */
    external fun demoStart(folder: ByteArray, call: ByteArray): IntArray
    external fun demoStop()
    /** Inline pictures (platform/android/AndroidPictures.h). They hold no client and no lock. */
    external fun picturesAvailable(): Boolean
    /** RGBA pixels, shrunk to maxSide and coded as a JPEG 2000 codestream of at most maxBytes. */
    external fun encodePicture(rgba: ByteArray, width: Int, height: Int, maxSide: Int, maxBytes: Int): ByteArray
    /** Width and height (4 bytes each, little-endian), then RGBA rows; empty if there is no picture yet. */
    external fun decodePicture(coded: ByteArray, maxSide: Int): ByteArray
    /** The sheet's crops (mode 1 square, 2 subject): x, y, width and height in the pixels given. */
    external fun cropPicture(rgba: ByteArray, width: Int, height: Int, mode: Int): IntArray
    /**
     * A Cool-chic fit on a native thread of its own, shrunk to maxSide and at most maxBytes:
     * its number, polled with fitDone, fitFinished, fitPreview (as decodePicture gives, empty
     * when unchanged) and fitResult (the stream once finished, empty before; throws the
     * reason if it failed), and dropped with fitClose, which cancels it.
     */
    external fun fitStart(rgba: ByteArray, width: Int, height: Int, maxSide: Int, maxBytes: Int): Long
    external fun fitDone(id: Long): Double
    external fun fitFinished(id: Long): Boolean
    external fun fitPreview(id: Long): ByteArray
    external fun fitResult(id: Long): ByteArray
    external fun fitCancel(id: Long)
    external fun fitClose(id: Long)
    /** A chat line as words a voice says well (core's speech::Lexicon): callsigns spelled, abbreviations said in full. */
    external fun speakable(text: ByteArray, phonetics: Boolean): ByteArray
    /** What a speech recogniser heard, as ham text for the entry line ("kilo charlie two golf" is KC2G). */
    external fun dictated(heard: ByteArray): ByteArray
    /** Voice messages, through libsotto (its own library in the APK, opened at run time). Why voice can't be used, or empty. */
    external fun voiceProblem(): ByteArray
    /** The codecs this libsotto sends, fastest first (2 is 2400 bit/s, 3 1200, 4 600, 5 400). */
    external fun voiceSends(): IntArray
    /** A .sot file to its sound, 16 kHz mono from the clip's start; empty if there is nothing to play. */
    external fun decodeVoice(coded: ByteArray): ShortArray
    /** The microphone's clip at its rate, through the voice chain and sotto, as the .sot file to send; empty for silence. */
    external fun encodeVoice(pcm: ShortArray, rate: Int, codec: Int): ByteArray
    /** Globus (platform/android/AndroidGlobus.h; GlobusEngine holds one), by the number globusOpen gives until globusClose. */
    external fun globusOpen(): Long
    external fun globusClose(id: Long)
    external fun globusResize(id: Long, width: Double, height: Double)
    /** Our locator, the stations (a line each: call, tab, locator) and the call picked, or empty. */
    external fun globusShow(id: Long, home: ByteArray, stations: ByteArray, picked: ByteArray)
    /** A finger down (0: whether the globe is there to hold), moved (1) or up (2). */
    external fun globusTouch(id: Long, what: Int, x: Double, y: Double): Boolean
    /** Closer by a factor; 0 fits the path again. */
    external fun globusZoom(id: Long, factor: Double)
    /** On by seconds: whether it still moves. */
    external fun globusStep(id: Long, seconds: Double, unixSeconds: Long): Boolean
    external fun globusFrame(id: Long): FloatArray
    /** Width and height (4 bytes each, little-endian), then RGBA rows with the alpha multiplied in. */
    external fun globusLight(id: Long): ByteArray
    external fun globusAt(id: Long, x: Double, y: Double, reach: Double): ByteArray
    external fun globusCaption(id: Long): ByteArray
}

internal class Engine(call: String, locator: String, directory: String) : AutoCloseable {
    private var id = NativeCore.create(call.toByteArray(), locator.toByteArray(), directory.toByteArray(),
        "${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE})".toByteArray(), System.currentTimeMillis())
    fun invoke(operation: Int, input: ByteArray = byteArrayOf()): ByteArray {
        check(id != 0L) { "Engine is closed" }
        return NativeCore.invoke(id, operation, input, System.currentTimeMillis())
    }
    /** A picture's bytes as they stand: "s:ID", "b:ID" or "p:PATH" (client::Station::pictureBytes). */
    fun pictureBytes(source: String) = invoke(31, source.toByteArray())
    fun action(name: String, value: String = "") = invoke(40, "$name\u0000$value".toByteArray()).firstOrNull() == 1.toByte()
    override fun close() { if (id != 0L) { NativeCore.destroy(id); id = 0 } }
}
