package app.organicmaps.intent.geo

import android.content.Intent
import app.organicmaps.sdk.api.ApiController

/**
 * A geo URI as the core parses geo links.
 *
 * @property lat   latitude or NaN.
 * @property lon   longitude or NaN.
 * @property query the searched place, null if `q` is missing or holds the position.
 * @property label the name of the place, e.g. from `q=lat,lon(name)`.
 */
internal data class GeoUri(val lat: Double, val lon: Double, val query: String?, val label: String?)

internal fun parseGeoUri(intent: Intent): GeoUri {
    val data = intent.data ?: return NO_GEO_URI
    // Offline intents use the geo URI grammar.
    val url = if (data.scheme == "geo.offline") data.buildUpon().scheme("geo").build().toString() else data.toString()
    val parsed = ApiController.nativeParseGeoUrl(url) ?: return NO_GEO_URI
    return GeoUri(parsed.mLat, parsed.mLon, parsed.mQuery.ifBlank { null }, parsed.mLabel.ifBlank { null })
}

private val NO_GEO_URI = GeoUri(Double.NaN, Double.NaN, null, null)
