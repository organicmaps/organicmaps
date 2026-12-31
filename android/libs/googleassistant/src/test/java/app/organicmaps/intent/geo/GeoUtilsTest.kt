package app.organicmaps.intent.geo

import android.content.Intent
import android.net.Uri
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(shadows = [ApiControllerMock::class])
class GeoUtilsTest {
    @Before
    fun setUp() {
        ApiControllerMock.reset()
    }

    @Test
    fun getQueryParameters_decodesAndIgnoresInvalidPairs() {
        val params = getQueryParameters(
            Intent(Intent.ACTION_VIEW).apply {
                data = Uri.parse("geo:0,0?q=Main%20Street&empty=&flag&encoded=a%2Bb")
            },
        )

        assertEquals("Main Street", params["q"])
        assertEquals("", params["empty"])
        assertEquals("a+b", params["encoded"])
        assertTrue(params.containsKey("flag"))
    }

    @Test
    fun getQueryParameters_returnsEmptyForMissingQueryOrData() {
        assertTrue(getQueryParameters(Intent(Intent.ACTION_VIEW)).isEmpty())
        assertTrue(
            getQueryParameters(
                Intent(Intent.ACTION_VIEW).apply {
                    data = Uri.parse("geo:0,0")
                },
            ).isEmpty(),
        )
    }

    @Test
    fun getQueryParameters_skipsNameWhenValueLookupReturnsNull() {
        // A literal (unescaped) '+' in a parameter name is listed by queryParameterNames as-is, but
        // getQueryParameter() re-encodes the key before matching it against the raw query, turning '+'
        // into "%2B" and failing to find a match, so it returns null for a name that IS present.
        val params = getQueryParameters(
            Intent(Intent.ACTION_VIEW).apply {
                data = Uri.parse("geo:0,0?q=Main%20Street&a+b=1")
            },
        )

        assertEquals("Main Street", params["q"])
        assertTrue(!params.containsKey("a+b"))
    }

    @Test
    fun parseGeoUri_returnsValidCoordinatesWhenOnlyLatIsZero() {
        // 0 latitude (the equator) is a legitimate coordinate on its own and must not be treated as unresolved.
        val uri = Uri.parse("geo:0,1.1")
        ApiControllerMock.mockLatLon(
            uri.toString(),
            listOf(0.0, 1.1).toDoubleArray(),
        )
        val coordinates = parseGeoUri(
            Intent(Intent.ACTION_VIEW).apply { data = uri },
        )

        assertEquals(0.0, coordinates.lat, 0.0)
        assertEquals(1.1, coordinates.lon, 0.0)
    }

    @Test
    fun parseGeoUri_returnsValidCoordinatesWhenOnlyLonIsZero() {
        // 0 longitude (the prime meridian) is a legitimate coordinate on its own and must not be treated as unresolved.
        val uri = Uri.parse("geo:1.1,0")
        ApiControllerMock.mockLatLon(
            uri.toString(),
            listOf(1.1, 0.0).toDoubleArray(),
        )
        val coordinates = parseGeoUri(
            Intent(Intent.ACTION_VIEW).apply { data = uri },
        )

        assertEquals(1.1, coordinates.lat, 0.0)
        assertEquals(0.0, coordinates.lon, 0.0)
    }

    @Test
    fun parseGeoUri_returnsInvalidCoordinatesWhenLatLonAreZeros() {
        // (0, 0) is the sentinel used for "no coordinates provided", e.g. `geo:0,0?q=...`.
        val uri = Uri.parse("geo:0,0?q=Main%20Street")
        ApiControllerMock.mockLatLon(
            uri.toString(),
            doubleArrayOf(Double.NaN, Double.NaN),
        )
        val coordinates = parseGeoUri(
            Intent(Intent.ACTION_VIEW).apply { data = uri },
        )

        assertTrue(coordinates.lat.isNaN())
        assertTrue(coordinates.lon.isNaN())
    }

    @Test
    fun parseGeoUri_returnsInvalidCoordinatesWhenNoData() {
        val coordinates = parseGeoUri(
            Intent(Intent.ACTION_VIEW),
        )

        assertTrue(coordinates.lat.isNaN())
        assertTrue(coordinates.lon.isNaN())
    }

    @Test
    fun parseGeoUri_returnsInvalidCoordinatesForBadInput() {
        val uri = Uri.parse("geo:broken")
        ApiControllerMock.mockLatLon(
            uri.toString(),
            listOf(Double.NaN, Double.NaN).toDoubleArray(),
        )
        val invalid = parseGeoUri(
            Intent(Intent.ACTION_VIEW).apply {
                data = uri
            },
        )

        assertTrue(invalid.lat.isNaN())
        assertTrue(invalid.lon.isNaN())
    }

    @Test
    fun parseGeoUri_returnsInvalidCoordinatesWhenNativeParsingReturnsNull() {
        val uri = Uri.parse("geo:unparseable")
        ApiControllerMock.mockLatLon(uri.toString(), null)
        val coordinates = parseGeoUri(
            Intent(Intent.ACTION_VIEW).apply { data = uri },
        )

        assertTrue(coordinates.lat.isNaN())
        assertTrue(coordinates.lon.isNaN())
    }

    @Test
    fun parseGeoUri_takesTheQueryAndTheLabelFromTheCore() {
        val position = Uri.parse("geo:0,0?q=12.34,56.78(Home)")
        ApiControllerMock.mockGeoUrl(position.toString(), 12.34, 56.78, label = "Home")
        val blank = Uri.parse("geo:1,2?q=+")
        ApiControllerMock.mockGeoUrl(blank.toString(), 1.0, 2.0, query = " ")

        assertEquals(
            GeoUri(12.34, 56.78, null, "Home"),
            parseGeoUri(Intent(Intent.ACTION_VIEW).apply { data = position }),
        )
        assertEquals(GeoUri(1.0, 2.0, null, null), parseGeoUri(Intent(Intent.ACTION_VIEW).apply { data = blank }))
    }
}
