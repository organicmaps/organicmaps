package app.organicmaps

import android.app.Application
import android.view.ContextThemeWrapper
import android.view.LayoutInflater
import app.organicmaps.routing.RouteElevationChartControllerTest
import app.organicmaps.sdk.bookmarks.data.ElevationInfo
import app.organicmaps.sdk.bookmarks.data.Track
import app.organicmaps.sdk.bookmarks.data.TrackStatistics
import app.organicmaps.widget.placepage.ElevationProfileChart
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.Mockito.mock
import org.mockito.Mockito.`when`
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(
    sdk = [34],
    application = Application::class,
    shadows = [
        RouteElevationChartControllerTest.Units::class,
        RouteElevationChartControllerTest.Formatting::class,
        RouteElevationChartControllerTest.AltitudeFormatting::class,
    ],
)
class ChartControllerTest {
    @Test
    fun currentPositionPrecedesTheSelectionOnlyWhileOnTrack() {
        val context = ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme)
        val root = LayoutInflater.from(context).inflate(R.layout.elevation_profile, null)
        val chart = root.findViewById<ElevationProfileChart>(R.id.elevation_profile_chart)
        val controller = ChartController(root)
        val track = mock(Track::class.java)
        `when`(track.elevationActivePointDistance).thenReturn(75.0)
        `when`(track.elevationCurPositionDistance).thenReturn(25.0)
        val points = arrayOf(ElevationInfo.Point(0.0, 100), ElevationInfo.Point(100.0, 200))
        controller.setData(track, ElevationInfo(points, 0, doubleArrayOf()), mock(TrackStatistics::class.java))
        assertEquals(listOf(25f, 75f), chart.highlighted.map { it.x })

        chart.highlightValue(null, true)
        assertEquals(25f, chart.highlighted.single().x, 0f)
        `when`(track.elevationCurPositionDistance).thenReturn(-1.0)
        controller.onCurrentPositionChanged()
        assertEquals(75f, chart.highlighted.single().x, 0f)
        chart.highlightValue(null, true)
        assertTrue(chart.highlighted.isNullOrEmpty())

        `when`(track.elevationCurPositionDistance).thenReturn(30.0)
        controller.onCurrentPositionChanged()
        assertEquals(listOf(30f, 75f), chart.highlighted.map { it.x })
    }
}
