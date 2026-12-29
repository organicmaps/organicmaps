package app.organicmaps.wear

import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import android.widget.TextView
import app.organicmaps.wear.protocol.WearDistance
import app.organicmaps.wear.protocol.WearDistanceUnit
import app.organicmaps.wear.protocol.WearNavigationDetails
import app.organicmaps.wear.protocol.WearTurn
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import org.robolectric.annotation.LooperMode

@RunWith(RobolectricTestRunner::class)
@LooperMode(LooperMode.Mode.PAUSED)
@Config(sdk = [35])
class MainActivityTurnIconRobolectricTest : MainActivityTestBase() {
    @Test
    @Config(qualifiers = "ru-w176dp-h176dp-round-watch-xhdpi", fontScale = 1.24f)
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    fun phoneHintAndTitleAreCenteredOnSmallRoundScreen() {
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        val content = layoutWatchScreen(activity)
        val labels = views(content).filterIsInstance<TextView>()
        val title = labels.single { it.text == activity.getString(R.string.app_name) }
        val hint = labels.single { it.text == activity.getString(R.string.wear_no_phone_message) }
        assertTrue(hint.height >= hint.layout.height)
        assertEquals(title.top.toFloat(), (content.height - hint.bottom).toFloat(), 1f)
        controller.pause().stop().destroy()
    }

    @Test
    @Config(qualifiers = "pl-w176dp-h176dp-round-watch-xhdpi", fontScale = 1.24f)
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    fun largeTextLeavesRoomForTheWholeRouteSummary() {
        checkRouteLayout(R.dimen.turn_icon_size_compact)
    }

    @Test
    @Config(qualifiers = "w192dp-h192dp-round-watch-xhdpi")
    fun defaultTextKeepsFullSizeArrowOnSmallScreen() {
        checkRouteLayout(R.dimen.turn_icon_size)
    }

    @Test
    @Config(qualifiers = "w200dp-h200dp-round-watch-xhdpi", fontScale = 1.24f)
    fun largeScreenKeepsFullSizeArrowWithLargeText() {
        checkRouteLayout(R.dimen.turn_icon_size)
    }

    private fun checkRouteLayout(iconSizeRes: Int) {
        phoneOnline = true
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()
        deliverDetails(
            activity,
            WearNavigationDetails(
                distanceToTurn = WearDistance("200", WearDistanceUnit.METERS),
                nextStreet = "Aleja Komisji Edukacji Narodowej",
                remainingDistance = WearDistance("1234", WearDistanceUnit.KILOMETERS),
                remainingTimeSeconds = 45_900,
                turn = WearTurn.RIGHT,
            ),
        )

        val content = layoutWatchScreen(activity)
        val summary = views(content).filterIsInstance<TextView>().single { it.text.contains("1234") }
        assertTrue(summary.height >= summary.layout.height)
        assertEquals(activity.resources.getDimensionPixelSize(iconSizeRes), shownTurnView(activity)?.width)
        controller.pause().stop().destroy()
    }

    private fun layoutWatchScreen(activity: MainActivity): ViewGroup {
        val content = activity.findViewById<ViewGroup>(android.R.id.content)
        val diameter = activity.resources.displayMetrics.widthPixels
        val spec = View.MeasureSpec.makeMeasureSpec(diameter, View.MeasureSpec.EXACTLY)
        content.measure(spec, spec)
        content.layout(0, 0, diameter, diameter)
        return content
    }

    @Test
    fun turnShowsItsArrowInsteadOfTheTitle() {
        phoneOnline = true
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()
        assertTrue(containsText(activity.window.decorView, activity.getString(R.string.app_name)))
        assertNull(shownTurnIcon(activity))

        deliverDetails(activity, WearNavigationDetails(nextStreet = "Rue Victor Hugo", turn = WearTurn.SLIGHT_LEFT))

        assertEquals(R.drawable.ic_turn_left_slight, shownTurnIcon(activity))
        assertFalse(containsText(activity.window.decorView, activity.getString(R.string.app_name)))
        controller.pause().stop().destroy()
    }

    @Test
    fun detailsWithoutTurnHideTheArrow() {
        phoneOnline = true
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()
        deliverDetails(activity, WearNavigationDetails(nextStreet = "Rue Victor Hugo", turn = WearTurn.RIGHT))
        assertEquals(R.drawable.ic_turn_right, shownTurnIcon(activity))

        deliverDetails(activity, WearNavigationDetails(nextStreet = "Rue Victor Hugo"))

        assertNull(shownTurnIcon(activity))
        assertTrue(containsText(activity.window.decorView, "Rue Victor Hugo"))
        controller.pause().stop().destroy()
    }

    @Test
    fun roundaboutShowsItsExitNumber() {
        phoneOnline = true
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        deliverDetails(activity, WearNavigationDetails(turn = WearTurn.ROUNDABOUT, roundaboutExit = 1))
        assertEquals(R.drawable.ic_roundabout_exit_1, shownTurnIcon(activity))
        deliverDetails(activity, WearNavigationDetails(turn = WearTurn.ROUNDABOUT, roundaboutExit = 12))
        assertEquals(R.drawable.ic_roundabout_exit_12, shownTurnIcon(activity))
        assertEquals(activity.getString(R.string.wear_turn_roundabout_exit, 12), shownTurnLabel(activity))

        deliverDetails(activity, WearNavigationDetails(turn = WearTurn.ROUNDABOUT))
        assertEquals(R.drawable.ic_turn_round, shownTurnIcon(activity))
        assertEquals(activity.getString(R.string.wear_turn_roundabout), shownTurnLabel(activity))
        deliverDetails(activity, WearNavigationDetails(turn = WearTurn.ROUNDABOUT, roundaboutExit = 13))
        assertEquals(R.drawable.ic_turn_round, shownTurnIcon(activity))
        controller.pause().stop().destroy()
    }

    @Test
    fun expiredDetailsBringBackTheTitle() {
        phoneOnline = true
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()
        deliverDetails(activity, WearNavigationDetails(nextStreet = "Rue Victor Hugo", turn = WearTurn.DESTINATION))
        assertEquals(R.drawable.ic_turn_finish, shownTurnIcon(activity))

        mainLooper.idle()
        mainLooper.idleFor(6, TimeUnit.SECONDS)

        assertNull(shownTurnIcon(activity))
        assertTrue(containsText(activity.window.decorView, activity.getString(R.string.app_name)))
        controller.pause().stop().destroy()
    }

    private fun shownTurnView(activity: MainActivity): ImageView? = views(activity.window.decorView)
        .filterIsInstance<ImageView>()
        .singleOrNull { it.visibility == View.VISIBLE }

    private fun shownTurnIcon(activity: MainActivity): Int? =
        shownTurnView(activity)?.let { shadowOf(it.drawable).createdFromResId }

    private fun shownTurnLabel(activity: MainActivity): String? =
        shownTurnView(activity)?.contentDescription?.toString()

    private fun views(view: View): List<View> =
        if (view is ViewGroup) (0 until view.childCount).flatMap { views(view.getChildAt(it)) } else listOf(view)
}
