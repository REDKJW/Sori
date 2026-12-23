package kr.sori.player

import android.media.PlaybackParams

enum class PlaybackRate(val factor: Float, val label: String) {
    HALF(.5f,"0.5×"), THREE_QUARTERS(.75f,"0.75×"), NORMAL(1f,"1×"), ONE_AND_QUARTER(1.25f,"1.25×"),
    ONE_AND_HALF(1.5f,"1.5×"), DOUBLE(2f,"2×"), TWO_AND_HALF(2.5f,"2.5×"), TRIPLE(3f,"3×");

    fun parameters(): PlaybackParams = PlaybackParams().allowDefaults()
        .setPitch(1f).setSpeed(factor).setAudioFallbackMode(PlaybackParams.AUDIO_FALLBACK_MODE_FAIL)

    // Playback position, lyrics, jumps and saved bookmarks are all in source ms.
    // Only the delay until a source timestamp needs conversion to elapsed time.
    fun loopDelay(remainingMs: Long) = (remainingMs / factor.toDouble()).toLong().coerceIn(6L,200L)
    val updateDelay get() = (150 / factor).toLong().coerceIn(50L,150L)
}

// This belongs to a playback service session, never to a track or the saved queue.
// Setting nonzero PlaybackParams can start a prepared or paused MediaPlayer.
class SessionRate {
    var selected = PlaybackRate.NORMAL
        private set
    private var applied = PlaybackRate.NORMAL

    fun newTrack() { applied=PlaybackRate.NORMAL }
    fun reported(playing: Boolean) = if (playing) applied.factor else 0f

    fun choose(rate: PlaybackRate, playing: Boolean, apply: (PlaybackRate)->Boolean): Boolean {
        if (!playing) { selected=rate; return true }
        return change(rate,apply)
    }
    fun start(apply: (PlaybackRate)->Boolean) = change(selected,apply)
    private fun change(rate: PlaybackRate, apply: (PlaybackRate)->Boolean): Boolean {
        if (applied!=rate && !apply(rate)) {
            selected=applied
            return false
        }
        applied=rate
        selected=rate
        return true
    }
}
