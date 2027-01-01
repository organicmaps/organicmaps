package app.organicmaps.editor

import android.app.LocaleManager
import android.os.LocaleList
import android.os.SystemClock
import androidx.test.filters.SdkSuppress
import androidx.test.platform.app.InstrumentationRegistry
import app.organicmaps.MwmApplication
import app.organicmaps.sdk.editor.Editor
import java.util.Locale
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/** Run manually on API 33 or newer. CI runs only the SDK instrumentation suite. */
@SdkSuppress(minSdkVersion = 33)
class EditorLocaleTest {
    private val instrumentation = InstrumentationRegistry.getInstrumentation()
    private val app = MwmApplication.from(instrumentation.targetContext)

    @Test
    fun reopeningCuisinesUsesTheCurrentAppLanguage() {
        val ready = CountDownLatch(1)
        instrumentation.runOnMainSync {
            app.initOrganicMaps()
            app.mapsReadiness.runWhenReady(ready::countDown)
        }
        assertTrue(ready.await(30, TimeUnit.SECONDS))

        val manager = app.getSystemService(LocaleManager::class.java)
        val original = manager.applicationLocales
        try {
            for ((tag, label) in listOf("en-US" to "African", "pl-PL" to "Kuchnia afrykańska")) {
                manager.applicationLocales = LocaleList.forLanguageTags(tag)
                val deadline = SystemClock.uptimeMillis() + 5_000
                while (Locale.getDefault().toLanguageTag() != tag) {
                    assertTrue("Waiting for $tag", SystemClock.uptimeMillis() < deadline)
                    SystemClock.sleep(50)
                }
                instrumentation.waitForIdleSync()
                val cuisine = Editor.nativeGetCuisines().first { it.key == "african" }
                assertEquals(label, cuisine.value)
            }
        } finally {
            manager.applicationLocales = original
        }
    }
}
