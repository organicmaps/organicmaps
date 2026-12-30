package app.organicmaps.routing

import android.app.Application
import android.view.View
import android.widget.FrameLayout
import android.widget.TextView
import androidx.appcompat.view.ContextThemeWrapper
import androidx.core.view.drawToBitmap
import app.organicmaps.R
import app.organicmaps.sdk.routing.TransitStepInfo
import app.organicmaps.sdk.routing.TransitStepType
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = Application::class, qualifiers = "notnight")
@GraphicsMode(GraphicsMode.Mode.NATIVE)
class TransitPreviewBadgeTest {
    private val context = ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme)
    private val badge = View.inflate(context, R.layout.routing_transit_step_view, null) as TransitStepView

    @Test
    fun walkingIconHasLocalizedLabel() {
        badge.setTransitStepInfo(transitStep(TransitStepType.PEDESTRIAN))
        assertEquals(context.getString(R.string.routing_options_walking), badge.contentDescription)
    }

    @Test
    fun waypointLabelIncludesStopNumber() {
        badge.setTransitStepInfo(TransitStepInfo.intermediatePoint(1))
        assertEquals(context.getString(R.string.transit_waypoint_label, 2), badge.contentDescription)
    }

    @Test
    fun detailsAnnounceTheWaypointNumberOnceWithOrWithoutAName() {
        val steps = listOf(TransitStepInfo.intermediatePoint(0), TransitStepInfo.intermediatePoint(1))
        val adapter = TransitDetailsAdapter(steps, null, mapOf(0 to "Central Park"))
        val holder = adapter.createViewHolder(FrameLayout(context), adapter.getItemViewType(0))
        val label = holder.itemView.findViewById<TextView>(R.id.intermediate_label)

        adapter.onBindViewHolder(holder, 0)
        val stop = context.getString(R.string.transit_waypoint_label, 1)
        assertEquals("$stop, Central Park", label.contentDescription)
        val marker = holder.itemView.findViewById<View>(R.id.intermediate_badge)
        assertEquals(View.IMPORTANT_FOR_ACCESSIBILITY_NO, marker.importantForAccessibility)

        adapter.onBindViewHolder(holder, 1)
        assertEquals(context.getString(R.string.transit_waypoint_label, 2), label.text)
        assertNull(label.contentDescription)
    }

    @Test
    fun rulerAfterRideHasRoomForTheSameText() {
        val ruler = TransitStepInfo.ruler("123", "km")
        bind(ruler)
        val width = badge.width - badge.paddingStart
        badge.squeezeTo(width)
        measureAndLayout()
        val expected = badge.drawToBitmap()
        bind(transitStep(TransitStepType.BUS, "42"))
        bind(ruler)
        badge.squeezeTo(width)
        measureAndLayout()
        assertTrue(expected.sameAs(badge.drawToBitmap()))
    }

    @Test
    fun rideAfterRulerAndWaypointLooksLikeAFreshRide() {
        val ride = transitStep(TransitStepType.BUS, "42")
        bind(ride)
        val expected = badge.drawToBitmap()
        bind(TransitStepInfo.ruler("2", "km"))
        bind(TransitStepInfo.intermediatePoint(0))
        bind(ride)
        assertTrue(expected.sameAs(badge.drawToBitmap()))
    }

    private fun bind(step: TransitStepInfo) {
        badge.setTransitStepInfo(step)
        measureAndLayout()
    }

    private fun measureAndLayout() {
        badge.forceLayout()
        badge.measure(0, 0)
        badge.layout(0, 0, badge.measuredWidth, badge.measuredHeight)
    }
}
