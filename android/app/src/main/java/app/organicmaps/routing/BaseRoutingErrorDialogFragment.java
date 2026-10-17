package app.organicmaps.routing;

import android.annotation.SuppressLint;
import android.app.Dialog;
import android.content.DialogInterface;
import android.graphics.drawable.ColorDrawable;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ExpandableListAdapter;
import android.widget.ExpandableListView;
import android.widget.TextView;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AlertDialog;
import androidx.core.view.MarginLayoutParamsCompat;
import app.organicmaps.R;
import app.organicmaps.adapter.DisabledChildSimpleExpandableListAdapter;
import app.organicmaps.base.BaseMwmDialogFragment;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.sdk.util.Utils;
import app.organicmaps.util.UiUtils;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.UUID;

abstract class BaseRoutingErrorDialogFragment extends BaseMwmDialogFragment
{
  static final String EXTRA_MISSING_MAPS = "MissingMaps";
  private static final String EXTRA_ROUTE_REVISION = "RouteRevision";
  private static final String EXTRA_ROUTE_PROCESS = "RouteProcess";
  // Core revisions restart when the process is recreated, unlike restored fragment arguments.
  private static final String PROCESS_ID = UUID.randomUUID().toString();

  private static final String EXTRA_DOWNLOAD_SIZE = "DownloadSize";

  private static final String GROUP_NAME = "GroupName";
  private static final String GROUP_SIZE = "GroupSize";
  private static final String COUNTRY_NAME = "CountryName";

  final List<CountryItem> mMissingMaps = new ArrayList<>();
  String[] mMapsArray;

  private long mDownloadSize;
  private boolean mCancelRoute = true;
  private boolean mRetired;
  boolean mCancelled;

  static Bundle routeArguments(@Nullable String[] missingMaps, long revision)
  {
    final Bundle args = new Bundle();
    args.putStringArray(EXTRA_MISSING_MAPS, missingMaps);
    args.putLong(EXTRA_ROUTE_REVISION, revision);
    args.putString(EXTRA_ROUTE_PROCESS, PROCESS_ID);
    return args;
  }

  final long routeRevision()
  {
    return requireArguments().getLong(EXTRA_ROUTE_REVISION);
  }

  final boolean ownsCurrentRoute()
  {
    if (mRetired || !isAdded() || !PROCESS_ID.equals(requireArguments().getString(EXTRA_ROUTE_PROCESS)))
      return false;
    final RoutingController routing = RoutingController.get();
    return routing.isPlanning() && routing.getRouteRevision() == routeRevision();
  }

  final void retire()
  {
    if (mRetired)
      return;
    mRetired = true;
    if (isAdded())
      dismissAllowingStateLoss();
  }

  void beforeDialogCreated(AlertDialog.Builder builder) {}
  void bindGroup(View view) {}

  private Dialog createDialog(AlertDialog.Builder builder)
  {
    View view = (mMissingMaps.size() == 1 ? buildSingleMapView(mMissingMaps.get(0)) : buildMultipleMapView());
    builder.setView(view);
    return builder.create();
  }

  @NonNull
  @Override
  public Dialog onCreateDialog(Bundle savedInstanceState)
  {
    if (!ownsCurrentRoute())
      return new Dialog(requireContext());

    parseArguments();
    MaterialAlertDialogBuilder builder = new MaterialAlertDialogBuilder(requireActivity(), R.style.MwmTheme_AlertDialog)
                                             .setCancelable(true)
                                             .setNegativeButton(android.R.string.cancel, null);
    beforeDialogCreated(builder);
    return createDialog(builder);
  }

  @Override
  public void onStart()
  {
    super.onStart();
    if (!ownsCurrentRoute())
    {
      retire();
      return;
    }

    AlertDialog dlg = (AlertDialog) getDialog();
    dlg.getButton(DialogInterface.BUTTON_NEGATIVE).setOnClickListener(v -> {
      mCancelled = true;
      dismiss();
    });
  }

