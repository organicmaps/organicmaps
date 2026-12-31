package app.organicmaps.intent.geo

import android.content.Intent
import app.organicmaps.intent.geo.enums.Enums
import app.organicmaps.intent.geo.navigation.Avoid
import app.organicmaps.intent.geo.navigation.Destination
import app.organicmaps.intent.geo.navigation.TravelMode
import app.organicmaps.intent.geo.navigation.UserIntent
import app.organicmaps.sdk.util.log.Logger

/**
 * Use a navigation intent to fulfill a user's request to navigate to a specific destination. This destination can
 * either be a single location (address) or multiple locations (for example, coffee shops and gas stations).
 *
 * Intent data follows a URI format specified for each intent.
 *
 * @see <a href="https://developer.android.com/develop/devices/assistant/intents-assistant-nav-app#intent-format">
 *     Intent format</a>
 */
class GeoNavigationIntent private constructor(
    val destination: Destination,
    val intent: UserIntent,
    val avoidList: List<Avoid>,
    val travelMode: TravelMode?,
    /** Used for logging the source of entry.
     *
     * Possible values: assistant. */
    val entry: String?,
) {
    companion object {
        private val TAG: String = GeoNavigationIntent::class.java.simpleName
        private val SUPPORTED_ACTIONS =
            setOf("androidx.car.app.action.NAVIGATE", "android.intent.action.NAVIGATE")
        private val SUPPORTED_SCHEMES = setOf("geo", "geo.offline")
        private const val ENTRY_KEY = "entry"

        fun fromIntent(intent: Intent): GeoNavigationIntent? {
            if (!SUPPORTED_ACTIONS.contains(intent.action)) return null

            if (!SUPPORTED_SCHEMES.contains(intent.scheme)) return null

            // The core takes q=lat,lon for the position.
            val geoUri = parseGeoUri(intent)
            if ((geoUri.lat.isNaN() || geoUri.lon.isNaN()) && geoUri.query == null) {
                return null
            }
            val queryParameters = getQueryParameters(intent)
            val userIntent = parseUserIntent(queryParameters[UserIntent.KEY])
            val avoidList = parseAvoidList(queryParameters[Avoid.KEY])
            val travelMode = parseTravelMode(queryParameters[TravelMode.KEY])
            val entry = queryParameters[ENTRY_KEY]
            val destination = Destination(geoUri.lat, geoUri.lon, geoUri.query, geoUri.label)
            return GeoNavigationIntent(destination, userIntent, avoidList, travelMode, entry)
        }

        private fun parseUserIntent(userIntentStr: String?): UserIntent {
            if (userIntentStr.isNullOrEmpty()) return UserIntent.Navigation

            return Enums.fromRaw<UserIntent>(userIntentStr) ?: run {
                Logger.w(TAG, "Unknown user intent: $userIntentStr")
                UserIntent.Navigation
            }
        }

        private fun parseAvoidList(avoidListStr: String?): List<Avoid> {
            if (avoidListStr.isNullOrEmpty()) return emptyList()

            return avoidListStr.mapNotNull { item ->
                Enums.fromRaw<Avoid>(item) ?: run {
                    Logger.w(TAG, "Unknown avoid item: $item")
                    null
                }
            }
        }

        private fun parseTravelMode(travelModeStr: String?): TravelMode? {
            if (travelModeStr.isNullOrEmpty()) return null

            val rawMode = travelModeStr.singleOrNull()
            val travelMode = rawMode?.let { Enums.fromRaw<TravelMode>(it) }
            if (travelMode == null) {
                val reason = if (rawMode == null) "Invalid" else "Unknown"
                Logger.w(TAG, "$reason travel mode: $travelModeStr")
            }
            return travelMode
        }
    }
}
