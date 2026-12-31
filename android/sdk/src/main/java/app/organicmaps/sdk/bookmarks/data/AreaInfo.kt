package app.organicmaps.sdk.bookmarks.data

import androidx.annotation.ColorInt
import androidx.annotation.Keep

/**
 * A snapshot of a polygon area saved in a bookmark category. Change it via [BookmarkManager].
 * Area ids are numbered independently of bookmark and track ids.
 */
@Keep
data class AreaInfo(
    val areaId: Long,
    val categoryId: Long,
    val name: String,
    val description: String,
    @get:ColorInt val color: Int,
    val isVisible: Boolean,
)
