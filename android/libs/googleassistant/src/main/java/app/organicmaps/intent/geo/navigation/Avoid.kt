package app.organicmaps.intent.geo.navigation

import app.organicmaps.intent.geo.enums.CharEnum
import app.organicmaps.sdk.settings.RoadType

/**
 * @see <a href="https://developer.android.com/develop/devices/assistant/intents-assistant-nav-app#avoid">Avoid</a>
 */
enum class Avoid(override val raw: Char, val roadType: RoadType) : CharEnum {
    Ferries('f', RoadType.Ferry),
    Highways('h', RoadType.Motorway),
    Tolls('t', RoadType.Toll),
    ;

    companion object {
        const val KEY: String = "avoid"
    }
}
