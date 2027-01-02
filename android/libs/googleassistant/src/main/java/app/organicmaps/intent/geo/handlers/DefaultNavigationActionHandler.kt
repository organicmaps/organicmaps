package app.organicmaps.intent.geo.handlers

import app.organicmaps.intent.geo.navigation.Avoid
import app.organicmaps.intent.geo.navigation.Destination
import app.organicmaps.intent.geo.navigation.TravelMode
import app.organicmaps.sdk.util.log.Logger

class DefaultNavigationActionHandler : NavigationActionHandler {
    override fun navigate(destination: Destination, avoid: List<Avoid>, travelMode: TravelMode?) {
        Logger.d(TAG, "Not implemented: navigate to $destination avoid=$avoid, travelMode=$travelMode")
    }

    override fun addStop(stop: Destination) {
        Logger.d(TAG, "Not implemented: add stop at $stop")
    }

    override fun showDirections(destination: Destination, avoid: List<Avoid>, travelMode: TravelMode?) {
        Logger.d(TAG, "Not implemented: show directions to $destination avoid=$avoid, travelMode=$travelMode")
    }

    companion object {
        private val TAG: String = DefaultNavigationActionHandler::class.java.simpleName
    }
}
