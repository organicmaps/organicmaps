package app.organicmaps.wear

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class RetryBackoffTest {
    @Test
    fun delaysDoubleAndRunOutAfterAboutAMinute() {
        val backoff = RetryBackoff()

        assertEquals(listOf(2_000L, 4_000L, 8_000L, 16_000L, 32_000L), List(5) { backoff.nextDelayMs() })
        assertNull(backoff.nextDelayMs())
    }

    @Test
    fun resetStartsOver() {
        val backoff = RetryBackoff()
        repeat(6) { backoff.nextDelayMs() }

        backoff.reset()

        assertEquals(2_000L, backoff.nextDelayMs())
    }
}
