package app.organicmaps.bookmarks

import android.annotation.SuppressLint
import android.app.Application
import androidx.lifecycle.SavedStateHandle
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = Application::class)
class BookmarksListViewModelTest {
    // Simulates an activity recreated by the system: only the saved state survives.
    @SuppressLint("RestrictedApi")
    @Test
    fun areaSelectionSurvivesRecreation() {
        val handle = SavedStateHandle()
        val viewModel = BookmarksListViewModel(handle)
        viewModel.setMode(true)
        viewModel.trackIds.add(3)
        viewModel.areaIds.add(3)
        viewModel.areaIds.add(5)

        val restoredHandle = SavedStateHandle.createHandle(handle.savedStateProvider().saveState(), null)
        val restored = BookmarksListViewModel(restoredHandle)

        assertEquals(setOf(3L), restored.trackIds)
        assertEquals(setOf(3L, 5L), restored.areaIds)
        assertEquals(3, restored.selectedCount)
    }
}
