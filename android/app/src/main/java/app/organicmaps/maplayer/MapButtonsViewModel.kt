package app.organicmaps.maplayer

import androidx.lifecycle.LiveData
import androidx.lifecycle.MutableLiveData
import androidx.lifecycle.ViewModel
import app.organicmaps.sdk.location.TrackRecorder

/**
 * Start-side navigation column (landscape, tablets): [freeHeight] between the column's top content
 * and the collapsed ETA panel, [panelHeight] of that panel from the window bottom, [endSlotWidth]
 * held by the speed limit sign in the opposite top corner, [panelEnd] from the window's start edge
 * to the column's end edge. All zero while there is no such column.
 */
data class NavColumnMetrics(
    val freeHeight: Int = 0,
    val panelHeight: Int = 0,
    val endSlotWidth: Int = 0,
    val panelEnd: Int = 0,
)

class MapButtonsViewModel : ViewModel() {

    private val _buttonsHidden = MutableLiveData(false)
    val buttonsHidden: LiveData<Boolean> = _buttonsHidden

    private val _bottomButtonsHidden = MutableLiveData(false)
    val bottomButtonsHidden: LiveData<Boolean> = _bottomButtonsHidden

    private val _fullscreen = MutableLiveData(false)
    val fullscreen: LiveData<Boolean> = _fullscreen

    private val _bottomButtonsHeight = MutableLiveData(0f)
    val bottomButtonsHeight: LiveData<Float> = _bottomButtonsHeight

    private val _layoutMode = MutableLiveData(MapButtonsController.LayoutMode.regular)
    val layoutMode: LiveData<MapButtonsController.LayoutMode> = _layoutMode

    private val _myPositionMode = MutableLiveData<Int>()
    val myPositionMode: LiveData<Int> = _myPositionMode

    private val _searchOption = MutableLiveData<SearchOptionsButton.SearchOption?>()
    val searchOption: LiveData<SearchOptionsButton.SearchOption?> = _searchOption

    private val _trackRecorderState = MutableLiveData(TrackRecorder.nativeIsTrackRecordingEnabled())
    val trackRecorderState: LiveData<Boolean> = _trackRecorderState

    private val _navColumnMetrics = MutableLiveData(NavColumnMetrics())
    val navColumnMetrics: LiveData<NavColumnMetrics> = _navColumnMetrics
    val navPanelEnd: Int
        get() = _navColumnMetrics.value?.panelEnd ?: 0

    fun setButtonsHidden(buttonsHidden: Boolean) {
        _buttonsHidden.value = buttonsHidden
    }

    fun setBottomButtonsHidden(buttonsHidden: Boolean) {
        _bottomButtonsHidden.value = buttonsHidden
    }

    fun setFullscreen(fullscreen: Boolean) {
        _fullscreen.value = fullscreen
    }

    fun setBottomButtonsHeight(height: Float) {
        _bottomButtonsHeight.value = height
    }

    fun setLayoutMode(layoutMode: MapButtonsController.LayoutMode) {
        _layoutMode.value = layoutMode
    }

    fun setMyPositionMode(mode: Int) {
        _myPositionMode.value = mode
    }

    fun setSearchOption(searchOption: SearchOptionsButton.SearchOption?) {
        _searchOption.value = searchOption
    }

    fun setTrackRecorderState(state: Boolean) {
        _trackRecorderState.value = state
    }

    fun setNavColumnMetrics(metrics: NavColumnMetrics) {
        // Layout listeners fire on every pass, and re-applying the placement would schedule another one.
        if (_navColumnMetrics.value != metrics) {
            _navColumnMetrics.value = metrics
        }
    }
}
