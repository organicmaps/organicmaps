package app.organicmaps.bookmarks

import android.app.Application
import android.content.Context
import android.os.Bundle
import androidx.fragment.app.FragmentActivity
import app.organicmaps.MwmApplication
import app.organicmaps.base.BaseMwmRecyclerFragment
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory
import app.organicmaps.sdk.bookmarks.data.CategoryDataSource
import app.organicmaps.sdk.bookmarks.data.SortedBlock
import app.organicmaps.sdk.location.LocationHelper
import app.organicmaps.widget.placepage.EditBookmarkFragment
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.ArgumentMatchers.any
import org.mockito.Mockito.CALLS_REAL_METHODS
import org.mockito.Mockito.doAnswer
import org.mockito.Mockito.doReturn
import org.mockito.Mockito.mock
import org.mockito.Mockito.mockStatic
import org.mockito.Mockito.verify
import org.mockito.Mockito.`when`
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = Application::class)
class BookmarksListFragmentSortingTest {
    private val category: BookmarkCategory = mock(BookmarkCategory::class.java).also {
        `when`(it.bookmarkIds).thenReturn(longArrayOf())
        `when`(it.trackIds).thenReturn(longArrayOf())
        `when`(it.areaIds).thenReturn(longArrayOf(AREA_ID))
    }

    private val adapter = BookmarkListAdapter(CategoryDataSource(category))

    private val activity = mock(FragmentActivity::class.java)

    private val fragment = mock(BookmarksListFragment::class.java, CALLS_REAL_METHODS).also {
        doReturn(activity).`when`(it).requireActivity()
        setField(BaseMwmRecyclerFragment::class.java, it, "mAdapter", adapter)
        setField(BookmarksListFragment::class.java, it, "mCategoryDataSource", CategoryDataSource(category))
    }

    @Test
    fun movingTheOnlyDatedAreaDuringASortByDateDropsThatSort() {
        `when`(category.hasLastSortingType()).thenReturn(true)
        `when`(category.lastSortingType).thenReturn(BookmarkCategory.SortingType.BY_TIME)
        `when`(category.getAvailableSortingTypes(false)).thenReturn(intArrayOf(BookmarkCategory.SortingType.BY_NAME))
        doReturn(mock(Context::class.java)).`when`(fragment).requireContext()
        setField(BookmarksListFragment::class.java, fragment, "mLastSortTimestamp", PENDING_SORT)

        withLocationHelper { fragment.resortIfSorted() }
        fragment.onBookmarksSortingCompleted(sortedAreas(DATED_AREA_ID, AREA_ID), PENDING_SORT)

        assertFalse(adapter.isSortedResults)
        assertEquals(listOf(AREA_ID), shownAreaIds())
        verify(activity).invalidateOptionsMenu()
    }

    @Test
    fun anEditBeforeTheFirstSortResultRestartsTheSavedSorting() {
        `when`(category.hasLastSortingType()).thenReturn(true)
        `when`(category.lastSortingType).thenReturn(BookmarkCategory.SortingType.BY_NAME)
        `when`(category.getAvailableSortingTypes(false)).thenReturn(intArrayOf(BookmarkCategory.SortingType.BY_NAME))
        doReturn(mock(Context::class.java)).`when`(fragment).requireContext()
        // The real onSort() asks the core for the sort; only the timestamp of the new request matters here.
        doAnswer { setField(BookmarksListFragment::class.java, fragment, "mLastSortTimestamp", RESTARTED_SORT) }
            .`when`(fragment).onSort(BookmarkCategory.SortingType.BY_NAME)
        setField(BookmarksListFragment::class.java, fragment, "mLastSortTimestamp", PENDING_SORT)
        val saved = Bundle().apply { putString(EditBookmarkFragment.RESULT_ACTION, EditBookmarkFragment.ACTION_SAVED) }

        withLocationHelper { fragment.handleEditBookmarkResult(saved) }

        fragment.onBookmarksSortingCompleted(sortedAreas(), PENDING_SORT)
        assertFalse(adapter.isSortedResults)
        fragment.onBookmarksSortingCompleted(sortedAreas(), RESTARTED_SORT)
        assertTrue(adapter.isSortedResults)
    }

    private fun sortedAreas(vararg areaIds: Long = longArrayOf(AREA_ID)) =
        arrayOf(SortedBlock("Areas", longArrayOf(), longArrayOf(), areaIds))

    private fun shownAreaIds() = (0 until adapter.itemCount)
        .filter { adapter.getItemViewType(it) == BookmarkListAdapter.TYPE_AREA }
        .map { adapter.getItemIdAt(it) }

    private fun withLocationHelper(block: () -> Unit) {
        val app = mock(MwmApplication::class.java)
        `when`(app.locationHelper).thenReturn(mock(LocationHelper::class.java))
        mockStatic(MwmApplication::class.java).use { mwmApplication ->
            mwmApplication.`when`<MwmApplication> { MwmApplication.from(any()) }.thenReturn(app)
            block()
        }
    }

    private companion object {
        const val AREA_ID = 8L
        const val DATED_AREA_ID = 9L
        const val PENDING_SORT = 42L
        const val RESTARTED_SORT = 43L

        fun setField(owner: Class<*>, target: Any, name: String, value: Any) {
            owner.getDeclaredField(name).apply { isAccessible = true }.set(target, value)
        }
    }
}
