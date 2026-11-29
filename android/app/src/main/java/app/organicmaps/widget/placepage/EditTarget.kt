package app.organicmaps.widget.placepage

import android.content.Context
import android.graphics.drawable.Drawable
import androidx.annotation.StringRes
import app.organicmaps.R
import app.organicmaps.bookmarks.displayName
import app.organicmaps.sdk.bookmarks.data.AreaInfo
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory
import app.organicmaps.sdk.bookmarks.data.BookmarkInfo
import app.organicmaps.sdk.bookmarks.data.BookmarkManager
import app.organicmaps.sdk.bookmarks.data.Icon
import app.organicmaps.sdk.bookmarks.data.Track
import app.organicmaps.utils.Graphics

/**
 * Uniform view over the things the bookmark editor edits: a bookmark (icon + color),
 * a track or an area (color and visibility). Encapsulates model access, save/delete flows and swatch drawing
 * so the fragment can drop its `when (type)` branches.
 */
internal sealed interface EditTarget {
    val id: Long
    val name: String
    val description: String

    @get:StringRes
    val toolbarTitleRes: Int
    var color: Int

    fun displayName(context: Context): String = name

    fun buildSwatch(context: Context): Drawable

    fun isNewlyCreated(unknownPlaceName: String): Boolean

    fun isDirty(newName: String, newDescription: String, category: BookmarkCategory): Boolean

    fun save(newName: String, newDescription: String, category: BookmarkCategory): Boolean

    fun delete()
}

/** A target hidden on the map on its own, independently of its category. */
internal interface HideableEditTarget : EditTarget {
    var stagedVisibility: Boolean

    @get:StringRes
    val hideDescriptionRes: Int

    @get:StringRes
    val showDescriptionRes: Int

    /** Runs after the rest is saved. */
    fun applyStagedVisibility()
}

internal class BookmarkEditTarget(private val info: BookmarkInfo) : EditTarget {
    override val id: Long get() = info.bookmarkId
    override val name: String get() = info.name
    override val description: String get() = info.description
    override val toolbarTitleRes: Int = R.string.placepage_edit_bookmark_button
    override var color: Int = info.icon.argb()

    override fun buildSwatch(context: Context): Drawable = Graphics.drawCircleAndImage(
        color,
        R.dimen.color_circle_size,
        info.icon.resId,
        R.dimen.bookmark_icon_size,
        context,
    )

    override fun isNewlyCreated(unknownPlaceName: String): Boolean = info.name == unknownPlaceName

    override fun isDirty(newName: String, newDescription: String, category: BookmarkCategory): Boolean =
        newName != info.name ||
            newDescription != info.description ||
            category.id != info.categoryId ||
            color != info.icon.argb()

    override fun save(newName: String, newDescription: String, category: BookmarkCategory): Boolean {
        val movedFromCategory = info.categoryId != category.id
        if (movedFromCategory) info.changeCategory(category.id)
        info.update(newName, Icon(color, info.icon.type), newDescription)
        return movedFromCategory
    }

    override fun delete() {
        BookmarkManager.INSTANCE.deleteBookmark(info.bookmarkId)
    }
}

internal class TrackEditTarget(private val data: Track) : HideableEditTarget {
    override val id: Long get() = data.trackId
    override val name: String get() = data.name
    override val description: String get() = data.description
    override val toolbarTitleRes: Int = R.string.edit_track
    override var color: Int = data.color

    override var stagedVisibility: Boolean = data.isVisible
    override val hideDescriptionRes: Int = R.string.hide_track
    override val showDescriptionRes: Int = R.string.show_track

    override fun buildSwatch(context: Context): Drawable = Graphics.drawCircle(
        color,
        R.dimen.color_circle_size,
        context.resources,
    )

    override fun isNewlyCreated(unknownPlaceName: String): Boolean = false

    override fun isDirty(newName: String, newDescription: String, category: BookmarkCategory): Boolean =
        newName != data.name ||
            newDescription != data.description ||
            category.id != data.categoryId ||
            color != data.color ||
            stagedVisibility != data.isVisible

    override fun save(newName: String, newDescription: String, category: BookmarkCategory): Boolean {
        val movedFromCategory = data.categoryId != category.id
        if (movedFromCategory) data.categoryId = category.id
        data.update(newName, color, newDescription)
        return movedFromCategory
    }

    /** Hiding the selected track closes its Place Page, so this runs after the rest is persisted. */
    override fun applyStagedVisibility() {
        if (stagedVisibility != data.isVisible) data.setVisibility(stagedVisibility)
    }

    override fun delete() {
        BookmarkManager.INSTANCE.deleteTrack(data.trackId)
    }
}

internal class AreaEditTarget(private val data: AreaInfo) : HideableEditTarget {
    override val id: Long get() = data.areaId
    override val name: String get() = data.name
    override val description: String get() = data.description
    override val toolbarTitleRes: Int = R.string.edit_area
    override var color: Int = data.color
    override var stagedVisibility: Boolean = data.isVisible
    override val hideDescriptionRes: Int = R.string.hide_area
    override val showDescriptionRes: Int = R.string.show_area

    override fun displayName(context: Context): String = data.displayName(context)

    override fun buildSwatch(context: Context): Drawable = Graphics.drawCircle(
        color,
        R.dimen.color_circle_size,
        context.resources,
    )

    override fun isNewlyCreated(unknownPlaceName: String): Boolean = false

    override fun isDirty(newName: String, newDescription: String, category: BookmarkCategory): Boolean =
        newName != data.name ||
            newDescription != data.description ||
            category.id != data.categoryId ||
            color != data.color ||
            stagedVisibility != data.isVisible

    override fun save(newName: String, newDescription: String, category: BookmarkCategory): Boolean {
        val movedFromCategory = data.categoryId != category.id
        if (movedFromCategory) {
            val none = longArrayOf()
            BookmarkManager.INSTANCE.moveBookmarksAndTracks(none, none, longArrayOf(data.areaId), category.id)
        }
        val editedName = newName.takeIf { it != data.name }
        val editedDescription = newDescription.takeIf { it != data.description }
        if (editedName != null || editedDescription != null || color != data.color) {
            BookmarkManager.INSTANCE.setAreaParams(data.areaId, editedName, editedDescription, color)
        }
        return movedFromCategory
    }

    override fun applyStagedVisibility() {
        if (stagedVisibility != data.isVisible) {
            BookmarkManager.INSTANCE.setAreaVisibility(data.areaId, stagedVisibility)
        }
    }

    override fun delete() {
        BookmarkManager.INSTANCE.deleteArea(data.areaId)
    }
}
