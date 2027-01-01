package app.organicmaps.bookmarks

import android.app.Application
import android.view.ContextThemeWrapper
import android.view.LayoutInflater
import android.view.ViewGroup
import android.widget.TextView
import androidx.core.view.descendants
import app.organicmaps.R
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = Application::class)
class BookmarksListLoadingTest {
    @Test
    fun listLoadingPlaceholderShowsTheWaitMessage() {
        val context = ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme)
        val view = requireNotNull(BookmarksListFragment().onCreateView(LayoutInflater.from(context), null, null))
        val loading = view.findViewById<ViewGroup>(R.id.placeholder_loading)
        val label = loading.descendants.filterIsInstance<TextView>().single()

        assertEquals(context.getString(R.string.please_wait), label.text)
    }
}
