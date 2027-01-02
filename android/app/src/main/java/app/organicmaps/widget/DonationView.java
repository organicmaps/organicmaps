package app.organicmaps.widget;

import android.content.Context;
import android.util.AttributeSet;
import android.view.LayoutInflater;
import android.view.View;
import android.view.animation.AccelerateDecelerateInterpolator;
import android.widget.FrameLayout;
import android.widget.Toast;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.view.HapticFeedbackConstantsCompat;
import androidx.core.view.ViewCompat;
import app.organicmaps.BuildConfig;
import app.organicmaps.R;
import app.organicmaps.sdk.Framework;

public class DonationView extends FrameLayout
{
  @Nullable
  private Runnable mOnDonateClickListener;

  private final View mCardRoot;
  private final View mHighlightOverlay;
  private final View mActionButton;
  private final Runnable mReleaseButton;

  private boolean mAnimating;

  private static final float PULSE_SCALE = 1.03f;
  private static final float PRESS_SCALE = 0.97f;
  private static final long PULSE_MS = 140;
  private static final long PRESS_MS = 90;
  private static final long RELEASE_MS = 140;

  private final AccelerateDecelerateInterpolator mInterpolator = new AccelerateDecelerateInterpolator();

  public DonationView(@NonNull Context context)
  {
    this(context, null);
  }
  public DonationView(@NonNull Context context, @Nullable AttributeSet attrs)
  {
    this(context, attrs, 0);
  }

  public DonationView(@NonNull Context context, @Nullable AttributeSet attrs, int defStyleAttr)
  {
    super(context, attrs, defStyleAttr);
    LayoutInflater.from(context).inflate(R.layout.view_donation, this, true);
    mCardRoot = findViewById(R.id.donationRoot);
    mHighlightOverlay = findViewById(R.id.donation_highlightOverlay);
    mActionButton = findViewById(R.id.donation_actionButton);
    mReleaseButton = () -> mActionButton.setPressed(false);
    mActionButton.setOnClickListener(v -> animateDonation());

    if (BuildConfig.DEBUG)
    {
      final View descriptionText = findViewById(R.id.donation_description);
      descriptionText.setOnLongClickListener(v -> {
        Framework.nativeResetDonations();
        Toast.makeText(getContext(), "Donations statistics reset", Toast.LENGTH_SHORT).show();
        return true;
      });
    }
  }

  public void setOnDonateClickListener(@Nullable Runnable listener)
  {
    mOnDonateClickListener = listener;
  }

  private void animateDonation()
  {
    if (mAnimating || mOnDonateClickListener == null)
      return;

    mAnimating = true;
    mCardRoot.animate().cancel();
    mHighlightOverlay.animate().cancel();
    mHighlightOverlay.setAlpha(0f);
    mActionButton.drawableHotspotChanged(mActionButton.getWidth() * 0.2f, mActionButton.getHeight() * 0.2f);
    mActionButton.setPressed(true);
    mActionButton.postDelayed(mReleaseButton, 80);

    mCardRoot.animate()
        .scaleX(PULSE_SCALE)
        .scaleY(PULSE_SCALE)
        .setDuration(PULSE_MS)
        .setInterpolator(mInterpolator)
        .withEndAction(this::pressCard)
        .start();
  }

  private void pressCard()
  {
    ViewCompat.performHapticFeedback(mCardRoot, HapticFeedbackConstantsCompat.CONTEXT_CLICK);
    mHighlightOverlay.animate().alpha(1f).setDuration(PRESS_MS).start();
    mCardRoot.animate()
        .scaleX(PRESS_SCALE)
        .scaleY(PRESS_SCALE)
        .setDuration(PRESS_MS)
        .withEndAction(this::releaseCard)
        .start();
  }

  private void releaseCard()
  {
    mCardRoot.animate().scaleX(1f).scaleY(1f).setDuration(RELEASE_MS).start();
    mHighlightOverlay.animate().alpha(0f).setDuration(RELEASE_MS).start();
    mAnimating = false;
    if (mOnDonateClickListener != null)
      mOnDonateClickListener.run();
  }

  @Override
  protected void onDetachedFromWindow()
  {
    mCardRoot.animate().cancel();
    mHighlightOverlay.animate().cancel();
    mActionButton.removeCallbacks(mReleaseButton);
    mActionButton.setPressed(false);
    mCardRoot.setScaleX(1f);
    mCardRoot.setScaleY(1f);
    mHighlightOverlay.setAlpha(0f);
    mAnimating = false;
    super.onDetachedFromWindow();
  }
}
