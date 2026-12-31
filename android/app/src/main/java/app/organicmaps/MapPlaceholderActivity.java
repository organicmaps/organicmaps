package app.organicmaps;

import android.graphics.Color;
import android.media.AudioManager;
import android.os.Bundle;
import android.view.View;
import android.widget.TextView;
import androidx.activity.EdgeToEdge;
import androidx.activity.SystemBarStyle;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AppCompatActivity;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.sdk.MapsReadiness;
import app.organicmaps.sdk.display.DisplayChangedListener;
import app.organicmaps.sdk.display.DisplayManager;
import app.organicmaps.sdk.display.DisplayType;

// BaseMwmFragmentActivity would redirect to a new splash and cancel the pending display choice on restore.
public class MapPlaceholderActivity extends AppCompatActivity implements DisplayChangedListener
{
  @SuppressWarnings("NotNullFieldNotInitialized")
  @NonNull
  private DisplayManager mDisplayManager;
  @SuppressWarnings("NotNullFieldNotInitialized")
  @NonNull
  private MapsReadiness mMapsReadiness;
  private boolean mRemoveDisplayListener = true;
  @NonNull
  private final Runnable mFinishWhenReady = this::finishIfPhoneSelected;

  @Override
  protected void onCreate(@Nullable Bundle savedInstanceState)
  {
    super.onCreate(savedInstanceState);
    final MwmApplication app = MwmApplication.from(this);
    mDisplayManager = app.getDisplayManager();
    if (!mDisplayManager.isCarConnected())
    {
      // A restored placeholder may have no car session after process death.
      returnToSplash();
      return;
    }

    EdgeToEdge.enable(this, SystemBarStyle.dark(Color.TRANSPARENT));
    setVolumeControlStream(AudioManager.STREAM_MUSIC);
    setContentView(R.layout.activity_map_placeholder);

    mMapsReadiness = app.getMapsReadiness();
    mDisplayManager.addListener(DisplayType.Device, this);

    findViewById(R.id.btn_continue).setOnClickListener(view -> {
      mDisplayManager.changeDisplay(DisplayType.Device);
      updateHandoffUi();
    });
  }

  @Override
  protected void onResume()
  {
    super.onResume();
    updateHandoffUi();
    waitForMapsIfPhoneSelected();
  }

  @Override
  protected void onPause()
  {
    mMapsReadiness.cancel(mFinishWhenReady);
    super.onPause();
  }

  @Override
  public void onDisplayChangedToDevice(@NonNull Runnable onTaskFinishedCallback)
  {
    // Keep the phone listener registered until the map activity can take over.
    if (getLifecycle().getCurrentState().isAtLeast(Lifecycle.State.RESUMED))
    {
      updateHandoffUi();
      waitForMapsIfPhoneSelected();
    }
    onTaskFinishedCallback.run();
  }

  @Override
  public void onDisplayChangedToCar(@NonNull Runnable onTaskFinishedCallback)
  {
    if (mDisplayManager.isCarDisplayUsed())
    {
      mMapsReadiness.cancel(mFinishWhenReady);
      updateHandoffUi();
    }
    onTaskFinishedCallback.run();
  }

  private void updateHandoffUi()
  {
    final boolean canContinue = !mDisplayManager.isDeviceDisplayUsed();
    final View continueButton = findViewById(R.id.btn_continue);
    if (continueButton.isEnabled() == canContinue)
      return;

    continueButton.setEnabled(canContinue);
    final TextView status = findViewById(R.id.map_placeholder_status);
    status.setText(canContinue ? R.string.car_used_on_the_car_screen : R.string.please_wait);
  }

  private void waitForMapsIfPhoneSelected()
  {
    if (mDisplayManager.isDeviceDisplayUsed())
      mMapsReadiness.runWhenReady(mFinishWhenReady);
  }

  private void finishIfPhoneSelected()
  {
    // Display ownership changes before the handoff callback reaches this activity.
    if (mDisplayManager.isDeviceDisplayUsed() && !isFinishing())
      returnToSplash();
  }

  private void returnToSplash()
  {
    mRemoveDisplayListener = false;
    setResult(RESULT_OK);
    finish();
  }

  @Override
  protected void onDestroy()
  {
    super.onDestroy();
    // Removing the listener would return the display to the car; the recreated screen replaces it instead.
    if (mRemoveDisplayListener && !isChangingConfigurations())
      mDisplayManager.removeListener(DisplayType.Device);
  }
}
