package app.organicmaps.routing

import android.view.View
import android.view.ViewGroup
import androidx.appcompat.app.AppCompatActivity
import androidx.core.app.ActivityCompat
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.lifecycle.ViewModelProvider
import app.organicmaps.MwmApplication
import app.organicmaps.R
import app.organicmaps.maplayer.MapButtonsViewModel
import app.organicmaps.maplayer.NavColumnMetrics
import app.organicmaps.sdk.Framework
import app.organicmaps.sdk.Router
import app.organicmaps.sdk.routing.RoutingController
import app.organicmaps.sdk.routing.RoutingInfo
import app.organicmaps.sdk.util.StringUtils
import app.organicmaps.sdk.util.Utils.dimen
import app.organicmaps.sdk.widgets.speedlimit.CombinedSpeedView
import app.organicmaps.sdk.widgets.speedlimit.CombinedSpeedViewController
import app.organicmaps.sdk.widgets.speedlimit.Shape
import app.organicmaps.util.UiUtils
import app.organicmaps.util.WindowInsetUtils
import app.organicmaps.widget.menu.NavMenu
import com.google.android.material.bottomsheet.BottomSheetBehavior

class NavigationController(
    activity: AppCompatActivity,
    private val onSettingsClick: () -> Unit,
    private val onVoiceSettingsClick: () -> Unit,
    onMenuSizeChangedListener: NavMenu.OnMenuSizeChangedListener,
) : NavMenu.NavMenuListener {

    private val frame: View = ActivityCompat.requireViewById(activity, R.id.navigation_frame)
    private val topFrame: ViewGroup = ViewCompat.requireViewById(frame, R.id.nav_top_frame)

    // The floating card of the start column (landscape, tablets); a portrait phone has the classic panel.
    private val maneuverCard: ManeuverView? = topFrame.findViewById(R.id.maneuver_view)
    private val maneuverPanel: ManeuverPanel = maneuverCard ?: ClassicManeuverPanel(topFrame)
    private val speedView: CombinedSpeedView = ViewCompat.requireViewById(topFrame, R.id.nav_speed_limit)
    private val speedController = CombinedSpeedViewController(speedView)
    private val bottomSheet: View = ViewCompat.requireViewById(frame, R.id.nav_bottom_sheet)
    private val navigationBarBackground: View = ViewCompat.requireViewById(frame, R.id.nav_bottom_sheet_nav_bar)
    private val minStartMargin = dimen(activity, R.dimen.nav_side_margin_min)

    private val speedMargin = dimen(activity, R.dimen.margin_half)
    private val mapButtonsViewModel = ViewModelProvider(activity)[MapButtonsViewModel::class.java]

    // The peek height also defines the free space left in the start column for the map buttons.
    private val navMenu = NavMenu(activity, this) {
        onMenuSizeChangedListener.OnMenuSizeChange()
        updateNavColumnMetrics()
    }

    // Landscape phone only: the map buttons beside the maneuver card have to clear the speed widget.
    private val isSpeedLimitTopEnd = activity.resources.getBoolean(R.bool.nav_speed_limit_top_end)

    init {
        // The view model outlives the activity, so drop what the previous layout reported.
        mapButtonsViewModel.setNavColumnMetrics(NavColumnMetrics())
        updateCurrentSpeed()
        ViewCompat.setOnApplyWindowInsetsListener(frame) { _, insets -> applyNavInsets(insets) }

        if (maneuverCard != null) {
            // Any child relayout (card content, speed widget size or visibility) re-lays out the
            // frame too, and its listeners run after the children are positioned.
            frame.addOnLayoutChangeListener { _, _, top, _, bottom, _, oldTop, _, oldBottom ->
                if (bottom - top != oldBottom - oldTop) {
                    maneuverCard.resetStreetLines()
                }
                updateNavColumnMetrics()
            }
        }
    }

    // Reports where the start column ends and the space between its top content and the ETA sheet.
    private fun updateNavColumnMetrics() {
        if (maneuverCard == null || !UiUtils.isVisible(frame) || bottomSheet.width == 0) {
            return
        }
        // Collapsed height only: expanding the sheet dims the map, the buttons must not jump.
        val panelHeight = navMenu.peekHeight + navigationBarBackground.height
        val isSpeedVisible = UiUtils.isVisible(speedView)
        val columnTop =
            if (!isSpeedLimitTopEnd && isSpeedVisible) speedView.bottom + speedMargin else maneuverCard.bottom
        val freeHeight = frame.height - panelHeight - columnTop
        // Short windows and large fonts: the relayout after a dropped line comes back here.
        if (freeHeight < 0 && maneuverCard.dropStreetLine()) {
            return
        }
        // The widget widens when a limit appears, so take its laid out width.
        val endSlotWidth = if (isSpeedLimitTopEnd && isSpeedVisible) speedView.width + 2 * speedMargin else 0
        // The sheet is shifted past a side cutout by translationX, see applySheetTranslation().
        val sheetShift = bottomSheet.translationX.toInt()
        val isRtl = frame.layoutDirection == View.LAYOUT_DIRECTION_RTL
        val panelEnd = if (isRtl) frame.width - bottomSheet.left - sheetShift else bottomSheet.right + sheetShift
        mapButtonsViewModel.setNavColumnMetrics(NavColumnMetrics(freeHeight, panelHeight, endSlotWidth, panelEnd))
    }

    private fun applyNavInsets(windowInsets: WindowInsetsCompat): WindowInsetsCompat {
        val insets = windowInsets.getInsets(WindowInsetUtils.TYPE_SAFE_DRAWING)
        // On RTL a start-aligned view sits on the right, so its cutout edge is insets.right.
        val isRtl = topFrame.layoutDirection == View.LAYOUT_DIRECTION_RTL
        val sideInset = if (isRtl) insets.right else insets.left
        val startMargin: Int
        if (maneuverPanel is ClassicManeuverPanel) {
            startMargin = 0
            maneuverPanel.applyInsets(insets, sideInset)
        } else {
            startMargin = maxOf(minStartMargin, sideInset)
            // Pads nav_top_frame so the card and the speed limit shift together and clear both cutouts.
            val endInset = if (isRtl) insets.left else insets.right
            if (topFrame.paddingStart != startMargin || topFrame.paddingTop != insets.top ||
                topFrame.paddingEnd != endInset
            ) {
                topFrame.setPaddingRelative(startMargin, insets.top, endInset, 0)
            }
        }

        applySheetTranslation(isRtl, startMargin)
        applyNavBarStrip(isRtl, startMargin, windowInsets)
        // A translation alone triggers no layout pass.
        updateNavColumnMetrics()
        return windowInsets
    }

    // The fixed-width sheet ignores horizontal margins, so shift it with the card via translationX.
    private fun applySheetTranslation(isRtl: Boolean, startMargin: Int) {
        val translationX = (if (isRtl) -startMargin else startMargin).toFloat()
        if (bottomSheet.translationX != translationX) {
            bottomSheet.translationX = translationX
        }
    }

    // Height from systemBars so the strip doesn't grow to the IME height; the raw edge margin is set
    // too: setMarginStart alone can go stale on re-dispatch.
    private fun applyNavBarStrip(isRtl: Boolean, startMargin: Int, windowInsets: WindowInsetsCompat) {
        val navBarLp = navigationBarBackground.layoutParams as ViewGroup.MarginLayoutParams
        val navBarWidth = bottomSheet.layoutParams.width
        val navBarHeight = windowInsets.getInsets(WindowInsetsCompat.Type.systemBars()).bottom
        val navBarEdgeMargin = if (isRtl) navBarLp.rightMargin else navBarLp.leftMargin
        if (navBarLp.width != navBarWidth || navBarLp.height != navBarHeight || navBarEdgeMargin != startMargin) {
            navBarLp.width = navBarWidth
            navBarLp.height = navBarHeight
            navBarLp.marginStart = startMargin
            if (isRtl) navBarLp.rightMargin = startMargin else navBarLp.leftMargin = startMargin
            navigationBarBackground.requestLayout()
        }
    }

    fun update(info: RoutingInfo?) {
        // Track navigation uses its follow profile, which may differ from the selected router.
        val isPedestrian = Router.getRender() == Router.Pedestrian
        UiUtils.showIf(!isPedestrian, speedView)

        info ?: return

        maneuverPanel.showManeuver(info.distToTurn.isValid)
        if (isPedestrian) {
            maneuverPanel.updatePedestrian(info)
        } else {
            maneuverPanel.updateVehicle(info)
            updateSpeedLimit(info)
        }
        navMenu.update(info)
    }

    fun show(visible: Boolean) {
        if (visible && !UiUtils.isVisible(frame)) {
            collapseNavMenu()
            updateSpeedLimitSignType()
            // Seed from the built route so the panel isn't empty before the first GPS fix.
            update(RoutingController.get().cachedRoutingInfo)
        }
        UiUtils.showIf(visible, frame)
        if (visible) {
            updateNavColumnMetrics()
        } else {
            mapButtonsViewModel.setNavColumnMetrics(NavColumnMetrics())
        }
    }

    fun isNavMenuCollapsed(): Boolean = navMenu.bottomSheetState == BottomSheetBehavior.STATE_COLLAPSED

    fun isNavMenuHidden(): Boolean = navMenu.bottomSheetState == BottomSheetBehavior.STATE_HIDDEN

    fun collapseNavMenu() = navMenu.collapseNavBottomSheet()

    fun refresh() {
        navMenu.refreshTts()
        // Refresh navigation values on resume in case measurement units changed in Settings.
        if (RoutingController.get().isNavigating) {
            update(Framework.nativeGetRouteFollowingInfo())
        }
    }

    override fun onSettingsClicked() = onSettingsClick()

    override fun onTtsVoiceSettingsClicked() = onVoiceSettingsClick()

    override fun onStopClicked() {
        RoutingController.get().cancel()
    }

    private fun updateSpeedLimit(info: RoutingInfo) {
        updateCurrentSpeed()
        speedController.speedLimit =
            if (info.speedLimitMps > 0) StringUtils.nativeFormatSpeed(info.speedLimitMps) else null
        speedController.isAlertForced = info.isSpeedCamLimitExceeded
    }

    private fun updateSpeedLimitSignType() {
        val location = MwmApplication.from(frame.context).locationHelper.savedLocation
        val startPoint = RoutingController.get().startPoint
        val type = when {
            location != null -> Framework.nativeGetSpeedLimitSignType(location.latitude, location.longitude)
            startPoint != null -> Framework.nativeGetSpeedLimitSignType(startPoint.lat, startPoint.lon)
            else -> Framework.SpeedLimitSignType.VIENNA
        }
        speedController.shape = if (type == Framework.SpeedLimitSignType.MUTCD) Shape.Square else Shape.Circle
    }

    private fun updateCurrentSpeed() {
        val location = MwmApplication.from(frame.context).locationHelper.savedLocation
        val speedMps = if (location != null && location.hasSpeed()) location.speed.toDouble() else 0.0
        speedController.units = StringUtils.nativeGetLocalizedSpeedUnits()
        speedController.speed = StringUtils.nativeFormatSpeed(speedMps)
    }
}
