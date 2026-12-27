package app.organicmaps.widget.placepage.sections;

import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.fragment.app.Fragment;
import androidx.lifecycle.Observer;
import androidx.lifecycle.ViewModelProvider;
import app.organicmaps.R;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.bookmarks.data.Track;
import app.organicmaps.util.UiUtils;
import app.organicmaps.widget.placepage.ElevationProfileViewRenderer;
import app.organicmaps.widget.placepage.PlacePageViewModel;

public class PlacePageTrackFragment
    extends Fragment implements Observer<MapObject>, BookmarkManager.OnElevationActivePointChangedListener,
                                BookmarkManager.OnElevationCurrentPositionChangedListener
{
  private PlacePageViewModel mViewModel;
  @Nullable
  private Track mTrack;
  private ElevationProfileViewRenderer mElevationProfileViewRenderer;

  @Nullable
  @Override
  public View onCreateView(@NonNull LayoutInflater inflater, @Nullable ViewGroup container,
                           @Nullable Bundle savedInstanceState)
  {
    mViewModel = new ViewModelProvider(requireActivity()).get(PlacePageViewModel.class);
    return inflater.inflate(R.layout.placepage_track_fragment, container, false);
  }

  @Override
  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);

    mElevationProfileViewRenderer = new ElevationProfileViewRenderer(view.findViewById(R.id.elevation_profile));
  }

  @Override
  public void onStart()
  {
    super.onStart();
    BookmarkManager.INSTANCE.setElevationActivePointChangedListener(this);
    BookmarkManager.INSTANCE.setElevationCurrentPositionChangedListener(this);
    mViewModel.getMapObject().observe(requireActivity(), this);
  }

  @Override
  public void onStop()
  {
    super.onStop();
    BookmarkManager.INSTANCE.setElevationActivePointChangedListener(null);
    BookmarkManager.INSTANCE.setElevationCurrentPositionChangedListener(null);
    mViewModel.getMapObject().removeObserver(this);
  }

  @Override
  public void onChanged(@Nullable MapObject mapObject)
  {
    // The selection can change before the fragment is removed.
    if (mapObject == null || !mapObject.isTrack())
    {
      mTrack = null;
      UiUtils.hide(requireView());
      return;
    }

    Track track = (Track) mapObject;
    if (track.getElevationInfo() != null)
    {
      if (mTrack == null || mTrack.getTrackId() != track.getTrackId() || track.isRelationTrack())
        mElevationProfileViewRenderer.render(track, track.getElevationInfo(), track.getTrackStatistics());
      UiUtils.show(requireView());
    }
    else
      UiUtils.hide(requireView());
    mTrack = track;
  }

  @Override
  public void onElevationActivePointChanged(long trackId, double distance)
  {
    if (mTrack == null || mTrack.getTrackId() != trackId)
      return;
    // Without elevation, update only the coordinates. A hidden chart can refer to a removed relation.
    if (UiUtils.isVisible(requireView()))
      mElevationProfileViewRenderer.onChartElevationActivePointChanged(distance);
    final double[] coords = mTrack.getElevationActivePointCoordinates();
    mTrack.setLat(coords[0]);
    mTrack.setLon(coords[1]);
  }

  @Override
  public void onCurrentPositionChanged(long trackId, double distance)
  {
    if (mTrack == null || mTrack.getTrackId() != trackId)
      return;
    if (UiUtils.isVisible(requireView()))
      mElevationProfileViewRenderer.onChartCurrentPositionChanged();
  }
}
