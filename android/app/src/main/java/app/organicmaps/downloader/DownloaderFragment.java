package app.organicmaps.downloader;

import android.content.Intent;
import android.os.Bundle;
import android.text.format.Formatter;
import android.view.Menu;
import android.view.MenuInflater;
import android.view.MenuItem;
import android.view.View;
import android.view.WindowManager;
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.CallSuper;
import androidx.annotation.Keep;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.view.MenuProvider;
import androidx.core.view.ViewCompat;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmRecyclerFragment;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.search.MapSearchListener;
import app.organicmaps.sdk.search.SearchEngine;
import app.organicmaps.util.bottomsheet.MenuBottomSheetFragment;
import app.organicmaps.util.bottomsheet.MenuBottomSheetItem;
import app.organicmaps.widget.PlaceholderView;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import java.util.ArrayList;
import java.util.List;

public class DownloaderFragment
    extends BaseMwmRecyclerFragment<DownloaderAdapter> implements MenuBottomSheetFragment.MenuBottomSheetInterface
{
  private DownloaderToolbarController mToolbarController;

  private BottomPanel mBottomPanel;
  @Nullable
  private DownloaderAdapter mAdapter;

  private long mCurrentSearch;
  private boolean mSearchRunning;

  private int mSubscriberSlot;
  private final Runnable mUpdateRunnable = this::update;

  private final MenuProvider mMenuProvider = new MenuProvider() {
    @Override
    public void onCreateMenu(@NonNull Menu menu, @NonNull MenuInflater inflater)
    {
      if (!shouldShowSearch() || mAdapter.isSearchResultsMode() || !mAdapter.isMyMapsMode())
        return;
      final MapManager.UnusedTerrain terrain = MapManager.nativeGetUnusedTerrain();
      if (terrain.paths.length == 0)
        return;
      menu.add(R.string.remove_unused_terrain).setOnMenuItemClickListener(item -> {
        new MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.remove_unused_terrain)
            .setMessage(getString(R.string.remove_unused_terrain_confirm,
                                  Formatter.formatShortFileSize(requireContext(), terrain.size)))
            .setNegativeButton(R.string.cancel, null)
            .setPositiveButton(R.string.delete, (dialog, which) -> MapManager.nativeDeleteUnusedTerrain(terrain.paths))
            .show();
        return true;
      });
    }

    @Override
    public boolean onMenuItemSelected(@NonNull MenuItem item)
    {
      return false;
    }
  };

  final ActivityResultLauncher<Intent> startVoiceRecognitionForResult =
      registerForActivityResult(new ActivityResultContracts.StartActivityForResult(),
                                activityResult -> mToolbarController.onVoiceRecognitionResult(activityResult));

  private final RecyclerView.OnScrollListener mScrollListener = new RecyclerView.OnScrollListener() {
    @Override
    public void onScrollStateChanged(RecyclerView recyclerView, int newState)
    {
      if (newState == RecyclerView.SCROLL_STATE_DRAGGING)
        mToolbarController.deactivate();
    }
  };

  private final MapSearchListener mSearchListener = new MapSearchListener() {
    @Keep
    @Override
    public void onMapSearchResults(@NonNull Result[] results, long timestamp, boolean isLast)
    {
      if (!mSearchRunning || timestamp != mCurrentSearch)
        return;

      List<CountryItem> rs = new ArrayList<>();
      for (Result result : results)
      {
        CountryItem item = CountryItem.fill(result.countryId());
        item.searchResultName = result.matchedString();
        rs.add(item);
      }

      if (mAdapter != null)
        mAdapter.setSearchResultsMode(rs, mToolbarController.getQuery());

      if (isLast)
        onSearchEnd();
    }
  };

  boolean shouldShowSearch()
  {
    return CountryItem.isRoot(getCurrentRoot());
  }

  void startSearch()
  {
    mSearchRunning = true;
    mCurrentSearch = System.nanoTime();
    SearchEngine.searchMaps(requireContext(), mToolbarController.getQuery(), mCurrentSearch);
    mToolbarController.showProgress(true);
  }

  void clearSearchQuery()
  {
    // Outside the root the toolbar ignores query changes, so a pending search must be ended explicitly.
    onSearchEnd();
    mToolbarController.clear();
  }

  void cancelSearch()
  {
    if (mAdapter != null && mAdapter.isSearchResultsMode())
      mAdapter.resetSearchResultsMode();
    onSearchEnd();
  }

  private void onSearchEnd()
  {
    mSearchRunning = false;
    mToolbarController.showProgress(false);
    update();
  }

  void update()
  {
    // Ignore asynchronous updates after the fragment's view has been destroyed.
    if (getView() == null)
      return;

    mToolbarController.update();
    mBottomPanel.update();
    requireActivity().invalidateMenu();
  }

  @CallSuper
  @Override
  public void onCreate(@Nullable Bundle savedInstanceState)
  {
    super.onCreate(savedInstanceState);
    requireActivity().getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_HIDDEN);
  }

  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);

    ViewCompat.setOnApplyWindowInsetsListener(view, new DownloaderInsetsListener(view));

    mSubscriberSlot = MapManager.nativeSubscribe(new MapManager.StorageCallback() {
      @Override
      public void onStatusChanged(List<MapManager.StorageCallbackData> data)
      {
        final View view = getView();
        if (view == null)
          return;

        // Return from the native callback before querying storage again and collapse notification bursts.
        view.removeCallbacks(mUpdateRunnable);
        view.post(mUpdateRunnable);
      }

      @Override
      public void onProgress(String countryId, MapManager.Progress progress)
      {}
    });

    SearchEngine.INSTANCE.addMapListener(mSearchListener);

    getRecyclerView().addOnScrollListener(mScrollListener);
    if (mAdapter != null)
    {
      mAdapter.refreshData();
      mAdapter.attach();
    }

    mBottomPanel = new BottomPanel(this, view);
    mToolbarController = new DownloaderToolbarController(view, requireActivity(), this);
    requireActivity().addMenuProvider(mMenuProvider, getViewLifecycleOwner());
    requireActivity().getOnBackPressedDispatcher().addCallback(getViewLifecycleOwner(),
                                                               mToolbarController.getBackPressedCallback());

    update();
  }

  @Override
  public void onDestroyView()
  {
    super.onDestroyView();
    if (mAdapter != null)
      mAdapter.detach();
    mAdapter = null;

    if (mSubscriberSlot != 0)
    {
      MapManager.nativeUnsubscribe(mSubscriberSlot);
      mSubscriberSlot = 0;
    }

    SearchEngine.INSTANCE.removeMapListener(mSearchListener);
  }

  @Override
  public void onDestroy()
  {
    super.onDestroy();
    if (getRecyclerView() != null)
      getRecyclerView().removeOnScrollListener(mScrollListener);
  }

  @Override
  protected int getLayoutRes()
  {
    return R.layout.fragment_downloader;
  }

  @NonNull
  @Override
  protected DownloaderAdapter createAdapter()
  {
    if (mAdapter == null)
      mAdapter = new DownloaderAdapter(this);
    requireActivity().getOnBackPressedDispatcher().addCallback(getViewLifecycleOwner(),
                                                               mAdapter.getBackPressedCallback());

    return mAdapter;
  }

  @NonNull
  @Override
  public DownloaderAdapter getAdapter()
  {
    return mAdapter;
  }

  @NonNull
  String getCurrentRoot()
  {
    return mAdapter != null ? mAdapter.getCurrentRootId() : "";
  }

  @Override
  protected void setupPlaceholder(@Nullable PlaceholderView placeholder)
  {
    if (placeholder == null)
      return;

    if (mAdapter != null && mAdapter.isSearchResultsMode())
      placeholder.setContent(R.string.search_not_found, R.string.search_not_found_query);
    else
      placeholder.setContent(R.string.downloader_no_downloaded_maps_title,
                             R.string.downloader_no_downloaded_maps_message);
  }

  @Override
  @Nullable
  public ArrayList<MenuBottomSheetItem> getMenuBottomSheetItems(String id)
  {
    return mAdapter != null ? mAdapter.getMenuItems() : null;
  }
}
