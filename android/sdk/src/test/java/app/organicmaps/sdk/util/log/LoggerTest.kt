package app.organicmaps.sdk.util.log

import java.io.File
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowLog
import org.robolectric.util.ReflectionHelpers

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [28])
class LoggerTest {
    @get:Rule
    val logsFolder = TemporaryFolder()

    @After
    fun tearDown() {
        Logger.closeFileLogs()
        ReflectionHelpers.setField(LogsManager.INSTANCE, "mIsFileLoggingEnabled", false)
        ReflectionHelpers.setField(LogsManager.INSTANCE, "mLogsFolder", null)
    }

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

    @Test
    fun writesSystemInformationWhenExistingLogFileIsReopened() {
        // LogsManager can't be initialized here because it calls native code.
        ReflectionHelpers.setField(LogsManager.INSTANCE, "mApplicationContext", RuntimeEnvironment.getApplication())
        ReflectionHelpers.setField(LogsManager.INSTANCE, "mLogsFolder", logsFolder.root.path)
        ReflectionHelpers.setField(LogsManager.INSTANCE, "mIsFileLoggingEnabled", true)

        Logger.e(TAG, "first")
        // The next app process, possibly of another version, appends to the same file.
        Logger.closeFileLogs()
        Logger.e(TAG, "second")
        Logger.closeFileLogs()

        val sessions = File(logsFolder.root, "app.log").readText().split("App version: ")
        assertEquals(3, sessions.size)
        assertTrue(sessions[1], sessions[1].contains(": first") && !sessions[1].contains(": second"))
        assertTrue(sessions[2], sessions[2].contains(": second"))
    }

    private companion object {
        const val TAG = "LoggerTest"
    }
}
