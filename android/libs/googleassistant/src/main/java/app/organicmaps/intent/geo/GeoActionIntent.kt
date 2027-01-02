package app.organicmaps.intent.geo

import android.content.Intent
import app.organicmaps.intent.geo.action.AccidentType
import app.organicmaps.intent.geo.action.ActionType
import app.organicmaps.intent.geo.action.HazardType
import app.organicmaps.intent.geo.action.LocationOnRoad
import app.organicmaps.intent.geo.action.RoadClosureType
import app.organicmaps.intent.geo.action.RoadDirection
import app.organicmaps.intent.geo.action.TrafficType
import app.organicmaps.intent.geo.enums.Enums
import app.organicmaps.sdk.util.log.Logger

/**
 * Use a custom intent for custom actions like reporting accidents and ending navigation.
 * The main action type is defined by the act query parameter.
 * You can set additional parameters depending on the action type.
 *
 * Android Auto passes the actions in navigation intents instead, with undocumented numbers for the action types,
 * e.g. google.maps://maps.google.com/?act=5&notts=1.
 *
 * @see <a href="https://developer.android.com/develop/devices/assistant/intents-assistant-nav-app#custom-action-intent-format">
 *     Intent format</a>
 *
 * @see <a href="https://developer.android.com/training/cars/platforms/automotive-os/android-intents-automotive#action-intents">
 *     Android automotive intent parameters</a>
 */
@Suppress("MaxLineLength") // Long @see URLs cannot be wrapped without breaking the link.
class GeoActionIntent
@Suppress("LongParameterList")
private constructor(
    val actionType: ActionType,
    /** Supported action types:
     *
     * @see ActionType.ReportCrash
     */
    val accidentType: AccidentType?,
    /** Supported action types:
     *
     * @see ActionType.ReportHazard
     */
    val hazardType: HazardType?,
    /** Supported action types:
     *
     * @see ActionType.ReportHazard
     */
    val locationOnRoad: LocationOnRoad?,
    /** Supported action types:
     *
     * @see ActionType.ReportRoadClosure
     */
    val roadClosureType: RoadClosureType?,
    /** Supported action types:
     *
     * @see ActionType.ReportTraffic
     */
    val trafficType: TrafficType?,
    /** Supported action types:
     *
     * @see ActionType.ReportCrash
     *
     * @see ActionType.ReportHazard
     *
     * @see ActionType.ReportPolice
     *
     * @see ActionType.ReportTraffic
     */
    val roadDirection: RoadDirection?,
    val searchId: Int,
) {
    companion object {
        private val TAG: String = GeoActionIntent::class.java.simpleName
        private val SUPPORTED_SCHEMES = setOf("geo.action", "geo.action.offline")
        private const val SEARCH_ID_KEY = "id"

        // Android Auto numbers of the action types. Some actions come as geo:0,0?act=<number>.
        private val ANDROID_AUTO_SCHEMES = setOf("google.maps", "geo", "geo.offline")
        private val ANDROID_AUTO_ACTIONS = mapOf(
            1 to ActionType.Mute,
            2 to ActionType.Unmute,
            3 to ActionType.ShowTraffic,
            4 to ActionType.HideTraffic,
            5 to ActionType.ShowSatellite,
            6 to ActionType.HideSatellite,
            7 to ActionType.ShowAlternates,
            8 to ActionType.RouteOverview,
            9 to ActionType.ExitNavigation,
            16 to ActionType.Eta,
            // Also for "recenter" and "show the map".
            18 to ActionType.FollowMode,
            28 to ActionType.FollowMode,
            35 to ActionType.AvoidTolls,
            36 to ActionType.AllowTolls,
            37 to ActionType.AvoidFerries,
            38 to ActionType.AllowFerries,
            39 to ActionType.AvoidHighways,
            40 to ActionType.AllowHighways,
            47 to ActionType.ResumeNavigation,
            49 to ActionType.ClearSearchResults,
        )

        // Android Auto asks to show the current position with geo:0,0?q=MY_LOCATION.
        private const val QUERY_KEY = "q"
        private const val MY_LOCATION_QUERY = "MY_LOCATION"

        const val DEFAULT_SEARCH_ID: Int = 0

        /**
         * Whether the intent asks for an action, including one with an unknown action type. Such intents must not be
         * taken for a route, e.g. to the 0,0 of `geo:0,0?act=<number>`.
         */
        fun isAction(intent: Intent): Boolean = when (intent.scheme) {
            in SUPPORTED_SCHEMES -> Intent.ACTION_VIEW == intent.action
            in ANDROID_AUTO_SCHEMES -> ActionType.KEY in getQueryParameters(intent)
            else -> false
        }

        fun fromIntent(intent: Intent): GeoActionIntent? {
            val queryParams = getQueryParameters(intent)
            val actionType = when (intent.scheme) {
                in SUPPORTED_SCHEMES -> if (Intent.ACTION_VIEW == intent.action) parseActionType(queryParams) else null
                in ANDROID_AUTO_SCHEMES -> parseAndroidAutoActionType(queryParams)
                else -> null
            } ?: return null

            val searchIdRaw = queryParams[SEARCH_ID_KEY]
            val searchId = if (actionType == ActionType.SelectSearchResult && searchIdRaw != null) {
                searchIdRaw.toIntOrNull()?.takeIf { it >= 0 } ?: return null
            } else {
                DEFAULT_SEARCH_ID
            }

            return GeoActionIntent(
                actionType,
                Enums.fromRaw<AccidentType>(queryParams[AccidentType.KEY]),
                Enums.fromRaw<HazardType>(queryParams[HazardType.KEY]),
                Enums.fromRaw<LocationOnRoad>(queryParams[LocationOnRoad.KEY]),
                Enums.fromRaw<RoadClosureType>(queryParams[RoadClosureType.KEY]),
                Enums.fromRaw<TrafficType>(queryParams[TrafficType.KEY]),
                Enums.fromRaw<RoadDirection>(queryParams[RoadDirection.KEY]),
                searchId,
            )
        }

        private fun parseActionType(queryParams: Map<String, String>): ActionType? =
            Enums.fromRaw<ActionType>(queryParams[ActionType.KEY]) ?: run {
                Logger.w(TAG, "Unknown action type: ${queryParams[ActionType.KEY]}")
                null
            }

        // Without the act parameter, the intent is a navigation or search one.
        private fun parseAndroidAutoActionType(queryParams: Map<String, String>): ActionType? {
            if (queryParams[QUERY_KEY] == MY_LOCATION_QUERY) return ActionType.MyLocation
            val act = queryParams[ActionType.KEY] ?: return null
            return act.toIntOrNull()?.let { ANDROID_AUTO_ACTIONS[it] } ?: run {
                Logger.w(TAG, "Unknown Android Auto action type: $act")
                null
            }
        }
    }
}
