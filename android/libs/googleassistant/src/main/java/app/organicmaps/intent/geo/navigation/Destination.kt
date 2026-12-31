package app.organicmaps.intent.geo.navigation

/**
 * A place to navigate to or to stop at.
 *
 * Without a [query], the place is at the coordinates. With a [query], the place is resolved from it, with search biased
 * to the coordinates if they are given, e.g. where the user is.
 *
 * @property lat   latitude or NaN.
 * @property lon   longitude or NaN.
 * @property query the searched place.
 * @property label the name of the place at the coordinates, e.g. from `q=lat,lon(name)`.
 *
 * @see <a href="https://developer.android.com/develop/devices/assistant/intents-assistant-nav-app#supplied-parameters">
 *     Location query or geographical coordinates</a>
 */
data class Destination(val lat: Double, val lon: Double, val query: String?, val label: String?)
