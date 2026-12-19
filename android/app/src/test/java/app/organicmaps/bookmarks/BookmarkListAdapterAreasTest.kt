package app.organicmaps.bookmarks

import android.app.Application
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory
import app.organicmaps.sdk.bookmarks.data.SortedBlock
import app.organicmaps.sdk.content.DataSource
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.Mockito.mock
import org.mockito.Mockito.`when`
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = Application::class)
class BookmarkListAdapterAreasTest {
    // The core numbers bookmarks, tracks and areas independently, so all of them share an id here.
    private val category: BookmarkCategory = mock(BookmarkCategory::class.java).also {
        `when`(it.bookmarkIds).thenReturn(longArrayOf(SHARED_ID))
        `when`(it.trackIds).thenReturn(longArrayOf(SHARED_ID))
        `when`(it.areaIds).thenReturn(longArrayOf(SHARED_ID, AREA_ID))
    }

    private val adapter = BookmarkListAdapter(
        object : DataSource<BookmarkCategory> {
            override fun getData() = category

            override fun invalidate() = Unit
        },
    )

    @Test
    fun areasFollowBookmarks() {
        // Description, tracks, bookmarks and areas, each with its title row.
        assertEquals(9, adapter.itemCount)
        assertEquals(BookmarkListAdapter.TYPE_SECTION, adapter.getItemViewType(6))
        assertEquals(BookmarkListAdapter.TYPE_AREA, adapter.getItemViewType(7))
        assertEquals(BookmarkListAdapter.TYPE_AREA, adapter.getItemViewType(8))
        assertEquals(AREA_ID, adapter.getItemIdAt(8))

        assertEquals(3, adapter.getPositionById(SHARED_ID, BookmarkListAdapter.TYPE_TRACK))
        assertEquals(5, adapter.getPositionById(SHARED_ID, BookmarkListAdapter.TYPE_BOOKMARK))
        assertEquals(7, adapter.getPositionById(SHARED_ID, BookmarkListAdapter.TYPE_AREA))
    }

    @Test
    fun areasAreSelectable() {
        assertEquals(4, adapter.selectableCount)
        val bookmarkIds = mutableListOf<Long>()
        val trackIds = mutableListOf<Long>()
        val areaIds = mutableListOf<Long>()
        adapter.collectSelectableIds(bookmarkIds, trackIds, areaIds)
        assertEquals(listOf(SHARED_ID), bookmarkIds)
        assertEquals(listOf(SHARED_ID), trackIds)
        assertEquals(listOf(SHARED_ID, AREA_ID), areaIds)
    }

    @Test
    fun sortedListShowsAreasInCoreOrder() {
        adapter.setSortedResults(
            arrayOf(
                SortedBlock("Today", longArrayOf(SHARED_ID), longArrayOf(), longArrayOf()),
                SortedBlock("Areas", longArrayOf(), longArrayOf(), longArrayOf(AREA_ID, SHARED_ID)),
            ),
        )

        // Description, then each sorted block with its title row.
        assertEquals(7, adapter.itemCount)
        assertEquals(BookmarkListAdapter.TYPE_AREA, adapter.getItemViewType(5))
        assertEquals(AREA_ID, adapter.getItemIdAt(5))
        assertEquals(SHARED_ID, adapter.getItemIdAt(6))
        assertEquals(3, adapter.selectableCount)
        val areaIds = mutableListOf<Long>()
        adapter.collectSelectableIds(mutableListOf(), mutableListOf(), areaIds)
        assertEquals(listOf(AREA_ID, SHARED_ID), areaIds)
    }

    @Test
    fun deletedAreasArePrunedFromSortedBlocks() {
        adapter.setSortedResults(
            arrayOf(
                SortedBlock("Today", longArrayOf(SHARED_ID), longArrayOf(), longArrayOf()),
                SortedBlock("Areas", longArrayOf(), longArrayOf(), longArrayOf(AREA_ID, SHARED_ID)),
            ),
        )

        adapter.removeDeletedItem(AREA_ID, BookmarkListAdapter.TYPE_AREA)
        adapter.refreshDataSource()

        assertEquals(6, adapter.itemCount)
        assertEquals(BookmarkListAdapter.TYPE_BOOKMARK, adapter.getItemViewType(3))
        assertEquals(BookmarkListAdapter.TYPE_AREA, adapter.getItemViewType(5))
        assertEquals(SHARED_ID, adapter.getItemIdAt(5))

        adapter.removeDeletedItems(emptySet(), emptySet(), setOf(SHARED_ID))
        adapter.refreshDataSource()

        assertTrue(adapter.isSortedResults)
        assertEquals(4, adapter.itemCount)
        assertEquals(BookmarkListAdapter.TYPE_BOOKMARK, adapter.getItemViewType(3))
    }

    @Test
    fun deletingTheLastSortedAreaDropsTheSortedResults() {
        adapter.setSortedResults(arrayOf(SortedBlock("Areas", longArrayOf(), longArrayOf(), longArrayOf(AREA_ID))))

        adapter.removeDeletedItem(AREA_ID, BookmarkListAdapter.TYPE_AREA)

        assertFalse(adapter.isSortedResults)
    }

    @Test
    fun deletedAreaLeavesTrackWithItsIdSorted() {
        adapter.setSortedResults(arrayOf(SortedBlock("Tracks", longArrayOf(), longArrayOf(SHARED_ID), longArrayOf())))

        adapter.removeDeletedItem(SHARED_ID, BookmarkListAdapter.TYPE_AREA)

        assertTrue(adapter.isSortedResults)
        assertEquals(3, adapter.getPositionById(SHARED_ID, BookmarkListAdapter.TYPE_TRACK))
    }

    private companion object {
        const val SHARED_ID = 7L
        const val AREA_ID = 8L
    }
}
