package app.organicmaps.wear

/**
 * Delays of a repeated failing Data Layer call: they double from two seconds and run out after about a
 * minute, so a Data Layer that stays unavailable is neither polled forever nor waited for longer than a
 * lost phone.
 */
internal class RetryBackoff {
    private var attempts = 0

    fun reset() {
        attempts = 0
    }

    /** The delay before the next attempt, or null when the attempts have run out. */
    fun nextDelayMs(): Long? = if (attempts == MAX_RETRIES) null else FIRST_DELAY_MS shl attempts++

    companion object {
        private const val FIRST_DELAY_MS = 2_000L

        // 2 + 4 + 8 + 16 + 32 s.
        private const val MAX_RETRIES = 5
    }
}
