package app.organicmaps.wear.protocol

/**
 * Wire contract shared by the phone bridge and the watch app: Data Layer paths and payload keys,
 * plus a protocol version so the two independently-updatable APKs can detect a mismatch.
 */
object WearNavigationData {
    const val CAPABILITY_PHONE_APP = "organic_maps_phone_app"

    // Dynamic: advertised by the watch only while its UI is listening for navigation.
    const val CAPABILITY_ACTIVE_WATCH_UI = "organic_maps_active_navigation_watch_ui"
    const val PATH_NAVIGATION_STATE = "/organicmaps/navigation/state"

    // MessageClient path for transient navigation details sent on source updates and resends.
    const val PATH_NAVIGATION_DETAILS = "/organicmaps/navigation/details"

    // MessageClient path the watch screen sends to while it shows navigation. A running phone app that no longer
    // navigates writes the end of navigation again. Delivery starts a phone app that died during navigation,
    // whose startup publishes the current mode. The phone's manifest repeats this path.
    const val PATH_NAVIGATION_SYNC = "/organicmaps/navigation/sync"

    const val PATH_NAVIGATION_TURN_ALERT = "/organicmaps/navigation/turn_alert"

    // Bump only for incompatible changes. Decoders ignore unknown keys, so additive keys need no bump;
    // a bump makes peers on the previous version treat the payload as unavailable.
    const val VERSION = 1

    const val KEY_VERSION = "version"
    const val KEY_MODE = "mode"

    const val KEY_DISTANCE_TO_TURN_VALUE = "distance_to_turn_value"
    const val KEY_DISTANCE_TO_TURN_UNIT = "distance_to_turn_unit"
    const val KEY_NEXT_STREET = "next_street"
    const val KEY_REMAINING_DISTANCE_VALUE = "remaining_distance_value"
    const val KEY_REMAINING_DISTANCE_UNIT = "remaining_distance_unit"
    const val KEY_REMAINING_TIME_SECONDS = "remaining_time_seconds"
    const val KEY_TURN = "turn"
    const val KEY_ROUNDABOUT_EXIT = "roundabout_exit"
}
