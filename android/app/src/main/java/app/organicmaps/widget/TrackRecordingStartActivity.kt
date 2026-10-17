package app.organicmaps.widget

import android.Manifest.permission.ACCESS_COARSE_LOCATION
import android.Manifest.permission.ACCESS_FINE_LOCATION
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.Bundle
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import app.organicmaps.MwmActivity
import app.organicmaps.MwmApplication
import app.organicmaps.R
import app.organicmaps.location.TrackRecordingService
import app.organicmaps.sdk.location.LocationUtils
import app.organicmaps.sdk.location.TrackRecorder
import app.organicmaps.sdk.util.log.Logger
import app.organicmaps.util.TrackRecordingBatteryWarning
import java.io.IOException

/**
 * Starts recording from the widget without opening the map.
 * Handles permissions and advice here so recording also works while Android Auto owns the map.
 * Android allows starting a location foreground service only from the foreground.
 */
class TrackRecordingStartActivity : AppCompatActivity() {
    private val locationPermission = registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        if (!startIfPermitted()) {
            val message =
                if (LocationUtils.checkLocationPermission(this)) {
                    R.string.precise_location_is_disabled_long_text
                } else {
                    R.string.location_is_disabled_long_text
                }
            Toast.makeText(this, message, Toast.LENGTH_LONG).show()
            finishAndRemoveTask()
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        supportFragmentManager.setFragmentResultListener(
            TrackRecordingBatteryWarning.DISMISS_REQUEST_KEY,
            this,
        ) { _, _ ->
            finishAndRemoveTask()
        }
        if (savedInstanceState != null && !shouldResumeRecording()) return
        if (!startIfPermitted()) {
            locationPermission.launch(arrayOf(ACCESS_COARSE_LOCATION, ACCESS_FINE_LOCATION))
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        // A previous Start is already requesting any missing permission.
        startIfPermitted()
    }

    private fun shouldResumeRecording(): Boolean {
        if (TrackRecordingService.isRecording().value != null) return false
        if (supportFragmentManager.findFragmentByTag(TrackRecordingBatteryWarning.DIALOG_TAG) == null) return false
        // The warning can outlive the process, even if the notification already stopped recording.
        if (!initializeCore()) {
            openMap(startRecording = false)
            return false
        }
        return TrackRecorder.nativeIsTrackRecordingEnabled()
    }

    private fun initializeCore(): Boolean {
        val app = MwmApplication.from(this)
        if (app.organicMaps.arePlatformAndCoreInitialized()) return true
        return try {
            app.initOrganicMaps()
            true
        } catch (e: IOException) {
            Logger.e(TAG, "Failed to initialize the app", e)
            false
        }
    }

    private fun startIfPermitted(): Boolean {
        if (!LocationUtils.checkFineLocationPermission(this)) return false

        val app = MwmApplication.from(this)
        val needsLocationSettings =
            !LocationUtils.areLocationServicesTurnedOn(this) && !app.displayManager.isCarDisplayUsed
        if (needsLocationSettings || !initializeCore()) {
            openMap()
        } else {
            TrackRecordingService.startForegroundService(this)
            if (!TrackRecordingBatteryWarning.showWarningIfNeeded(this)) finishAndRemoveTask()
        }
        return true
    }

    private fun openMap(startRecording: Boolean = true) {
        startActivity(
            Intent(this, MwmActivity::class.java)
                .putExtra(MwmActivity.EXTRA_START_TRACK_RECORDING, startRecording)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
        )
        finishAndRemoveTask()
    }

    companion object {
        private val TAG = TrackRecordingStartActivity::class.java.simpleName

        fun createPendingIntent(context: Context): PendingIntent {
            val immutable = if (Build.VERSION.SDK_INT < Build.VERSION_CODES.M) 0 else PendingIntent.FLAG_IMMUTABLE
            val flags = PendingIntent.FLAG_UPDATE_CURRENT or immutable
            val intent = Intent(context, TrackRecordingStartActivity::class.java)
            return PendingIntent.getActivity(context, 0, intent, flags)
        }
    }
}
