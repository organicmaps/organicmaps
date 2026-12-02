package app.organicmaps.widget.placepage;

import android.location.Location;
import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.view.ViewCompat;
import app.organicmaps.MwmActivity;
import app.organicmaps.MwmApplication;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmDialogFragment;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.bookmarks.data.DistanceAndAzimut;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.location.LocationListener;
import app.organicmaps.sdk.location.SensorListener;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.util.UiUtils;
import app.organicmaps.util.Utils;
import app.organicmaps.widget.ArrowView;
import app.organicmaps.widget.DirectionAccessibility;

public class DirectionFragment extends BaseMwmDialogFragment implements LocationListener, SensorListener
{
  private static final String EXTRA_MAP_OBJECT = "MapObject";

  private ArrowView mAvDirection;
  private TextView mTvTitle;
  private TextView mTvSubtitle;
  private TextView mTvDistance;
  private TextView mTvAzimuth;
  private double mNorth = Double.NaN;

  // It is always non-null, initialized immediately after creating this fragment.
  private MapObject mMapObject;

  @Override
  protected int getCustomTheme()
  {
    return R.style.MwmTheme_DialogFragment_Fullscreen_Translucent;
  }

  @Override
  public View onCreateView(LayoutInflater inflater, @Nullable ViewGroup container, @Nullable Bundle savedInstanceState)
  {
    final View root = inflater.inflate(R.layout.fragment_direction, container, false);
    root.setOnTouchListener((v, event) -> {
      root.performClick();
      dismiss();
      return false;
    });
    initViews(root);
    if (savedInstanceState != null)
      setMapObject(Utils.getParcelable(savedInstanceState, EXTRA_MAP_OBJECT, MapObject.class));

    return root;
  }

  @Override
  public void onSaveInstanceState(Bundle outState)
  {
    outState.putParcelable(EXTRA_MAP_OBJECT, mMapObject);
    super.onSaveInstanceState(outState);
  }

  private void initViews(View root)
  {
    mAvDirection = root.findViewById(R.id.av__direction);
    DirectionAccessibility.attach(mAvDirection, this::getRelativeBearing);
    ViewCompat.addAccessibilityAction(mAvDirection, getString(R.string.close), (view, arguments) -> {
      dismiss();
      return true;
    });
    mTvTitle = root.findViewById(R.id.tv__title);
    mTvSubtitle = root.findViewById(R.id.tv__subtitle);
    mTvDistance = root.findViewById(R.id.tv__straight_distance);
    mTvAzimuth = root.findViewById(R.id.tv__azimuth);

    UiUtils.waitLayout(mTvTitle, () -> {
      final int height = mTvTitle.getHeight();
      final int lineHeight = mTvTitle.getLineHeight();
      mTvTitle.setMaxLines(height / lineHeight);
    });
  }

  public void setMapObject(@NonNull MapObject object)
  {
    mMapObject = object;
    refreshViews();
  }

  private void refreshViews()
  {
    // TODO(AB): Remove unnecessary null check.
    if (mMapObject != null && isResumed())
    {
      mTvTitle.setText(mMapObject.getTitle());
      mTvSubtitle.setText(mMapObject.getPreviewSubtitle());
    }
  }

  @Override
  public void onResume()
  {
    super.onResume();
    MwmApplication.from(requireContext()).getLocationHelper().addListener(this);
    MwmApplication.from(requireContext()).getSensorHelper().addListener(this);
    ((MwmActivity) requireActivity()).hideOrShowUIWithoutClosingPlacePage(true);
    refreshViews();
  }

  @Override
  public void onPause()
  {
    mNorth = Double.NaN;
    super.onPause();
    MwmApplication.from(requireContext()).getSensorHelper().removeListener(this);
    MwmApplication.from(requireContext()).getLocationHelper().removeListener(this);
  }

  @Override
  public void onStop()
  {
    super.onStop();
    ((MwmActivity) requireActivity()).hideOrShowUIWithoutClosingPlacePage(false);
  }

  @Override
  public void onLocationUpdated(@NonNull Location location)
  {
    // TODO(AB): Remove unnecessary null check.
    if (mMapObject != null)
    {
      final DistanceAndAzimut distanceAndAzimuth = Framework.nativeGetDistanceAndAzimuthFromLatLon(
          mMapObject.getLat(), mMapObject.getLon(), location.getLatitude(), location.getLongitude(), 0.0);
      mTvDistance.setText(distanceAndAzimuth.getDistance().toString(requireContext()));
      mTvAzimuth.setText(StringUtils.formatUsingUsLocale("%.0f°", Math.toDegrees(distanceAndAzimuth.getAzimuth())));
    }
  }

  @Override
  public void onCompassUpdated(double north)
  {
    mNorth = north;
    final Location last = MwmApplication.from(requireContext()).getLocationHelper().getSavedLocation();
    // TODO(AB): Remove unnecessary null check.
    if (last == null || mMapObject == null)
      return;

    final DistanceAndAzimut da = Framework.nativeGetDistanceAndAzimuthFromLatLon(
        mMapObject.getLat(), mMapObject.getLon(), last.getLatitude(), last.getLongitude(), north);

    if (da.getAzimuth() >= 0)
      mAvDirection.setAzimuth(da.getAzimuth());
  }

  private double getRelativeBearing()
  {
    if (!isResumed() || !Double.isFinite(mNorth) || mMapObject == null)
      return Double.NaN;
    Location location = MwmApplication.from(requireContext()).getLocationHelper().getSavedLocation();
    if (location == null)
      return Double.NaN;
    return Framework
        .nativeGetDistanceAndAzimuthFromLatLon(mMapObject.getLat(), mMapObject.getLon(), location.getLatitude(),
                                               location.getLongitude(), mNorth)
        .getAzimuth();
  }
}
