package app.organicmaps.intent.geo

import android.net.Uri
import app.organicmaps.sdk.api.ApiController
import app.organicmaps.sdk.api.ParsedGeoUrl
import org.robolectric.annotation.Implementation
import org.robolectric.annotation.Implements

@Implements(ApiController::class)
@Suppress("UtilityClassWithPublicConstructor") // Robolectric shadows require an instantiable class, not an object.
class ApiControllerMock {
    companion object {
        private val geoUrls = mutableMapOf<String, ParsedGeoUrl?>()

        /** Like the core, takes the query from `q`. Null coordinates make the URL unparseable. */
        fun mockLatLon(url: String, latLon: DoubleArray?) {
            geoUrls[url] = latLon?.let { ParsedGeoUrl(it[0], it[1], queryOf(url), "") }
        }

        fun mockGeoUrl(url: String, lat: Double, lon: Double, query: String = "", label: String = "") {
            geoUrls[url] = ParsedGeoUrl(lat, lon, query, label)
        }

        fun reset() {
            geoUrls.clear()
        }

        // Without a mock, the URL has no position, like geo:0,0?q=Cafe.
        @Implementation
        @JvmStatic
        fun nativeParseGeoUrl(url: String): ParsedGeoUrl? = if (url in geoUrls) {
            geoUrls[url]
        } else {
            queryOf(url).takeIf { it.isNotEmpty() }?.let { ParsedGeoUrl(Double.NaN, Double.NaN, it, "") }
        }

        private fun queryOf(url: String): String {
            val q = url.substringAfter('?', "").split('&').firstOrNull { it.startsWith("q=") } ?: return ""
            return Uri.decode(q.removePrefix("q=").replace('+', ' '))
        }
    }
}
