package app.organicmaps.bookmarks

import android.view.View
import app.organicmaps.R
import app.organicmaps.sdk.bookmarks.data.BookmarkManager

internal class AreaViewHolder(itemView: View) : Holders.HideableViewHolder(itemView) {
    override fun bind(position: SectionPosition, sectionsDataSource: BookmarkListAdapter.SectionsDataSource) {
        val areaId = sectionsDataSource.getAreaId(position)
        val area = checkNotNull(BookmarkManager.INSTANCE.getAreaInfo(areaId)) { "Area $areaId no longer exists" }
        val name = area.displayName(itemView.context)
        bindRow(name, null, area.color, area.isVisible, R.string.hide_area, R.string.show_area)
    }
}
