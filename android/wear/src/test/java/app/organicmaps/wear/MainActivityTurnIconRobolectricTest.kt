package app.organicmaps.wear

import android.graphics.Rect
import android.util.TypedValue
import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import android.widget.TextView
import app.organicmaps.wear.protocol.WearDistance
import app.organicmaps.wear.protocol.WearDistanceUnit
import app.organicmaps.wear.protocol.WearNavigationDetails
import app.organicmaps.wear.protocol.WearNavigationMode
import app.organicmaps.wear.protocol.WearTurn
import java.util.concurrent.TimeUnit
import kotlin.math.hypot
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
    @Config(qualifiers = "hu-w176dp-h176dp-round-watch-360dpi", fontScale = 1.24f)
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    fun phoneHintFitsSmallRoundScreen() {
        checkPhoneHintLayout(textSizeSp = 12f)
    }

    @Test
    @Config(qualifiers = "fr-w176dp-h176dp-round-watch-360dpi", fontScale = 1.24f)
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    fun longPhoneHintFitsSmallRoundScreen() {
        checkPhoneHintLayout(textSizeSp = 12f)
    }

    @Test
    @Config(qualifiers = "ja-w200dp-h200dp-round-watch-360dpi", fontScale = 1.24f)
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    fun japanesePhoneHintFitsRoundScreen() {
        checkPhoneHintLayout(textSizeSp = 12f)
    }

    @Test
    @Config(qualifiers = "hu-w208dp-h208dp-round-watch-360dpi", fontScale = 1.24f)
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    fun regularSizePhoneHintFitsLargerRoundScreen() {
        checkPhoneHintLayout(textSizeSp = 14f)
    }

    @Test
    @Config(qualifiers = "w176dp-h176dp-round-watch-360dpi")
    fun navigationPromptIsLargerThanPhoneHint() {
        publishedMode = WearNavigationMode.NORMAL
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()
        val hintSize = shownText(activity, R.string.wear_no_phone_message).textSize

        activity.onCapabilityChanged(reachablePhone)
        mainLooper.idle()
        assertTrue(shownText(activity, R.string.wear_no_navigation_message).textSize > hintSize)
        controller.pause().stop().destroy()
    }

    private fun shownText(activity: MainActivity, textRes: Int): TextView = views(activity.window.decorView)
        .filterIsInstance<TextView>()
        .single { it.text == activity.getString(textRes) }

    private fun checkPhoneHintLayout(textSizeSp: Float) {
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        val content = layoutWatchScreen(activity)
        val hint = shownText(activity, R.string.wear_no_phone_message)
        assertFalse(containsText(content, activity.getString(R.string.app_name)))
        val textSize =
            TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, textSizeSp, activity.resources.displayMetrics)
        assertEquals(textSize, hint.textSize, 0.01f)
        assertTrue(hint.height >= hint.layout.height)
        assertLinesInsideCircle(hint, content)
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

    private fun assertLinesInsideCircle(label: TextView, screen: ViewGroup) {
        val bounds = Rect(0, 0, label.width, label.height)
        screen.offsetDescendantRectToMyCoords(label, bounds)
        val radius = screen.width / 2f
        val lines = label.layout
        for (line in 0 until lines.lineCount) {
            for (x in listOf(lines.getLineLeft(line), lines.getLineRight(line))) {
                for (y in listOf(lines.getLineTop(line), lines.getLineBottom(line))) {
                    val distance = hypot(bounds.left + x - radius, bounds.top + y - radius)
                    assertTrue("Line $line is cut off: $distance > $radius", distance <= radius)
                }
            }
        }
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
