package app.organicmaps.sdk.util.log

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowLog

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [28])
class LoggerTest {
    @Test
    fun prefixesMessageWithCallerClassMethodAndLine() {
        Logger.e(TAG, "message")

        val logs = ShadowLog.getLogsForTag(TAG)
        assertEquals(1, logs.size)
        val msg = logs[0].msg
        // The format is decoded by the retrace command in docs/RELEASE_MANAGEMENT.md.
        val sourcePoint = "${LoggerTest::class.java.name}.prefixesMessageWithCallerClassMethodAndLine:"
        assertTrue(msg, Regex("""\(.+\) ${Regex.escape(sourcePoint)}\d+: message""").matches(msg))
    }

    private companion object {
        const val TAG = "LoggerTest"
    }
}
