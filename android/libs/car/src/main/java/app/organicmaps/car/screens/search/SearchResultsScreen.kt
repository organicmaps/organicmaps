package app.organicmaps.car.screens.search

import app.organicmaps.sdk.bookmarks.data.MapObject

/** A screen listing search results, e.g. for the `select_search_result` action of a voice assistant. */
interface SearchResultsScreen {
    /** Receives a chosen result instead of opening its place. */
    fun interface OnPlaceSelectedListener {
        fun onPlaceSelected(place: MapObject)
    }

    /**
     * Chooses the entry at a zero-based position of the shown list, like a tap on it.
     *
     * @return `false` if the list has no such entry.
     */
    fun selectResult(index: Int): Boolean
}