  @Override
  public void onDismiss(DialogInterface dialog)
  {
    final boolean cancel = mCancelled && ownsCurrentRoute();
    mRetired = true;
    if (cancel)
    {
      onCancelled();
      if (mCancelRoute)
        RoutingController.get().cancel();
    }

    super.onDismiss(dialog);
  }

  void onCancelled() {}

  void parseArguments()
  {
    Bundle args = getArguments();
    mMapsArray = args.getStringArray(EXTRA_MISSING_MAPS);
    // Include maps already queued by another flow; retain this estimate on recreation.
    if (!args.containsKey(EXTRA_DOWNLOAD_SIZE))
      args.putLong(EXTRA_DOWNLOAD_SIZE, MapManager.nativeGetRemainingDownloadSize(mMapsArray, false /* withTerrain */));
    mDownloadSize = args.getLong(EXTRA_DOWNLOAD_SIZE);
    mMissingMaps.clear();
    for (String map : mMapsArray)
      mMissingMaps.add(CountryItem.fill(map));
  }

  View buildSingleMapView(CountryItem map)
  {
    @SuppressLint("InflateParams")
    final View countryView = View.inflate(requireActivity(), R.layout.dialog_missed_map, null);
    ((TextView) countryView.findViewById(R.id.tv__title)).setText(map.name);

    final TextView szView = countryView.findViewById(R.id.tv__size);
    szView.setText(StringUtils.getFileSizeString(requireContext(), mDownloadSize));
    ViewGroup.MarginLayoutParams lp = (ViewGroup.MarginLayoutParams) szView.getLayoutParams();
    MarginLayoutParamsCompat.setMarginEnd(lp, 0);
    szView.setLayoutParams(lp);

    return countryView;
  }

  View buildMultipleMapView()
  {
    @SuppressLint("InflateParams")
    final View countriesView = View.inflate(requireActivity(), R.layout.dialog_missed_maps, null);

    final ExpandableListView listView = countriesView.findViewById(R.id.items_frame);
    if (mMissingMaps.isEmpty())
    {
      mCancelRoute = false;

      UiUtils.hide(listView);
      UiUtils.hide(countriesView.findViewById(R.id.divider_top));
      UiUtils.hide(countriesView.findViewById(R.id.divider_bottom));
      return countriesView;
    }

    listView.setAdapter(buildAdapter());
    listView.setChildDivider(new ColorDrawable(getResources().getColor(android.R.color.transparent)));

    UiUtils.waitLayout(listView, () -> {
      final int width = listView.getWidth();
      final int indicatorWidth = Utils.dimen(requireContext(), R.dimen.margin_quadruple);
      listView.setIndicatorBounds(width - indicatorWidth, width);
      listView.setIndicatorBoundsRelative(width - indicatorWidth, width);
    });

    return countriesView;
  }

  private ExpandableListAdapter buildAdapter()
  {
    List<Map<String, String>> countries = new ArrayList<>();

    for (CountryItem item : mMissingMaps)
    {
      Map<String, String> data = new HashMap<>();
      data.put(COUNTRY_NAME, item.name);
      countries.add(data);
    }

    Map<String, String> group = new HashMap<>();
    group.put(GROUP_NAME, getString(R.string.downloader_status_maps) + " (" + mMissingMaps.size() + ") ");
    group.put(GROUP_SIZE, StringUtils.getFileSizeString(requireContext(), mDownloadSize));

    List<Map<String, String>> groups = new ArrayList<>();
    groups.add(group);

    List<List<Map<String, String>>> children = new ArrayList<>();
    children.add(countries);

    return new DisabledChildSimpleExpandableListAdapter(
        requireActivity(), groups, R.layout.item_missed_map_group, R.layout.item_missed_map,
        new String[] {GROUP_NAME, GROUP_SIZE}, new int[] {R.id.tv__title, R.id.tv__size}, children,
        R.layout.item_missed_map, new String[] {COUNTRY_NAME}, new int[] {R.id.tv__title}) {
      @Override
      public View getGroupView(int groupPosition, boolean isExpanded, View convertView, ViewGroup parent)
      {
        View res = super.getGroupView(groupPosition, isExpanded, convertView, parent);
        bindGroup(res);
        return res;
      }
    };
  }
}
