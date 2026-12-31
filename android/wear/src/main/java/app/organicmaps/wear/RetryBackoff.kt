package app.organicmaps.wear

/**
 * Five retries with exponential backoff limit calls while the Data Layer is unavailable.
 * The delays total 62 seconds of uptime. Deep sleep pauses the countdown.
 */
internal class RetryBackoff {
    private var attempts = 0

    val isExhausted: Boolean get() = attempts == MAX_RETRIES

    fun reset() {
        attempts = 0
    }

    /** The delay before the next attempt, or null when the attempts have run out. */
    fun nextDelayMs(): Long? = if (isExhausted) null else FIRST_DELAY_MS shl attempts++

    companion object {
        private const val FIRST_DELAY_MS = 2_000L

        // 2 + 4 + 8 + 16 + 32 s.
        private const val MAX_RETRIES = 5
    }
}
