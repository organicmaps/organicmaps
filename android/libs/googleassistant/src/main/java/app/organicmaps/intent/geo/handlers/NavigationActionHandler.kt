package app.organicmaps.intent.geo.handlers

import app.organicmaps.intent.geo.navigation.Avoid
import app.organicmaps.intent.geo.navigation.Destination
import app.organicmaps.intent.geo.navigation.TravelMode

interface NavigationActionHandler {
    /**
     * Starts turn-by-turn navigation to a destination.
     *
     * @param destination the place to navigate to.
     * @param avoid       route restrictions.
     * @param travelMode  travel mode.
     */
    fun navigate(destination: Destination, avoid: List<Avoid>, travelMode: TravelMode?)

    /**
     * Adds a stop to the current route.
     *
     * @param stop the place to stop at.
     */
    fun addStop(stop: Destination)

    /**
     * Shows directions to a destination without starting navigation.
     *
     * @param destination the place to show directions to.
     * @param avoid       route restrictions.
     * @param travelMode  travel mode.
     */
    fun showDirections(destination: Destination, avoid: List<Avoid>, travelMode: TravelMode?)
}
